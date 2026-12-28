/* X11 backend, for i3 and other X11 window managers. It runs on the default
 * GLib main context: the X connection is a GSource, ticks are a timeout and
 * signals come through g_unix_signal_add, so the GTK user interface runs the
 * same loop (app.h). Keys come from grabs (keyboard.c), XTest moves and
 * clicks, wheel.c scrolls, override-redirect ARGB windows draw the overlay
 * (overlay.c), and session.c lets go of the keyboard for sleep and screen
 * lockers.
 *
 * The engine works in points, X in device pixels: points are pixels divided
 * by Xft.dpi / 96, the scale GTK and most toolkits use. */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xrandr.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <glib.h>
#include <glib/gstdio.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../engine.h"
#include "../version.h"
#include "app.h"
#include "x11.h"

#define TICK_MS     8         /* ~120 Hz */
#define SYNC_TICKS  12        /* held keys are re-read every 12th tick, ~10 times a second */
#define CLICK_MS    40        /* how long a click keeps its button down */
#define LOG_MAX     (1024 * 1024)

Display *xdpy;
Window   xroot;
int      xscreen;
bool     x_keys_only;

static bool ui_ready;           /* ui_start ran: events may go to ui_event */
static char problem[160];
static char log_file[512];      /* where stderr goes, when we sent it there */
static GMainLoop *local_loop;   /* --keys and --selftest run their own loop */
static int local_status;
static double scale = 1;
static Window ident;

void x_ui_event(int event)
{
    if (ui_ready) ui_event(event);
}

void x_set_problem(const char *fmt, ...)
{
    char text[sizeof problem];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof text, fmt, ap);
    va_end(ap);
    if (!strcmp(text, problem)) return;
    snprintf(problem, sizeof problem, "%s", text);
    x_ui_event(APP_EVENT_STATUS);
}

/* ------------------------------------------------------------------ X helpers */

static bool trapping;
static int trapped;
static XErrorHandler other_error;       /* the handlers before ours, for other connections (GDK's) */
static XIOErrorHandler other_io_error;

static int on_xerror(Display *d, XErrorEvent *e)
{
    if (d != xdpy) return other_error ? other_error(d, e) : 0;
    if (trapping) {
        if (!trapped) trapped = e->error_code;
        return 0;
    }
    char text[128];
    XGetErrorText(d, e->error_code, text, sizeof text);
    plat_log("i3-mouse: X error: %s (request %d.%d)\n", text, e->request_code, e->minor_code);
    return 0;
}

/* The server going away is how a session ends, not a crash. GDK's connection
 * to the same server may be the one that notices first. */
static int on_xioerror(Display *d)
{
    bool same_server = d == xdpy || (xdpy && !strcmp(DisplayString(d), DisplayString(xdpy)));
    if (!same_server) return other_io_error ? other_io_error(d) : 0;
    plat_log("i3-mouse: the X server went away\n");
    exit(0);
}

/* Error handlers are process-wide, and GDK sets its own when it opens its
 * display, one that ignores errors on connections it did not open: with it in
 * place no BadAccess would reach us and conflicts would go unseen. So ours
 * goes in last and hands other connections' errors on, and is put back
 * before every trap in case GDK set its own again since. */
static void claim_error_handlers(void)
{
    XErrorHandler e = XSetErrorHandler(on_xerror);
    if (e != on_xerror) other_error = e;
    XIOErrorHandler io = XSetIOErrorHandler(on_xioerror);
    if (io != on_xioerror) other_io_error = io;
}

void x_trap_begin(void)
{
    claim_error_handlers();
    XSync(xdpy, False);
    trapped = 0;
    trapping = true;
}

int x_trap_end(void)
{
    XSync(xdpy, False);
    trapping = false;
    return trapped;
}

Atom x_atom(const char *name) { return XInternAtom(xdpy, name, False); }

unsigned long *x_longs(Window w, Atom prop, Atom type, unsigned long *n)
{
    Atom actual = None;
    int format = 0;
    unsigned long nitems = 0, after = 0;
    unsigned char *data = NULL;
    *n = 0;
    x_trap_begin();
    int r = XGetWindowProperty(xdpy, w, prop, 0, 4096, False, type, &actual, &format, &nitems, &after, &data);
    bool failed = x_trap_end() || r != Success || actual != type || format != 32;
    if (failed || !data) {
        if (data) XFree(data);
        return NULL;
    }
    *n = nitems;
    return (unsigned long *)(void *)data;
}

bool x_wm_class(Window w, char *cls, size_t clslen, char *inst, size_t instlen)
{
    XClassHint ch = {NULL, NULL};
    cls[0] = inst[0] = 0;
    x_trap_begin();
    Status ok = XGetClassHint(xdpy, w, &ch);
    bool failed = x_trap_end() || !ok;
    if (!failed) {
        snprintf(cls, clslen, "%s", ch.res_class ? ch.res_class : "");
        snprintf(inst, instlen, "%s", ch.res_name ? ch.res_name : "");
    }
    if (ch.res_name) XFree(ch.res_name);
    if (ch.res_class) XFree(ch.res_class);
    return !failed;
}

const char *x_wayland(void)
{
    const char *type = getenv("XDG_SESSION_TYPE"), *wl = getenv("WAYLAND_DISPLAY");
    if (type && !strcmp(type, "wayland")) return "XDG_SESSION_TYPE is wayland";
    if (wl && wl[0] && !(type && !strcmp(type, "x11"))) return "WAYLAND_DISPLAY is set";
    return NULL;
}

/* XTest under XWayland reaches only X11 windows, so a Wayland session is
 * refused outright rather than half working. */
bool x_open(void)
{
    if (x_wayland()) {
        x_set_problem("This is a Wayland session. i3-mouse needs an X11 session, such as i3.");
        return false;
    }
    xdpy = XOpenDisplay(NULL);
    if (!xdpy) {
        const char *name = getenv("DISPLAY");
        if (name && name[0]) x_set_problem("Can't open the display %s.", name);
        else x_set_problem("Can't open the display: DISPLAY is not set.");
        return false;
    }
    xscreen = DefaultScreen(xdpy);
    xroot = RootWindow(xdpy, xscreen);
    claim_error_handlers();
    return true;
}

Window x_ident(void) { return ident; }

/* An unmapped window that owns a selection while this copy runs: --doctor, in
 * another process, finds it there and reads which chords it grabs. */
static void make_ident(void)
{
    char sel[40], name[] = "i3-mouse";
    snprintf(sel, sizeof sel, X_IDENT_SELECTION, xscreen);
    XSetWindowAttributes a = {.override_redirect = True};
    ident = XCreateWindow(xdpy, xroot, -1, -1, 1, 1, 0, 0, InputOnly, CopyFromParent, CWOverrideRedirect, &a);
    XClassHint ch = {name, name};
    XSetClassHint(xdpy, ident, &ch);
    XStoreName(xdpy, ident, name);
    XSetSelectionOwner(xdpy, x_atom(sel), ident, CurrentTime);
}

/* ------------------------------------------------------------------ monitors */

static prect monitors[MAX_MONITORS];   /* device pixels */
static int nmonitors;
static bool have_randr;
static int rr_event_base;

void x_read_monitors(void)
{
    int n = 0;
    nmonitors = 0;
    XRRMonitorInfo *m = have_randr ? XRRGetMonitors(xdpy, xroot, True, &n) : NULL;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n && nmonitors < MAX_MONITORS; i++)
            if ((m[i].primary != 0) == (pass == 0))
                monitors[nmonitors++] = (prect){m[i].x, m[i].y, m[i].width, m[i].height};
    if (m) XRRFreeMonitors(m);
    if (!nmonitors) monitors[nmonitors++] = (prect){0, 0, DisplayWidth(xdpy, xscreen), DisplayHeight(xdpy, xscreen)};
}

int x_monitors(prect *px, int max)
{
    int k = nmonitors < max ? nmonitors : max;
    memcpy(px, monitors, (size_t)k * sizeof *px);
    return k;
}

/* Read from the root window's property each time, since Xlib's copy
 * (XResourceManagerString) is only taken when the display opens. */
double x_read_scale(void)
{
    double s = 1;
    Atom actual;
    int format;
    unsigned long n, after;
    unsigned char *data = NULL;
    if (XGetWindowProperty(xdpy, xroot, XA_RESOURCE_MANAGER, 0, 1 << 16, False, XA_STRING, &actual, &format, &n,
                           &after, &data) == Success && data) {
        const char *line = (const char *)data;
        while (line && strncmp(line, "Xft.dpi:", 8)) line = strchr(line, '\n') ? strchr(line, '\n') + 1 : NULL;
        double dpi = line ? strtod(line + 8, NULL) : 0;
        if (dpi > 0) s = dpi / 96;
    }
    if (data) XFree(data);
    return s < 1 ? 1 : s;
}

double app_scale(void) { return scale; }

static guint screens_idle;
static bool rescale;            /* the scale changed: redraw even if the monitors did not */

static gboolean screens_changed(gpointer data)
{
    (void)data;
    screens_idle = 0;
    prect old[MAX_MONITORS];
    int nold = x_monitors(old, MAX_MONITORS);
    x_read_monitors();
    bool moved = nold != nmonitors || memcmp(old, monitors, (size_t)nold * sizeof *old);
    if (moved) {
        char text[512] = "";
        for (int i = 0; i < nmonitors; i++)
            snprintf(text + strlen(text), sizeof text - strlen(text), "%s%.0fx%.0f+%.0f+%.0f", i ? ", " : "",
                     monitors[i].w, monitors[i].h, monitors[i].x, monitors[i].y);
        plat_log("i3-mouse: monitors now %s\n", text);
    }
    if (moved || rescale) ov_screens_changed();
    rescale = false;
    return G_SOURCE_REMOVE;
}

/* A change comes as several events (RandR ones for outputs, only a root
 * ConfigureNotify for xrandr --setmonitor): look once they are all in. */
static void screens_changed_soon(void)
{
    if (!screens_idle) screens_idle = g_idle_add(screens_changed, NULL);
}

/* ------------------------------------------------------------------ pointer */

int plat_screens(prect *out, int max)
{
    if (!xdpy) return 0;
    int k = nmonitors < max ? nmonitors : max;
    for (int i = 0; i < k; i++)
        out[i] = (prect){monitors[i].x / scale, monitors[i].y / scale, monitors[i].w / scale, monitors[i].h / scale};
    return k;
}

static void cursor_px(int *x, int *y)
{
    Window r, child;
    int wx, wy;
    unsigned mask;
    *x = *y = 0;
    XQueryPointer(xdpy, xroot, &r, &child, x, y, &wx, &wy, &mask);
}

void plat_cursor(double *x, double *y)
{
    int px = 0, py = 0;
    if (xdpy) cursor_px(&px, &py);
    *x = px / scale;
    *y = py / scale;
}

static unsigned releasing;      /* the X button of a click that is still to be released, or 0 */

/* The engine releases a click's button right after pressing it, faster than any
 * mouse. Firefox loads an extension's popup on the press and shows it on the
 * release: with nothing in between, the first one after a start never got the
 * keyboard. So the server holds the release back for CLICK_MS (XTest's delay),
 * and with it whatever we send later: the pointer can't move while the button is
 * down. What else the click's key does goes out first, for the release waits
 * until the main loop comes round: a menu that opens on the press wants the
 * keyboard at once, and Return has just let go of it. */
void x_finish_click(void)
{
    if (!releasing) return;
    XTestFakeButtonEvent(xdpy, releasing, False, CLICK_MS);
    releasing = 0;
    XFlush(xdpy);
}

/* Held buttons stay held in the server, so a motion while one is down is a drag. */
void plat_move(double x, double y, unsigned buttons, unsigned mods)
{
    (void)buttons; (void)mods;
    if (!xdpy || x_keys_only) return;
    x_finish_click();
    XTestFakeMotionEvent(xdpy, -1, (int)lround(x * scale), (int)lround(y * scale), CurrentTime);
    wheel_pointer_used();
    XFlush(xdpy);
}

/* X clients count double clicks themselves, so clicks is not needed; the
 * modifiers in the event are the keyboard's real ones. Not flushed: the press
 * reaches the server together with what the same key does next, so no app can
 * act on it in between. */
void plat_button(int button, bool down, int clicks, double x, double y, unsigned mods)
{
    static const unsigned BTN[] = {1, 3, 2};   /* BTN_LEFT, BTN_RIGHT, BTN_MIDDLE */
    static double pressed;
    (void)clicks; (void)mods;
    if (!xdpy || x_keys_only || button < 0 || button > 2) return;
    x_finish_click();
    double now = plat_now();
    if (!down && now - pressed < CLICK_MS / 1000.0) {
        releasing = BTN[button];
        return;
    }
    int cx, cy, px = (int)lround(x * scale), py = (int)lround(y * scale);
    cursor_px(&cx, &cy);
    if (cx != px || cy != py) XTestFakeMotionEvent(xdpy, -1, px, py, CurrentTime);
    if (down) pressed = now;
    XTestFakeButtonEvent(xdpy, BTN[button], down, CurrentTime);
    wheel_pointer_used();
}

double plat_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

/* GTK's default; desktops that change it do so through XSETTINGS, which only
 * GTK windows read, and synthetic clicks are counted by the receiving app. */
double plat_double_click_interval(void) { return 0.4; }

void plat_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------------ the loop */

static void handle_event(XEvent *e)
{
    if (kb_event(e) || ov_event(e) || session_event(e)) return;
    if (e->type == PropertyNotify && e->xproperty.window == xroot && e->xproperty.atom == XA_RESOURCE_MANAGER) {
        double s = x_read_scale();
        if (s != scale) {
            scale = s;
            plat_log("i3-mouse: the scale is now %g\n", scale);
            rescale = true;
            screens_changed_soon();
        }
        return;
    }
    bool randr = have_randr && (e->type == rr_event_base + RRScreenChangeNotify || e->type == rr_event_base + RRNotify);
    if (randr || (e->type == ConfigureNotify && e->xconfigure.window == xroot)) {
        XRRUpdateConfiguration(e);
        screens_changed_soon();
    }
}

/* The X connection as a GSource. Round trips made anywhere (XQueryPointer in
 * a tick, a grab) read events into Xlib's queue without the socket staying
 * readable, so prepare and check look at that queue too, or such events would
 * wait for the next byte from the server. What was asked for since the last
 * round goes out in prepare, the release of a click last. */
typedef struct {
    GSource  base;
    gpointer tag;
} xsource;

static gboolean xs_prepare(GSource *s, gint *timeout)
{
    (void)s;
    *timeout = -1;
    x_finish_click();
    XFlush(xdpy);
    return XEventsQueued(xdpy, QueuedAlready) > 0;
}

static gboolean xs_check(GSource *s)
{
    xsource *x = (xsource *)s;
    if (g_source_query_unix_fd(s, x->tag) & (G_IO_IN | G_IO_HUP | G_IO_ERR)) return XPending(xdpy) > 0;
    return XEventsQueued(xdpy, QueuedAlready) > 0;
}

static gboolean xs_dispatch(GSource *s, GSourceFunc cb, gpointer data)
{
    (void)s; (void)cb; (void)data;
    for (int n = XPending(xdpy); n > 0; n--) {
        XEvent e;
        XNextEvent(xdpy, &e);
        handle_event(&e);
    }
    return G_SOURCE_CONTINUE;
}

static GSourceFuncs xs_funcs = {.prepare = xs_prepare, .check = xs_check, .dispatch = xs_dispatch};

static void add_x_source(void)
{
    GSource *s = g_source_new(&xs_funcs, sizeof(xsource));
    ((xsource *)s)->tag = g_source_add_unix_fd(s, ConnectionNumber(xdpy), G_IO_IN | G_IO_HUP | G_IO_ERR);
    g_source_attach(s, NULL);
    g_source_unref(s);
}

static guint tick_id;
static unsigned tick_count;

static gboolean on_tick(gpointer data)
{
    (void)data;
    guint me = tick_id;
    /* key-ups that went to another client while the keyboard was let go */
    if (++tick_count % SYNC_TICKS == 0) kb_resync();
    engine_tick(plat_now());
    kb_sync();      /* a passthrough modifier let go: take the keyboard back */
    return tick_id == me ? G_SOURCE_CONTINUE : G_SOURCE_REMOVE;
}

void plat_ticks(bool on)
{
    if (on && !tick_id) {
        tick_id = g_timeout_add_full(G_PRIORITY_HIGH, TICK_MS, on_tick, NULL, NULL);
    } else if (!on && tick_id) {
        g_source_remove(tick_id);
        tick_id = 0;
    }
}

static gboolean on_quit_signal(gpointer data)
{
    (void)data;
    if (app_selftest) local_status = 1;   /* stopped before it finished: not a pass */
    app_quit();
    return G_SOURCE_CONTINUE;
}

static gboolean on_hup(gpointer data)
{
    (void)data;
    if (x_keys_only) app_quit();
    else engine_reload();
    return G_SOURCE_CONTINUE;
}

static void on_engine_event(int event)
{
    if (event == ENGINE_EVENT_CONFIG) {
        kb_regrab();            /* the chords may have changed */
        kb_front_refresh();     /* and the excluded apps */
    } else if (event == ENGINE_EVENT_MODE) {
        kb_sync();
    }
    x_ui_event(event);
    if (event != ENGINE_EVENT_HELP) ov_refresh(event == ENGINE_EVENT_CONFIG);
}

static gboolean selftest_next(gpointer data)
{
    (void)data;
    double wait = selftest_step();
    kb_sync();
    if (wait < 0) {
        local_status = selftest_failures() ? 1 : 0;
        app_quit();
    } else {
        g_timeout_add((guint)lround(wait * 1000), selftest_next, NULL);
    }
    return G_SOURCE_REMOVE;
}

/* ------------------------------------------------------------------ startup */

void x_log_path(char *out, size_t len)
{
    const char *state = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
    if (state && state[0] == '/') snprintf(out, len, "%s/i3-mouse/i3-mouse.log", state);
    else snprintf(out, len, "%s/.local/state/i3-mouse/i3-mouse.log", home ? home : "");
}

/* stderr goes to a file when nobody would see it: started at login, from a
 * launcher or from an i3 exec. Rotated once past 1 MB. */
static void log_to_file(void)
{
    if (isatty(STDERR_FILENO)) return;
    char path[sizeof log_file], dir[sizeof log_file], old[sizeof log_file + 2];
    x_log_path(path, sizeof path);
    snprintf(dir, sizeof dir, "%s", path);
    *strrchr(dir, '/') = 0;
    g_mkdir_with_parents(dir, 0700);
    struct stat st;
    if (stat(path, &st) == 0 && st.st_size > LOG_MAX) {
        snprintf(old, sizeof old, "%s.1", path);
        rename(path, old);
    }
    int fd = open(path, O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0600);
    if (fd < 0) return;
    dup2(fd, STDERR_FILENO);
    close(fd);
    setvbuf(stderr, NULL, _IOLBF, 0);
    snprintf(log_file, sizeof log_file, "%s", path);
    time_t t = time(NULL);
    char when[64];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&t));
    fprintf(stderr, "---- i3-mouse %s started %s\n", I3M_VERSION, when);
}

static bool setup(void)
{
    if (!x_open()) return false;
    int ev, err, major = 2, minor = 2;
    if (!x_keys_only && !XTestQueryExtension(xdpy, &ev, &err, &major, &minor)) {
        x_set_problem("The X server has no XTEST extension.");
        return false;
    }
    if (!kb_init()) {
        x_set_problem("The X server has no XInput 2.2 extension.");
        return false;
    }
    if (x_keys_only) {
        kb_sync();              /* starts watching the raw key events */
        return true;
    }

    major = 1;
    minor = 5;
    have_randr = XRRQueryExtension(xdpy, &rr_event_base, &err) && XRRQueryVersion(xdpy, &major, &minor) &&
                 (major > 1 || minor >= 5);
    if (have_randr)
        XRRSelectInput(xdpy, xroot, RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask | RROutputChangeNotifyMask);
    else
        plat_log("i3-mouse: no RandR 1.5; the whole screen counts as one monitor\n");
    scale = x_read_scale();
    x_read_monitors();
    /* the active window and RESOURCE_MANAGER (properties), the root's own size
     * (structure), windows that screen lockers map (substructure), and the input
     * focus coming from no window at all (focus change) */
    XSelectInput(xdpy, xroot, PropertyChangeMask | StructureNotifyMask | SubstructureNotifyMask | FocusChangeMask);
    ov_init();
    if (!app_selftest) make_ident();
    kb_front_refresh();
    if (!app_selftest) session_start();
    return true;
}

static int run_local(void)
{
    local_loop = g_main_loop_new(NULL, FALSE);
    if (app_selftest) g_idle_add(selftest_next, NULL);
    g_main_loop_run(local_loop);
    g_main_loop_unref(local_loop);
    local_loop = NULL;
    return local_status;
}

int plat_main(bool keys_only)
{
    x_keys_only = keys_only;
    bool normal = !keys_only && !app_selftest;
    if (normal) {
        if (!ui_claim()) {
            fprintf(stderr, "i3-mouse is already running; showing it.\n");
            return 0;
        }
        log_to_file();
    }
    g_unix_signal_add(SIGINT, on_quit_signal, NULL);
    g_unix_signal_add(SIGTERM, on_quit_signal, NULL);
    g_unix_signal_add(SIGHUP, on_hup, NULL);
    /* even when the X side can't start, the UI hears about config reloads */
    if (!keys_only) engine_set_listener(on_engine_event);
    if (setup()) {
        add_x_source();
    } else {
        if (xdpy) XCloseDisplay(xdpy);
        xdpy = NULL;
        plat_log("i3-mouse: %s\n", problem);
        if (!normal) return 1;
    }
    if (!normal) return run_local();
    if (!problem[0] && isatty(STDERR_FILENO))
        fprintf(stderr, "i3-mouse: running. Press your activation key ($mod+m by default).\n");
    ui_start();
    ui_ready = true;
    return ui_run();
}

/* ------------------------------------------------------------------ app.h */

const char *app_problem(void) { return problem; }
const char *app_log_path(void) { return log_file; }
const char *app_version(void) { return I3M_VERSION; }

/* The UI goes first: it writes pending settings while the engine still runs,
 * and retires the tray icon before leaving a mode changes its menu. A menu
 * that changes just as its app leaves the bus crashes snixembed (inside
 * libdbusmenu), which takes every tray icon of the session with it. */
void app_quit(void)
{
    if (local_loop) g_main_loop_quit(local_loop);
    else ui_quit();
    engine_shutdown();
    if (xdpy) {
        kb_shutdown();
        ov_hide_all();
        x_finish_click();
        XSync(xdpy, False);     /* the button releases must reach the server */
    }
}

void plat_quit(void) { app_quit(); }
