/* make test-input, on Linux: starts i3-mouse in a private desktop, presses real
 * keys (XTest) and checks what the windows there make of its grabs: that the
 * focused one never thinks it lost the focus, that no key of a mode reaches it,
 * that shortcuts and modes go on wherever the focus moves, and that a click is
 * one a program can work with.
 *
 * It types and opens windows, so it runs only inside scripts/x11-sandbox.sh. */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { SUPER = 133, M = 58, H = 43, L = 46, SPACE = 65, RETURN = 36 };   /* X keycodes */

static int checks, failures;
#define CHECK(cond, what) do { checks++; bool ok_ = (cond); if (!ok_) failures++; \
    printf("  %s  %s\n", ok_ ? "ok  " : "FAIL", what); fflush(stdout); } while (0)

/* A window, and what a GTK app in its place would believe. */
typedef struct {
    Window w;
    bool xi2;           /* listens with XInput 2, as GTK 3 and 4 do; else with core events */
    bool focused;
    int  lost;          /* how often it thought the focus went away */
    int  keys;          /* key presses that reached it, Super's aside: modifiers are for the apps */
    XButtonEvent down, up;      /* the last click */
    int  menu;          /* it grabs the keyboard on a press, as one that opens a menu: the result */
} client;

static Display *d;
static Window root;
static int xi;
static client *clients[4];
static int nclients;

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static int ignore_error(Display *x, XErrorEvent *e) { (void)x; (void)e; return 0; }

/* As GDK does (gdkdevicemanager-core-x11.c, _gdk_device_manager_core_handle_focus):
 * a grab moves the focus as far as an app is concerned. */
static void focus_event(client *c, bool in, int mode, int detail)
{
    if (mode == NotifyWhileGrabbed || detail == NotifyInferior || detail >= NotifyPointer) return;
    if (c->focused && !in) c->lost++;
    c->focused = in;
}

static client *client_of(Window w)
{
    for (int i = 0; i < nclients; i++)
        if (clients[i]->w == w) return clients[i];
    return NULL;
}

static void take_events(void)
{
    while (XPending(d)) {
        XEvent e;
        XNextEvent(d, &e);
        client *c = client_of(e.xany.window);
        if (c && (e.type == FocusIn || e.type == FocusOut)) {
            focus_event(c, e.type == FocusIn, e.xfocus.mode, e.xfocus.detail);
        } else if (c && e.type == KeyPress) {
            c->keys += e.xkey.keycode != SUPER;
        } else if (c && e.type == ButtonPress) {
            c->down = e.xbutton;
            c->menu = XGrabKeyboard(d, c->w, False, GrabModeAsync, GrabModeAsync, CurrentTime);
            XUngrabKeyboard(d, CurrentTime);
        } else if (c && e.type == ButtonRelease) {
            c->up = e.xbutton;
        } else if (e.type == GenericEvent && e.xcookie.extension == xi && XGetEventData(d, &e.xcookie)) {
            const XIEnterEvent *f = e.xcookie.data;     /* the key events begin the same way */
            c = client_of(f->event);
            if (c && f->evtype == XI_KeyPress) c->keys += f->detail != SUPER;
            else if (c) focus_event(c, f->evtype == XI_FocusIn, f->mode, f->detail);
            XFreeEventData(d, &e.xcookie);
        }
    }
}

static void wait_ms(int ms)
{
    for (double end = now() + ms / 1000.0; now() < end; usleep(2000)) take_events();
}

/* Either kind listens for buttons with core events. */
static void open_client(client *c, const char *name, bool xi2)
{
    long buttons = ButtonPressMask | ButtonReleaseMask;
    *c = (client){.w = XCreateSimpleWindow(d, root, 0, 0, 300, 200, 0, 0, 0xffffff), .xi2 = xi2};
    XClassHint ch = {(char *)name, (char *)name};
    XSetClassHint(d, c->w, &ch);
    if (xi2) {
        unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {0};
        XISetMask(mask, XI_FocusIn);
        XISetMask(mask, XI_FocusOut);
        XISetMask(mask, XI_KeyPress);
        XIEventMask em = {XIAllMasterDevices, (int)sizeof mask, mask};
        XISelectEvents(d, c->w, &em, 1);
        XSelectInput(d, c->w, buttons);
    } else {
        XSelectInput(d, c->w, buttons | FocusChangeMask | KeyPressMask);
    }
    clients[nclients++] = c;
    XMapWindow(d, c->w);
    XSync(d, False);
}

static void close_client(client *c)
{
    XDestroyWindow(d, c->w);
    XSync(d, False);
    for (int i = 0; i < nclients; i++)
        if (clients[i] == c) clients[i] = clients[--nclients];
}

static void forget(void)
{
    take_events();
    for (int i = 0; i < nclients; i++) clients[i]->lost = clients[i]->keys = 0;
}

static bool gets_focus(client *c)
{
    for (double end = now() + 2; now() < end && !c->focused; ) wait_ms(5);
    return c->focused;
}

/* ---- keys */

static void key(int code, bool down)
{
    XTestFakeKeyEvent(d, (unsigned)code, down, CurrentTime);
    XSync(d, False);
    wait_ms(12);
}

static void tap(int code) { key(code, true); key(code, false); }

static void toggle(void)        /* Super+M */
{
    key(SUPER, true);
    tap(M);
    key(SUPER, false);
    wait_ms(120);
}

static int pointer_x(void)
{
    Window r, child;
    int x, y, wx, wy;
    unsigned mask;
    XQueryPointer(d, root, &r, &child, &x, &y, &wx, &wy, &mask);
    return x;
}

/* In mouse mode l and h move the pointer; without one they are typed. */
static bool mode_on(void)
{
    int x = pointer_x();
    tap(L);
    wait_ms(40);
    bool moved = pointer_x() > x;
    tap(H);
    wait_ms(40);
    return moved;
}

static bool no_keys(void)
{
    for (int i = 0; i < nclients; i++)
        if (clients[i]->keys) return false;
    return true;
}

static void i3(const char *command)
{
    char line[128];
    snprintf(line, sizeof line, "i3-msg -q '%s'", command);
    if (system(line)) printf("  (i3-msg %s failed)\n", command);
    wait_ms(120);
}

/* ---- i3-mouse */

/* The chords the running copy holds, from its marker window (x11.h). */
static bool holds(const char *chord)
{
    char sel[40], line[64];
    snprintf(sel, sizeof sel, "_I3MOUSE_S%d", DefaultScreen(d));
    snprintf(line, sizeof line, "%s\n", chord);
    Window w = XGetSelectionOwner(d, XInternAtom(d, sel, False));
    Atom type;
    int format;
    unsigned long n, after;
    unsigned char *text = NULL;
    if (w) XGetWindowProperty(d, w, XInternAtom(d, "_I3MOUSE_HELD", False), 0, 1024, False, AnyPropertyType, &type,
                              &format, &n, &after, &text);
    bool found = text && strstr((char *)text, line);
    if (text) XFree(text);
    return found;
}

static pid_t start(const char *program)
{
    char dir[512], file[600];
    const char *cfg = getenv("XDG_CONFIG_HOME");
    snprintf(dir, sizeof dir, "%s/i3-mouse", cfg ? cfg : ".");
    snprintf(file, sizeof file, "%s/app.ini", dir);
    mkdir(dir, 0700);
    FILE *f = fopen(file, "w");
    if (f) {
        fputs("[app]\nonboarded=true\ncheck-for-updates=false\n", f);
        fclose(f);
    }
    pid_t pid = fork();
    if (!pid) {
        execl(program, program, (char *)NULL);
        _exit(127);
    }
    for (double end = now() + 10; now() < end && !holds("Super+m"); ) wait_ms(20);
    return pid;
}

/* ---- checks */

static void focused_window_notices_nothing(client *a)
{
    printf("the focused window\n");
    forget();
    toggle();
    CHECK(!a->lost && a->focused, "keeps the focus when Super+M starts mouse mode");
    CHECK(mode_on() && no_keys(), "gets none of the mode's keys");
    key(SUPER, true);
    wait_ms(80);
    key(SUPER, false);
    wait_ms(80);
    CHECK(!a->lost && mode_on() && no_keys(), "keeps it while Super is held for i3's shortcuts");
    toggle();
    CHECK(!a->lost, "keeps it when the mode ends");
    a->keys = 0;
    CHECK(!mode_on() && a->keys == 2, "is typed into again");
}

static void modes_follow_the_focus(client *a)
{
    printf("a mode, while the focus moves\n");
    toggle();
    client b;
    open_client(&b, "second", true);
    CHECK(gets_focus(&b) && !a->focused, "a new window knows it has the focus, the old one that it lost it");
    forget();
    CHECK(mode_on() && no_keys(), "goes on, without a key for either");
    close_client(&b);
    CHECK(gets_focus(a), "the old window knows it is back when the new one closes");
    forget();
    CHECK(mode_on() && no_keys(), "goes on, though X ended the grab with that window");
    i3("workspace 2");
    CHECK(mode_on(), "goes on where there is no window");
    i3("workspace 1");
    CHECK(gets_focus(a), "the window knows when its workspace is back");
    forget();
    CHECK(mode_on() && no_keys(), "goes on there");
    toggle();
    forget();
    CHECK(!mode_on() && a->keys == 2, "ends, and the keyboard is free");
}

/* Lets go of a click right away, and the pointer is on the move. */
static void clicks_are_usable(client *a)
{
    printf("a click\n");
    toggle();
    key(L, true);
    wait_ms(150);
    tap(SPACE);
    wait_ms(150);
    key(L, false);
    int held = (int)(a->up.time - a->down.time);
    printf("  (the button was down for %d ms)\n", held);
    CHECK(a->down.button == 1 && a->up.button == 1 && held >= 30 && held < 80, "holds the button as long as a quick hand");
    CHECK(a->up.x == a->down.x && pointer_x() > a->up.x_root, "is no drag, though l is held: the pointer waits, then goes on");
    CHECK(a->menu == AlreadyGrabbed && mode_on(), "with Space leaves the mode on");
    int free_at_once = 0;
    for (int i = 0; i < 10; i++) {
        tap(RETURN);
        wait_ms(100);
        free_at_once += a->menu == GrabSuccess;
        toggle();
    }
    CHECK(free_at_once == 10, "with Return lets a menu have the keyboard on the press, ten times out of ten");
    toggle();
    CHECK(!mode_on(), "with Return has left the mode");
}

static void shortcuts_follow_the_focus(client *a)
{
    printf("Super+M\n");
    client b;
    open_client(&b, "core", false);
    gets_focus(&b);
    forget();
    toggle();
    CHECK(b.focused && mode_on() && no_keys(), "works in a window with core events, which ends up focused");
    toggle();
    int worked = 0;
    for (int i = 0; i < 10; i++) {
        client *to = i % 2 ? &b : a;
        i3(i % 2 ? "focus right" : "focus left");
        gets_focus(to);
        toggle();
        worked += mode_on();
        toggle();
    }
    CHECK(worked == 10, "works in the window focused last, ten times out of ten");
    close_client(&b);
    gets_focus(a);
    i3("workspace 2");
    toggle();
    CHECK(mode_on(), "works on an empty workspace");
    toggle();
    XSetInputFocus(d, PointerRoot, RevertToPointerRoot, CurrentTime);
    wait_ms(120);
    toggle();
    CHECK(mode_on(), "works when no window has the focus");
    toggle();
    /* i3 sets the focus with the time of the last event it saw, and X ignores a
     * request older than ours above: give i3 an event */
    XStoreName(d, a->w, "first");
    i3("workspace 1");
    CHECK(gets_focus(a), "(i3 has the focus in hand again)");
}

static void others_are_heard(client *a)
{
    printf("other programs\n");
    Display *other = XOpenDisplay(NULL);
    if (!other) return;
    XGrabKey(other, M, Mod4Mask | ShiftMask, root, False, GrabModeAsync, GrabModeAsync);    /* as an i3 bindsym */
    XSync(other, False);
    client b;
    open_client(&b, "third", true);
    bool moved = gets_focus(&b);
    wait_ms(100);
    CHECK(moved && holds("Super+m") && !holds("Super+Shift+m"), "a shortcut taken on the root is no longer called ours");
    XUngrabKey(other, AnyKey, AnyModifier, root);
    XSync(other, False);
    close_client(&b);
    gets_focus(a);
    wait_ms(100);
    CHECK(holds("Super+Shift+m"), "and is ours again once it is free");

    toggle();
    XSetWindowAttributes at = {.override_redirect = True, .background_pixel = 0};
    Window lock = XCreateWindow(other, root, 0, 0, (unsigned)DisplayWidth(d, DefaultScreen(d)),
                                (unsigned)DisplayHeight(d, DefaultScreen(d)), 0, CopyFromParent, InputOutput,
                                CopyFromParent, CWOverrideRedirect | CWBackPixel, &at);
    XMapWindow(other, lock);
    int r = AlreadyGrabbed;
    for (double end = now() + 1; now() < end && r != GrabSuccess; wait_ms(5))
        r = XGrabKeyboard(other, lock, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    CHECK(r == GrabSuccess, "a screen locker gets the keyboard from a mode");
    XCloseDisplay(other);
    wait_ms(150);
    toggle();
    CHECK(mode_on(), "Super+M works after unlocking");
    toggle();
}

int main(int argc, char **argv)
{
    if (argc < 2 || !getenv("I3M_SANDBOX_BUS")) {
        fprintf(stderr, "run it with make test-input: it presses keys and opens windows\n");
        return 2;
    }
    int ev, err, major = 2, minor = 2;
    d = XOpenDisplay(NULL);
    if (!d || !XQueryExtension(d, "XInputExtension", &xi, &ev, &err) || XIQueryVersion(d, &major, &minor)) return 2;
    XSetErrorHandler(ignore_error);
    root = DefaultRootWindow(d);
    XTestFakeMotionEvent(d, -1, 700, 500, CurrentTime);

    client a;
    open_client(&a, "first", true);
    if (!gets_focus(&a)) printf("  (no focus: is i3 running?)\n");
    pid_t app = start(argv[1]);
    CHECK(holds("Super+m") && holds("Super+Shift+m"), "i3-mouse runs and holds its shortcuts");

    focused_window_notices_nothing(&a);
    modes_follow_the_focus(&a);
    clicks_are_usable(&a);
    shortcuts_follow_the_focus(&a);
    others_are_heard(&a);

    int status = -1;
    kill(app, SIGTERM);
    waitpid(app, &status, 0);
    CHECK(WIFEXITED(status) && !WEXITSTATUS(status), "i3-mouse ran until the end and quit cleanly");
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
