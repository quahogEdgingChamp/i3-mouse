/* X11 backend, written for i3 with the picom compositor. Keys come from grabs
 * on the root window: passive XGrabKey for the default mode's bindings, an
 * active XGrabKeyboard while a mouse mode is on. XTest moves and clicks, and
 * override-redirect ARGB windows (blended by the compositor) draw the overlay. */
#include <X11/XKBlib.h>
#include <X11/Xft/Xft.h>
#include <X11/Xlib.h>
#include <X11/Xproto.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/Xrender.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#include "../engine.h"
#include "../platform.h"

#define TICK               (1.0 / 120)
#define GRAB_RETRY_SECONDS 1.0    /* give up on XGrabKeyboard after this long */
#define SCROLL_STEP        40.0   /* points per wheel click */
#define MAX_MONITORS       16
#define MAX_WARNED         32
#define PI                 3.14159265358979323846

static Display *dpy;
static Window root;
static int scr;
static bool keys_only;

/* ------------------------------------------------------------------ keys */

/* X keycodes are evdev scancodes + 8, so they name physical keys whatever the
 * layout (us, ru, ...) is. */
static const struct { int code; keyid key; } KEYMAP[] = {
    {9, KEY_ESCAPE},
    {10, KEY_1}, {11, KEY_2}, {12, KEY_3}, {13, KEY_4}, {14, KEY_5},
    {15, KEY_6}, {16, KEY_7}, {17, KEY_8}, {18, KEY_9}, {19, KEY_0},
    {20, KEY_MINUS}, {21, KEY_EQUAL}, {22, KEY_BACKSPACE}, {23, KEY_TAB},
    {24, KEY_Q}, {25, KEY_W}, {26, KEY_E}, {27, KEY_R}, {28, KEY_T},
    {29, KEY_Y}, {30, KEY_U}, {31, KEY_I}, {32, KEY_O}, {33, KEY_P},
    {34, KEY_LBRACKET}, {35, KEY_RBRACKET}, {36, KEY_RETURN}, {37, KEY_LCTRL},
    {38, KEY_A}, {39, KEY_S}, {40, KEY_D}, {41, KEY_F}, {42, KEY_G},
    {43, KEY_H}, {44, KEY_J}, {45, KEY_K}, {46, KEY_L}, {47, KEY_SEMICOLON},
    {48, KEY_APOSTROPHE}, {49, KEY_GRAVE}, {50, KEY_LSHIFT}, {51, KEY_BACKSLASH},
    {52, KEY_Z}, {53, KEY_X}, {54, KEY_C}, {55, KEY_V}, {56, KEY_B},
    {57, KEY_N}, {58, KEY_M}, {59, KEY_COMMA}, {60, KEY_PERIOD}, {61, KEY_SLASH},
    {62, KEY_RSHIFT}, {64, KEY_LALT}, {65, KEY_SPACE}, {66, KEY_CAPSLOCK},
    {67, KEY_F1}, {68, KEY_F2}, {69, KEY_F3}, {70, KEY_F4}, {71, KEY_F5},
    {72, KEY_F6}, {73, KEY_F7}, {74, KEY_F8}, {75, KEY_F9}, {76, KEY_F10},
    {95, KEY_F11}, {96, KEY_F12},
    {104, KEY_RETURN},                                     /* KP_Enter */
    {105, KEY_RCTRL}, {108, KEY_RALT},
    {110, KEY_HOME}, {111, KEY_UP}, {112, KEY_PAGEUP}, {113, KEY_LEFT},
    {114, KEY_RIGHT}, {115, KEY_END}, {116, KEY_DOWN}, {117, KEY_PAGEDOWN},
    {119, KEY_DELETE},
    {133, KEY_LSUPER}, {134, KEY_RSUPER},
};
#define NKEYMAP (sizeof KEYMAP / sizeof KEYMAP[0])

static keyid map_key(int code)
{
    for (size_t i = 0; i < NKEYMAP; i++)
        if (KEYMAP[i].code == code) return KEYMAP[i].key;
    return KEY_NONE;
}

static int code_for(keyid k)
{
    for (size_t i = 0; i < NKEYMAP; i++)
        if (KEYMAP[i].key == k) return KEYMAP[i].code;
    return 0;
}

static unsigned mods_from_state(unsigned s)
{
    unsigned m = 0;
    if (s & ShiftMask) m |= MOD_SHIFT;
    if (s & ControlMask) m |= MOD_CTRL;
    if (s & Mod1Mask) m |= MOD_ALT;
    if (s & Mod4Mask) m |= MOD_SUPER;
    return m;
}

static unsigned state_from_mods(unsigned m)
{
    unsigned s = 0;
    if (m & MOD_SHIFT) s |= ShiftMask;
    if (m & MOD_CTRL) s |= ControlMask;
    if (m & MOD_ALT) s |= Mod1Mask;
    if (m & MOD_SUPER) s |= Mod4Mask;
    return s;
}

static const char *mods_text(unsigned m)
{
    static char buf[64];
    snprintf(buf, sizeof buf, "%s%s%s%s", m & MOD_SUPER ? "Super+" : "", m & MOD_CTRL ? "Ctrl+" : "",
             m & MOD_ALT ? "Alt+" : "", m & MOD_SHIFT ? "Shift+" : "");
    return buf;
}

static bool keydown[256];       /* by keycode, as we saw the events */
static bool kbd_grabbed;        /* we hold an active keyboard grab */
static double grab_fail_t0;     /* first failed XGrabKeyboard, 0 if none */

/* Sided modifiers we saw go down. Reliable only while the keyboard is grabbed. */
static unsigned held_mods(void)
{
    unsigned m = 0;
    for (size_t i = 0; i < NKEYMAP; i++)
        if (keydown[KEYMAP[i].code]) m |= key_modifier_bit(KEYMAP[i].key);
    return m;
}

/* X reports the modifiers from before the event; the engine wants them after
 * it, as macOS does: a Shift press already has Shift, its release has not. */
static unsigned event_mods(unsigned state, keyid k, bool down)
{
    unsigned m = mods_from_state(state);
    /* Right Alt is often ISO_Level3_Shift (Mod5); count it as Alt anyway */
    if (kbd_grabbed) m |= held_mods();
    if (key_is_modifier(k)) {
        unsigned bit = key_modifier_bit(k);
        m &= ~bit;
        if (down || (kbd_grabbed && (held_mods() & bit))) m |= bit;
    }
    return m;
}

static void query_keymap(bool phys[256])
{
    char km[32];
    XQueryKeymap(dpy, km);
    for (int c = 0; c < 256; c++) phys[c] = (km[c / 8] >> (c % 8)) & 1;
}

/* Tells the engine a key went up that it will not hear about from X. */
static void synth_release(int code)
{
    keydown[code] = false;
    keyid k = map_key(code);
    if (k != KEY_NONE) input_key(k, held_mods(), false, false, code);
}

/* ------------------------------------------------------------------ grabs */

static bool grab_failed;        /* set by the error handler for X_GrabKey */

static int on_xerror(Display *d, XErrorEvent *e)
{
    if (e->request_code == X_GrabKey && e->error_code == BadAccess) {
        grab_failed = true;
        return 0;
    }
    char text[128];
    XGetErrorText(d, e->error_code, text, sizeof text);
    plat_log("i3-mouse: X error: %s (request %d.%d)\n", text, e->request_code, e->minor_code);
    return 0;
}

static unsigned ignored_mask;   /* lock modifiers a passive grab must not care about */

static void load_modmap(void)
{
    unsigned num = 0, level3 = 0;
    KeyCode numlock = XKeysymToKeycode(dpy, XK_Num_Lock);
    KeyCode iso3 = XKeysymToKeycode(dpy, XK_ISO_Level3_Shift);
    XModifierKeymap *mm = XGetModifierMapping(dpy);
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < mm->max_keypermod; j++) {
            KeyCode kc = mm->modifiermap[i * mm->max_keypermod + j];
            if (!kc) continue;
            if (kc == numlock) num = 1u << i;
            if (kc == iso3) level3 = 1u << i;
        }
    XFreeModifiermap(mm);
    unsigned ours = ShiftMask | ControlMask | Mod1Mask | Mod4Mask;
    ignored_mask = LockMask | (num & ~ours) | (level3 & ~ours);
}

typedef struct { int code; unsigned state; unsigned mods; keyid key; } keygrab;

static keygrab grabs[MAX_BINDS];
static int ngrabs = -1;         /* -1: grab again on the next sync */
static keygrab warned[MAX_WARNED];
static int nwarned;

static bool same_grab(const keygrab *a, const keygrab *b)
{
    return a->code == b->code && a->state == b->state;
}

static void warn_taken(const keygrab *g)
{
    for (int i = 0; i < nwarned; i++)
        if (same_grab(&warned[i], g)) return;
    if (nwarned < MAX_WARNED) warned[nwarned++] = *g;
    plat_log("i3-mouse: %s%s is already grabbed by another client (an i3 bindsym?); "
             "that binding only works while a mouse mode holds the keyboard\n",
             mods_text(g->mods), key_name(g->key));
}

/* Passive grabs: the default mode's bindings, plus the current mode's chords
 * with a passthrough modifier (those arrive while the keyboard is let go). */
static void sync_passive(void)
{
    const config *c = engine_config();
    int mode = engine_mode();
    keygrab want[MAX_BINDS];
    int n = 0;
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        bool mode_chord = mode != MODE_DEFAULT && b->mode == mode && (b->mods & c->passthrough);
        if (b->mode != MODE_DEFAULT && !mode_chord) continue;
        keygrab g = {code_for(b->key), state_from_mods(b->mods), b->mods, b->key};
        if (!g.code) continue;
        bool dup = false;
        for (int j = 0; j < n && !dup; j++) dup = same_grab(&want[j], &g);
        if (!dup) want[n++] = g;
    }
    bool same = n == ngrabs;
    for (int i = 0; same && i < n; i++) same = same_grab(&want[i], &grabs[i]);
    if (same) return;

    XUngrabKey(dpy, AnyKey, AnyModifier, root);
    for (int i = 0; i < n; i++) {
        grab_failed = false;
        for (unsigned sub = ignored_mask;; sub = (sub - 1) & ignored_mask) {
            XGrabKey(dpy, want[i].code, want[i].state | sub, root, False, GrabModeAsync, GrabModeAsync);
            if (!sub) break;
        }
        XSync(dpy, False);
        if (grab_failed) warn_taken(&want[i]);
        grabs[i] = want[i];
    }
    ngrabs = n;
}

static bool is_modtap(keyid k)
{
    const config *c = engine_config();
    for (int i = 0; i < c->nmodtaps; i++)
        if (c->modtaps[i].mod == k) return true;
    return false;
}

static bool passthrough_key(keyid k)
{
    return key_is_modifier(k) && (key_modifier_bit(k) & engine_config()->passthrough) && !is_modtap(k);
}

/* A passthrough modifier (Super by default) is physically down. */
static bool passthrough_held(void)
{
    if (!engine_config()->passthrough) return false;
    bool phys[256];
    query_keymap(phys);
    for (size_t i = 0; i < NKEYMAP; i++)
        if (phys[KEYMAP[i].code] && passthrough_key(KEYMAP[i].key)) return true;
    return false;
}

/* After taking the keyboard: keys released meanwhile are released for the
 * engine too, and modifiers already down are counted. */
static void reconcile(void)
{
    bool phys[256];
    query_keymap(phys);
    for (int c = 8; c < 256; c++) {
        if (keydown[c] && !phys[c]) synth_release(c);
        else if (phys[c] && key_is_modifier(map_key(c))) keydown[c] = true;
    }
}

/* Mouse mode on: grab the whole keyboard, except while a passthrough modifier
 * is held, so Super chords reach i3 and apps. Mode off: passive grabs only. */
static void sync_grab(void)
{
    static bool busy;           /* synth_release re-enters through the engine */
    if (busy || keys_only) return;
    busy = true;
    bool mode_on = engine_mode() != MODE_DEFAULT;
    bool passing = mode_on && passthrough_held();
    bool want = mode_on && !passing;
    if (want && !kbd_grabbed) {
        int r = XGrabKeyboard(dpy, root, False, GrabModeAsync, GrabModeAsync, CurrentTime);
        double now = plat_now();
        if (r == GrabSuccess) {
            kbd_grabbed = true;
            grab_fail_t0 = 0;
            reconcile();
        } else if (!grab_fail_t0) {
            grab_fail_t0 = now;         /* e.g. i3 still holds it for its own binding */
        } else if (now - grab_fail_t0 > GRAB_RETRY_SECONDS) {
            plat_log("i3-mouse: cannot grab the keyboard (%s); leaving mode %s\n",
                     r == AlreadyGrabbed ? "another client holds it" : "frozen or not viewable",
                     engine_mode_name());
            grab_fail_t0 = 0;
            engine_enter_mode(MODE_DEFAULT);
        }
    } else if (!want && kbd_grabbed) {
        XUngrabKeyboard(dpy, CurrentTime);
        kbd_grabbed = false;
        if (passing) {
            /* their releases go to other clients now: stop what they were doing */
            for (int c = 8; c < 256; c++)
                if (keydown[c] && !passthrough_key(map_key(c))) synth_release(c);
        } else {
            memset(keydown, 0, sizeof keydown);
        }
    }
    if (!want) grab_fail_t0 = 0;
    sync_passive();
    XFlush(dpy);
    busy = false;
}

static void on_key(const XKeyEvent *e)
{
    int code = (int)e->keycode & 0xff;
    keyid k = map_key(code);
    bool down = e->type == KeyPress;
    bool repeat = down && keydown[code];
    keydown[code] = down;
    /* The return value cannot be honoured: a grabbed key has already been
     * taken from the apps. Passthrough works by not grabbing (sync_grab). */
    input_key(k, event_mods(e->state, k, down), down, repeat, code);
    sync_grab();
}

/* --keys: XInput2 raw events arrive whoever holds the keyboard, without grabbing. */
static int xi_opcode = -1;

static bool listen_raw(void)
{
    int ev, err, major = 2, minor = 2;
    if (!XQueryExtension(dpy, "XInputExtension", &xi_opcode, &ev, &err)) return false;
    if (XIQueryVersion(dpy, &major, &minor) != Success) return false;
    unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {0};
    XISetMask(mask, XI_RawKeyPress);
    XISetMask(mask, XI_RawKeyRelease);
    XIEventMask em = {XIAllMasterDevices, (int)sizeof mask, mask};
    XISelectEvents(dpy, root, &em, 1);
    return true;
}

static void on_raw(XGenericEventCookie *ck)
{
    if (ck->extension != xi_opcode || !XGetEventData(dpy, ck)) return;
    if (ck->evtype == XI_RawKeyPress || ck->evtype == XI_RawKeyRelease) {
        const XIRawEvent *re = ck->data;
        int code = re->detail & 0xff;
        bool down = ck->evtype == XI_RawKeyPress;
        bool repeat = down && keydown[code];
        keydown[code] = down;
        input_key(map_key(code), held_mods(), down, repeat, code);
    }
    XFreeEventData(dpy, ck);
}

/* ------------------------------------------------------------------ pointer */

static prect monitors[MAX_MONITORS];
static int nmonitors;
static bool have_randr;
static int rr_event_base;

static void refresh_monitors(void)
{
    int n = 0;
    nmonitors = 0;
    XRRMonitorInfo *m = have_randr ? XRRGetMonitors(dpy, root, True, &n) : NULL;
    for (int pass = 0; pass < 2; pass++)
        for (int i = 0; i < n && nmonitors < MAX_MONITORS; i++)
            if ((m[i].primary != 0) == (pass == 0))
                monitors[nmonitors++] = (prect){m[i].x, m[i].y, m[i].width, m[i].height};
    if (m) XRRFreeMonitors(m);
    if (!nmonitors) monitors[nmonitors++] = (prect){0, 0, DisplayWidth(dpy, scr), DisplayHeight(dpy, scr)};
}

int plat_screens(prect *out, int max)
{
    int k = nmonitors < max ? nmonitors : max;
    memcpy(out, monitors, (size_t)k * sizeof *out);
    return k;
}

void plat_cursor(double *x, double *y)
{
    Window r, child;
    int rx = 0, ry = 0, wx, wy;
    unsigned mask;
    XQueryPointer(dpy, root, &r, &child, &rx, &ry, &wx, &wy, &mask);
    *x = rx;
    *y = ry;
}

/* Held buttons stay held in the server, so a motion while one is down is a drag. */
void plat_move(double x, double y, unsigned buttons, unsigned mods)
{
    (void)buttons; (void)mods;
    XTestFakeMotionEvent(dpy, -1, (int)lround(x), (int)lround(y), CurrentTime);
    XFlush(dpy);
}

/* X clients count double clicks themselves, so clicks is not needed; the
 * modifiers in the event are the keyboard's real ones. */
void plat_button(int button, bool down, int clicks, double x, double y, unsigned mods)
{
    static const unsigned BTN[] = {1, 3, 2};   /* BTN_LEFT, BTN_RIGHT, BTN_MIDDLE */
    (void)clicks; (void)mods;
    double cx, cy;
    plat_cursor(&cx, &cy);
    if (lround(cx) != lround(x) || lround(cy) != lround(y))
        XTestFakeMotionEvent(dpy, -1, (int)lround(x), (int)lround(y), CurrentTime);
    XTestFakeButtonEvent(dpy, BTN[button], down, CurrentTime);
    XFlush(dpy);
}

static double scroll_ax, scroll_ay;   /* points not yet sent as a wheel click */

static void wheel(unsigned button, int n)
{
    for (int i = 0; i < n; i++) {
        XTestFakeButtonEvent(dpy, button, True, CurrentTime);
        XTestFakeButtonEvent(dpy, button, False, CurrentTime);
    }
}

void plat_scroll(double dx, double dy, unsigned mods)
{
    (void)mods;
    scroll_ax += dx;
    scroll_ay += dy;
    int nx = (int)(scroll_ax / SCROLL_STEP), ny = (int)(scroll_ay / SCROLL_STEP);
    if (!nx && !ny) return;
    scroll_ax -= nx * SCROLL_STEP;
    scroll_ay -= ny * SCROLL_STEP;
    wheel(ny > 0 ? 5 : 4, abs(ny));   /* 4 up, 5 down, 6 left, 7 right */
    wheel(nx > 0 ? 7 : 6, abs(nx));
    XFlush(dpy);
}

double plat_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
}

double plat_double_click_interval(void) { return 0.4; }

void plat_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

/* ------------------------------------------------------------------ overlay */

/* Each overlay window draws into a pixmap that is copied in on Expose. */
typedef struct {
    Window   win;
    Pixmap   pm;
    Picture  pict;
    XftDraw *draw;
    int      x, y, w, h;
    bool     mapped;
} ovwin;

static Visual *argb_visual;
static Colormap argb_cmap;
static XRenderPictFormat *argb_format, *a8_format;
static GC argb_gc;

static overlay_t ov;          /* last overlay state from the engine */
static char ov_typed[8];
static ovwin ring;
static ovwin screen_windows[MAX_MONITORS];
static int nscreen_windows;

static void ovwin_create(ovwin *o, int x, int y, int w, int h)
{
    XSetWindowAttributes a = {0};
    a.override_redirect = True;
    a.colormap = argb_cmap;
    a.border_pixel = 0;
    a.background_pixel = 0;
    a.event_mask = ExposureMask;
    *o = (ovwin){.x = x, .y = y, .w = w, .h = h};
    o->win = XCreateWindow(dpy, root, x, y, (unsigned)w, (unsigned)h, 0, 32, InputOutput, argb_visual,
                           CWOverrideRedirect | CWColormap | CWBorderPixel | CWBackPixel | CWEventMask, &a);
    /* an empty input shape: clicks go through to the windows below */
    XShapeCombineRectangles(dpy, o->win, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
    XClassHint ch = {"i3-mouse", "i3-mouse"};   /* for picom rules: class_g = 'i3-mouse' */
    XSetClassHint(dpy, o->win, &ch);
    XStoreName(dpy, o->win, "i3-mouse");
    o->pm = XCreatePixmap(dpy, o->win, (unsigned)w, (unsigned)h, 32);
    if (!argb_gc) argb_gc = XCreateGC(dpy, o->pm, 0, NULL);
    o->pict = XRenderCreatePicture(dpy, o->pm, argb_format, 0, NULL);
    o->draw = XftDrawCreate(dpy, o->pm, argb_visual, argb_cmap);
}

static void ovwin_destroy(ovwin *o)
{
    XftDrawDestroy(o->draw);
    XRenderFreePicture(dpy, o->pict);
    XFreePixmap(dpy, o->pm);
    XDestroyWindow(dpy, o->win);
    *o = (ovwin){0};
}

static void ovwin_present(const ovwin *o)
{
    XCopyArea(dpy, o->pm, o->win, argb_gc, 0, 0, (unsigned)o->w, (unsigned)o->h, 0, 0);
}

static void ovwin_show(ovwin *o)
{
    if (o->mapped) return;
    XMapRaised(dpy, o->win);      /* Expose then copies the pixmap in */
    o->mapped = true;
}

static void ovwin_hide(ovwin *o)
{
    if (!o->mapped) return;
    XUnmapWindow(dpy, o->win);
    o->mapped = false;
}

/* Without a compositor the ARGB windows would be opaque black rectangles. */
static bool composited(void)
{
    static bool warned_once;
    char name[32];
    snprintf(name, sizeof name, "_NET_WM_CM_S%d", scr);
    if (XGetSelectionOwner(dpy, XInternAtom(dpy, name, False)) != None) return true;
    if (!warned_once) plat_log("i3-mouse: no compositor running (start picom); the overlay stays hidden\n");
    warned_once = true;
    return false;
}

/* Config colors are 0xRRGGBBAA; Render wants premultiplied 16-bit channels.
 * alpha < 0 keeps the color's own alpha, otherwise replaces it. */
static XRenderColor rcolor(uint32_t c, double alpha)
{
    double a = alpha < 0 ? (c & 0xff) / 255.0 : alpha;
    return (XRenderColor){
        .red = (unsigned short)lround(((c >> 24) & 0xff) / 255.0 * a * 65535),
        .green = (unsigned short)lround(((c >> 16) & 0xff) / 255.0 * a * 65535),
        .blue = (unsigned short)lround(((c >> 8) & 0xff) / 255.0 * a * 65535),
        .alpha = (unsigned short)lround(a * 65535),
    };
}

static unsigned long pixel(XRenderColor rc)
{
    const XRenderDirectFormat *d = &argb_format->direct;
    return (unsigned long)(rc.alpha >> 8) << d->alpha | (unsigned long)(rc.red >> 8) << d->red |
           (unsigned long)(rc.green >> 8) << d->green | (unsigned long)(rc.blue >> 8) << d->blue;
}

static XftColor xcolor(uint32_t c, double alpha)
{
    XftColor x;
    x.color = rcolor(c, alpha);
    x.pixel = pixel(x.color);
    return x;
}

static void fill(const ovwin *o, XRenderColor col, double x, double y, double w, double h)
{
    int x0 = (int)lround(x), y0 = (int)lround(y), x1 = (int)lround(x + w), y1 = (int)lround(y + h);
    if (x1 > x0 && y1 > y0)
        XRenderFillRectangle(dpy, PictOpOver, o->pict, &col, x0, y0, (unsigned)(x1 - x0), (unsigned)(y1 - y0));
}

/* src: a solid fill picture, made once for all the pills */
static void fill_rounded(const ovwin *o, Picture src, double x, double y, double w, double h, double r)
{
    enum { STEPS = 6 };
    static const double CX[4] = {1, 1, 0, 0}, CY[4] = {0, 1, 1, 0};
    XPointDouble p[4 * (STEPS + 1)];
    int n = 0;
    for (int c = 0; c < 4; c++) {          /* corners clockwise from the top right */
        double ox = CX[c] ? x + w - r : x + r, oy = CY[c] ? y + h - r : y + r;
        for (int s = 0; s <= STEPS; s++) {
            double t = (c - 1 + (double)s / STEPS) * PI / 2;
            p[n++] = (XPointDouble){ox + r * cos(t), oy + r * sin(t)};
        }
    }
    XRenderCompositeDoublePoly(dpy, PictOpOver, src, o->pict, a8_format, 0, 0, 0, 0, p, n, 0);
}

static XftFont *font(int px)
{
    static struct { int px; XftFont *f; } cache[32];
    static int n;
    for (int i = 0; i < n; i++)
        if (cache[i].px == px) return cache[i].f;
    XftFont *f = XftFontOpen(dpy, scr, XFT_FAMILY, XftTypeString, "monospace", XFT_WEIGHT, XftTypeInteger,
                             XFT_WEIGHT_BOLD, XFT_PIXEL_SIZE, XftTypeDouble, (double)px, NULL);
    if (f && n < 32) {          /* sizes are whole pixels from 12 to 28, so this stays small */
        cache[n].px = px;
        cache[n++].f = f;
    }
    return f;
}

static int text_width(XftFont *f, const char *s, int len)
{
    XGlyphInfo gi;
    XftTextExtentsUtf8(dpy, f, (const FcChar8 *)s, len, &gi);
    return gi.xOff;
}

static void draw_label(const ovwin *o, const char *s, double cx, double cy, int px, XftColor col)
{
    XftFont *f = font(px);
    if (!f) return;
    int len = (int)strlen(s);
    int x = (int)lround(cx - text_width(f, s, len) / 2.0);
    int y = (int)lround(cy - (f->ascent + f->descent) / 2.0) + f->ascent;
    XftDrawStringUtf8(o->draw, &col, f, x, y, (const FcChar8 *)s, len);
}

static void draw_grid(const ovwin *o, const config *c)
{
    double gx = ov.grid_rect.x - o->x, gy = ov.grid_rect.y - o->y, gw = ov.grid_rect.w, gh = ov.grid_rect.h;
    /* dim everything outside the area: four bands around its visible part */
    double x0 = fmin(fmax(gx, 0), o->w), x1 = fmin(fmax(gx + gw, 0), o->w);
    double y0 = fmin(fmax(gy, 0), o->h), y1 = fmin(fmax(gy + gh, 0), o->h);
    XRenderColor dim = rcolor(0x000000ff, 0.25);
    fill(o, dim, 0, 0, o->w, y0);
    fill(o, dim, 0, y1, o->w, o->h - y1);
    fill(o, dim, 0, y0, x0, y1 - y0);
    fill(o, dim, x1, y0, o->w - x1, y1 - y0);
    if (x1 <= x0 || y1 <= y0) return;

    uint32_t col = c->color_grid;
    fill(o, rcolor(col, 0.08), gx, gy, gw, gh);
    XRenderColor frame = rcolor(col, -1);
    fill(o, frame, gx, gy, gw, 2);
    fill(o, frame, gx, gy + gh - 2, gw, 2);
    fill(o, frame, gx, gy + 2, 2, gh - 4);
    fill(o, frame, gx + gw - 2, gy + 2, 2, gh - 4);
    XRenderColor cross = rcolor(col, 0.7);
    double mx = floor(gx + gw / 2), my = floor(gy + gh / 2);
    fill(o, cross, mx, gy + 2, 1, gh - 4);
    fill(o, cross, gx + 2, my, mx - gx - 2, 1);
    fill(o, cross, mx + 1, my, gx + gw - 3 - mx, 1);
    if (gw > 120 && gh > 120) {
        double fs = fmin(28, fmax(12, fmin(gw, gh) / 12));
        int px = (int)lround(fs);
        XftColor lc = xcolor(col, 0.9);
        draw_label(o, "H", gx + gw * 0.25, gy + gh / 2 - fs, px, lc);
        draw_label(o, "L", gx + gw * 0.75, gy + gh / 2 - fs, px, lc);
        draw_label(o, "K", gx + gw / 2 + fs, gy + gh * 0.25, px, lc);
        draw_label(o, "J", gx + gw / 2 + fs, gy + gh * 0.75, px, lc);
    }
}

static void draw_hints(const ovwin *o, const config *c)
{
    XftFont *f = font((int)lround(c->hint_font_size));
    if (!f) return;
    int tl = (int)strlen(ov_typed);
    XftColor fg = xcolor(c->color_hint_fg, -1), typed = xcolor(c->color_hint_typed, -1);
    XRenderColor bgc = rcolor(c->color_hint_bg, -1);
    Picture bg = XRenderCreateSolidFill(dpy, &bgc);
    int th = f->ascent + f->descent;
    for (int i = 0; i < ov.nhints; i++) {
        const hint_t *h = &ov.hints[i];
        if (strncmp(h->label, ov_typed, (size_t)tl)) continue;
        if (h->x < o->x || h->x >= o->x + o->w || h->y < o->y || h->y >= o->y + o->h) continue;
        char label[sizeof h->label];
        int len = 0;
        for (; h->label[len] && len < (int)sizeof label - 1; len++)
            label[len] = (char)toupper((unsigned char)h->label[len]);
        label[len] = 0;
        int nt = tl < len ? tl : len;
        int tw = text_width(f, label, nt), w = tw + text_width(f, label + nt, len - nt);
        double bx = h->x - o->x - w / 2.0 - 5, by = h->y - o->y - th / 2.0 - 2;
        fill_rounded(o, bg, bx, by, w + 10, th + 4, 4);
        int x = (int)lround(bx + 5), y = (int)lround(by + 2) + f->ascent;
        XftDrawStringUtf8(o->draw, &typed, f, x, y, (const FcChar8 *)label, nt);
        XftDrawStringUtf8(o->draw, &fg, f, x + tw, y, (const FcChar8 *)label + nt, len - nt);
    }
    XRenderFreePicture(dpy, bg);
}

static void draw_screen(ovwin *o)
{
    const config *c = engine_config();
    XRenderColor clear = {0};
    XRenderFillRectangle(dpy, PictOpSrc, o->pict, &clear, 0, 0, (unsigned)o->w, (unsigned)o->h);
    if (ov.grid) draw_grid(o, c);
    if (ov.nhints) draw_hints(o, c);
    ovwin_present(o);
}

/* The ring is small: render it pixel by pixel with analytic antialiasing. */
static void draw_ring(void)
{
    const config *c = engine_config();
    int n = ring.w;
    char *data = malloc((size_t)n * (size_t)n * 4);
    if (!data) return;
    XImage *img = XCreateImage(dpy, argb_visual, 32, ZPixmap, 0, data, (unsigned)n, (unsigned)n, 32, 0);
    if (!img) { free(data); return; }
    uint32_t col = ov.dragging ? c->color_indicator_drag : c->color_indicator;
    double stroke_a = (col & 0xff) / 255.0, mid = n / 2.0, r = mid - 2, half = 1.25;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double d = hypot(x + 0.5 - mid, y + 0.5 - mid);
            double s = fmin(1, fmax(0, half + 0.5 - fabs(d - r))) * stroke_a;
            double f = ov.dragging ? fmin(1, fmax(0, r - d + 0.5)) * 0.35 : 0;
            XPutPixel(img, x, y, pixel(rcolor(col, s + f * (1 - s))));   /* stroke over fill */
        }
    XPutImage(dpy, ring.pm, argb_gc, img, 0, 0, 0, 0, (unsigned)n, (unsigned)n);
    XDestroyImage(img);
    ovwin_present(&ring);
}

static void rebuild_screen_windows(void)
{
    for (int i = 0; i < nscreen_windows; i++) ovwin_destroy(&screen_windows[i]);
    nscreen_windows = 0;
    for (int i = 0; i < nmonitors; i++) {
        prect m = monitors[i];
        ovwin_create(&screen_windows[nscreen_windows++], (int)m.x, (int)m.y, (int)m.w, (int)m.h);
    }
}

/* Only the ring moves per tick; the big windows redraw when what they show changes. */
static void update_screens(void)
{
    bool show_big = ov.visible && (ov.nhints || ov.grid);
    if (show_big && !nscreen_windows) rebuild_screen_windows();
    bool comp = show_big && composited();
    for (int i = 0; i < nscreen_windows; i++) {
        if (show_big) {
            draw_screen(&screen_windows[i]);
            if (comp) ovwin_show(&screen_windows[i]);
        } else {
            ovwin_hide(&screen_windows[i]);
        }
    }
    if (show_big && ring.mapped) XRaiseWindow(dpy, ring.win);   /* keep the ring above the hints */
}

void plat_overlay(const overlay_t *o)
{
    bool big_changed = o->visible != ov.visible || o->nhints != ov.nhints || o->grid != ov.grid ||
                       memcmp(&o->grid_rect, &ov.grid_rect, sizeof ov.grid_rect) ||
                       strcmp(o->typed ? o->typed : "", ov_typed);
    bool drag_changed = o->dragging != ov.dragging;
    ov = *o;
    snprintf(ov_typed, sizeof ov_typed, "%s", o->typed ? o->typed : "");
    ov.typed = ov_typed;
    if (!argb_format) return;

    if (ov.visible && ov.indicator) {
        int size = (int)fmax(6, lround(engine_config()->indicator_size));
        int x = (int)lround(ov.cx - size / 2.0), y = (int)lround(ov.cy - size / 2.0);
        bool fresh = !ring.win || ring.w != size;
        if (fresh) {
            if (ring.win) ovwin_destroy(&ring);
            ovwin_create(&ring, x, y, size, size);
        } else if (x != ring.x || y != ring.y) {
            XMoveWindow(dpy, ring.win, x, y);
            ring.x = x;
            ring.y = y;
        }
        if (fresh || drag_changed) draw_ring();
        if (!ring.mapped && composited()) ovwin_show(&ring);
    } else {
        ovwin_hide(&ring);
    }
    if (big_changed) update_screens();
    XFlush(dpy);
}

static void on_expose(Window w)
{
    if (ring.win == w) ovwin_present(&ring);
    for (int i = 0; i < nscreen_windows; i++)
        if (screen_windows[i].win == w) ovwin_present(&screen_windows[i]);
}

static void on_screens_changed(void)
{
    refresh_monitors();
    if (!argb_format) return;
    for (int i = 0; i < nscreen_windows; i++) ovwin_destroy(&screen_windows[i]);
    nscreen_windows = 0;
    update_screens();
    XFlush(dpy);
}

static void init_overlay(void)
{
    XVisualInfo vi;
    if (!XMatchVisualInfo(dpy, scr, 32, TrueColor, &vi)) {
        plat_log("i3-mouse: no 32-bit visual; the overlay is off\n");
        return;
    }
    argb_visual = vi.visual;
    argb_cmap = XCreateColormap(dpy, root, vi.visual, AllocNone);
    a8_format = XRenderFindStandardFormat(dpy, PictStandardA8);
    argb_format = XRenderFindVisualFormat(dpy, vi.visual);
    if (!argb_format || !a8_format) {
        argb_format = NULL;
        plat_log("i3-mouse: no XRender support; the overlay is off\n");
    }
}

/* ------------------------------------------------------------------ loop */

static bool ticking;
static double next_tick;

void plat_ticks(bool on)
{
    if (on && !ticking) next_tick = plat_now() + TICK;
    ticking = on;
}

void plat_quit(void)
{
    if (!keys_only) engine_shutdown();
    if (dpy) XSync(dpy, False);   /* the button releases must reach the server */
    exit(0);
}

static int sigpipe[2] = {-1, -1};

static void on_signal(int sig)
{
    int saved = errno;
    char c = (char)sig;
    if (write(sigpipe[1], &c, 1) < 0) { /* pipe full: a signal is already pending */ }
    errno = saved;
}

static bool init_signals(void)
{
    if (pipe(sigpipe) < 0) return false;
    for (int i = 0; i < 2; i++) {
        fcntl(sigpipe[i], F_SETFL, fcntl(sigpipe[i], F_GETFL) | O_NONBLOCK);
        fcntl(sigpipe[i], F_SETFD, FD_CLOEXEC);
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGHUP, &sa, NULL);
    return true;
}

static void handle_signals(void)
{
    char buf[16];
    ssize_t n;
    while ((n = read(sigpipe[0], buf, sizeof buf)) > 0)
        for (ssize_t i = 0; i < n; i++) {
            if (buf[i] != SIGHUP || keys_only) plat_quit();
            engine_reload();
            ngrabs = -1;               /* bindings may have changed */
            sync_grab();
        }
}

static void handle_event(XEvent *e)
{
    switch (e->type) {
    case KeyPress:
    case KeyRelease:
        if (!keys_only) on_key(&e->xkey);
        return;
    case Expose:
        on_expose(e->xexpose.window);
        return;
    case MappingNotify:
        XRefreshKeyboardMapping(&e->xmapping);
        if (!keys_only && e->xmapping.request != MappingPointer) {
            load_modmap();
            ngrabs = -1;
            sync_grab();
        }
        return;
    case GenericEvent:
        on_raw(&e->xcookie);
        return;
    }
    if (have_randr && (e->type == rr_event_base + RRScreenChangeNotify || e->type == rr_event_base + RRNotify)) {
        XRRUpdateConfiguration(e);
        on_screens_changed();
    }
}

static double selftest_at = -1;     /* when to run the next selftest step, -1: never */

static void run_selftest(void)
{
    double wait = selftest_step();
    sync_grab();
    if (wait < 0) {
        engine_shutdown();
        XSync(dpy, False);
        exit(selftest_failures() ? 1 : 0);
    }
    selftest_at = plat_now() + wait;
}

static bool init_input(void)
{
    int ev, err, major, minor;
    if (!XTestQueryExtension(dpy, &ev, &err, &major, &minor)) {
        plat_log("i3-mouse: the X server lacks the XTEST extension\n");
        return false;
    }
    Bool supported = False;
    XkbSetDetectableAutoRepeat(dpy, True, &supported);
    if (!supported) plat_log("i3-mouse: no detectable autorepeat; held keys may stutter\n");

    major = 1;
    minor = 5;
    have_randr = XRRQueryExtension(dpy, &rr_event_base, &err) && XRRQueryVersion(dpy, &major, &minor) &&
                 (major > 1 || minor >= 5);
    if (have_randr)
        XRRSelectInput(dpy, root, RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask | RROutputChangeNotifyMask);
    refresh_monitors();
    load_modmap();
    return true;
}

int plat_main(bool only_keys)
{
    keys_only = only_keys;
    dpy = XOpenDisplay(NULL);
    if (!dpy) {
        plat_log("i3-mouse: cannot open display %s\n", getenv("DISPLAY") ? getenv("DISPLAY") : "(DISPLAY unset)");
        return 1;
    }
    scr = DefaultScreen(dpy);
    root = RootWindow(dpy, scr);
    XSetErrorHandler(on_xerror);
    if (!init_signals()) {
        plat_log("i3-mouse: pipe: %s\n", strerror(errno));
        return 1;
    }

    if (keys_only) {
        if (!listen_raw()) {
            plat_log("i3-mouse: --keys needs the XInput 2.2 extension\n");
            return 1;
        }
    } else {
        if (!init_input()) return 1;
        init_overlay();
        sync_grab();
        if (app_selftest) selftest_at = plat_now();
        else fprintf(stderr, "i3-mouse: running. Press your activation key ($mod+m by default).\n");
    }

    int fd = ConnectionNumber(dpy);
    for (;;) {
        handle_signals();
        while (XPending(dpy)) {
            XEvent e;
            XNextEvent(dpy, &e);
            handle_event(&e);
        }
        double now = plat_now();
        if (ticking && now >= next_tick) {
            engine_tick(now);
            sync_grab();
            next_tick = fmax(next_tick + TICK, now);
        }
        if (selftest_at >= 0 && now >= selftest_at) run_selftest();
        if (XEventsQueued(dpy, QueuedAlready)) continue;   /* read during a round trip */

        double deadline = INFINITY;
        if (ticking) deadline = next_tick;
        if (selftest_at >= 0) deadline = fmin(deadline, selftest_at);
        struct timeval tv, *tvp = NULL;
        if (deadline < INFINITY) {
            double wait = fmax(0, deadline - plat_now());
            tv.tv_sec = (time_t)wait;
            tv.tv_usec = (suseconds_t)((wait - (double)tv.tv_sec) * 1e6);
            tvp = &tv;
        }
        XFlush(dpy);
        fd_set fds;
        FD_ZERO(&fds);
        FD_SET(fd, &fds);
        FD_SET(sigpipe[0], &fds);
        if (select((fd > sigpipe[0] ? fd : sigpipe[0]) + 1, &fds, NULL, NULL, tvp) < 0 && errno != EINTR) {
            plat_log("i3-mouse: select: %s\n", strerror(errno));
            return 1;
        }
    }
}
