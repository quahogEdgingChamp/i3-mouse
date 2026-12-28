/* Wheel clicks on X11.
 *
 * A click goes out through XTest as a relative step on the scroll axis of a
 * real pointer that has one (XInput 2.1 smooth scrolling). The server reports
 * it the way it reports that pointer's own wheel: as a smooth-scroll motion to
 * XInput 2 clients, and as buttons 4 to 7, flagged emulated, to the others.
 * Plain XTest buttons come from the XTEST device, which has no scroll axes,
 * and some clients drop them while any pointer has some: kitty 0.46 to 0.49
 * does (kitty issue #9958). With no such pointer (Xvfb, some virtual
 * machines) clicks go out as buttons 4 to 7, which every client then takes.
 *
 * Clients measure a scroll as the change from the axis value they saw last.
 * GTK forgets that value when the pointer enters a window or the device behind
 * the pointer changes, which our own XTest moves and clicks do; kitty when the
 * pointer leaves a window. The first event after that only sets the value, so
 * a click there would be lost: a step of 0 goes first to set it. Qt instead
 * asks the server for the value when the device changes, and by then the
 * server may have taken in the clicks sent right behind: so after that step
 * the clicks wait a moment, until every client has seen the change.
 *
 * Every step carries the axes from 0 on, 0 for x, y and the rest: X.Org
 * (21.1.26 at least) takes the values of a step that starts at a later axis
 * from the wrong place in its request, so they all arrive as 0. */
#include <X11/Xatom.h>
#include <X11/extensions/XInput.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>
#include <glib.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "x11.h"

#define CLICK_POINTS 40.0   /* points of scrolling per wheel click */
#define KEYS_GAP     0.1    /* seconds without a call: the scroll keys were let go */
#define GESTURE_GAP  0.5    /* seconds without a call that start a new scroll */
#define SETTLE_MS    40     /* how long clicks wait after a step of 0 */
#define MAX_AXES     36     /* the X server's MAX_VALUATORS */

enum { HORIZONTAL, VERTICAL };

typedef struct {
    XID    id;              /* the XInput device; 0: none, use buttons */
    char   name[64];
    int    axis[2];         /* valuator of each direction; -1: none */
    double step[2];         /* the value change of one click (the axis increment) */
    bool   finger;          /* a touchpad or touchscreen */
} scroller;

static scroller cur;        /* where clicks go */
static XDevice *dev;        /* cur.id, opened for XTest */
static double last_call = -1;   /* plat_scroll's last call */
static bool starting = true;    /* the next click starts a scroll */
static bool reset;              /* clients may have forgotten the axis value */
static double left_x, left_y;   /* points of this scroll not yet sent as a click */
static int wait_x, wait_y;      /* clicks waiting for clients to take in a step of 0 */
static guint settle_id;         /* the timeout that sends them */

/* Touchpads scroll by finger distance, and kitty reads their steps as pixels:
 * a wheel is a better device to speak for. */
static bool finger_based(const XIDeviceInfo *d)
{
    for (int i = 0; i < d->num_classes; i++)
        if (d->classes[i]->type == XITouchClass) return true;
    Atom tapping = XInternAtom(xdpy, "libinput Tapping Enabled", True);
    if (tapping == None) return false;
    Atom type = None;
    int format;
    unsigned long n, after;
    unsigned char *data = NULL;
    XIGetProperty(xdpy, d->deviceid, tapping, 0, 1, False, AnyPropertyType, &type, &format, &n, &after, &data);
    if (data) XFree(data);
    return type != None;
}

/* The enabled pointer with a vertical scroll axis, a wheel before a touchpad;
 * with none, one with only a horizontal axis; else none (id 0). */
static scroller find(void)
{
    scroller best = {.id = 0};
    int best_rank = 4, n = 0;
    x_trap_begin();
    XIDeviceInfo *info = XIQueryDevice(xdpy, XIAllDevices, &n);
    for (int i = 0; i < n; i++) {
        const XIDeviceInfo *d = &info[i];
        if (d->use != XISlavePointer || !d->enabled) continue;
        scroller s = {.id = (XID)d->deviceid, .axis = {-1, -1}};
        for (int c = 0; c < d->num_classes; c++) {
            if (d->classes[c]->type != XIScrollClass) continue;
            const XIScrollClassInfo *k = (const XIScrollClassInfo *)d->classes[c];
            int dir = k->scroll_type == XIScrollTypeHorizontal ? HORIZONTAL : VERTICAL;
            if (s.axis[dir] < 0 && k->number < MAX_AXES && fabs(k->increment) >= 1) {
                s.axis[dir] = k->number;
                s.step[dir] = k->increment;
            }
        }
        if (s.axis[VERTICAL] < 0 && s.axis[HORIZONTAL] < 0) continue;
        s.finger = finger_based(d);
        int rank = (s.axis[VERTICAL] < 0) * 2 + s.finger;
        if (rank >= best_rank) continue;
        snprintf(s.name, sizeof s.name, "%s", d->name + strspn(d->name, " "));
        best = s;
        best_rank = rank;
    }
    if (info) XIFreeDeviceInfo(info);
    if (x_trap_end()) best.id = 0;      /* a device went away while we looked */
    return best;
}

/* Looked up again at the start of every scroll, so a mouse plugged in, taken
 * out or turned off since is followed. */
static void choose(void)
{
    scroller s = find();
    if (s.id == cur.id && dev) {
        cur = s;
        return;
    }
    if (dev) XCloseDevice(xdpy, dev);
    dev = NULL;
    cur = s;
    if (!cur.id) return;
    x_trap_begin();
    dev = XOpenDevice(xdpy, cur.id);
    if (x_trap_end() && dev) {
        XCloseDevice(xdpy, dev);
        dev = NULL;
    }
    if (!dev) cur.id = 0;
}

/* A relative step of the scroll axes, in clicks: x and y stay where they are. */
static void step(int h, int v)
{
    int axes[MAX_AXES] = {0}, n = 0, by[2] = {h, v};
    for (int dir = 0; dir < 2; dir++) {
        int a = cur.axis[dir];
        if (a < 0) continue;
        axes[a] = (int)lround(by[dir] * cur.step[dir]);
        if (a >= n) n = a + 1;
    }
    XTestFakeDeviceMotionEvent(xdpy, dev, True, 0, axes, n, CurrentTime);
}

static void button(unsigned b, int n)
{
    for (int i = 0; i < n; i++) {
        XTestFakeButtonEvent(xdpy, b, True, CurrentTime);
        XTestFakeButtonEvent(xdpy, b, False, CurrentTime);
    }
}

/* n clicks in one direction: down or right when n > 0. One step per click,
 * as a wheel sends them. */
static void clicks(int dir, int n)
{
    if (!n) return;
    if (!dev || cur.axis[dir] < 0) {
        unsigned b = dir == VERTICAL ? (n > 0 ? 5 : 4) : (n > 0 ? 7 : 6);
        button(b, abs(n));
        return;
    }
    int one = n > 0 ? 1 : -1;
    for (int i = 0; i < abs(n); i++) step(dir == HORIZONTAL ? one : 0, dir == VERTICAL ? one : 0);
}

void wheel_pointer_used(void) { reset = true; }

static void send_waiting(void)
{
    clicks(VERTICAL, wait_y);
    clicks(HORIZONTAL, wait_x);
    wait_x = wait_y = 0;
    XFlush(xdpy);
}

/* While the pointer also moves, the clicks don't wait for it to stop: a step
 * of 0 still goes first, without a wait. */
static gboolean settled(gpointer data)
{
    (void)data;
    settle_id = 0;
    if (!xdpy) return G_SOURCE_REMOVE;
    if (dev && reset) step(0, 0);
    reset = false;
    send_waiting();
    return G_SOURCE_REMOVE;
}

/* A key press starts afresh: what was left of the last scroll is dropped, and
 * the first amount is a click at least, so a tap always scrolls, even with a
 * scroll_step under a click. Carried over, less than a click the other way
 * would swallow the tap. */
static void add(double *left, double d, bool pressed)
{
    if (!d) return;
    if (pressed || *left * d < 0) *left = copysign(fmax(fabs(d), CLICK_POINTS), d);
    else *left += d;
}

void plat_scroll(double dx, double dy, unsigned mods)
{
    (void)mods;
    if (!xdpy || x_keys_only) return;
    x_finish_click();
    double now = plat_now(), gap = last_call < 0 ? GESTURE_GAP + 1 : now - last_call;
    last_call = now;
    if (gap > GESTURE_GAP) starting = true;
    add(&left_x, dx, gap > KEYS_GAP);
    add(&left_y, dy, gap > KEYS_GAP);
    int nx = (int)(left_x / CLICK_POINTS), ny = (int)(left_y / CLICK_POINTS);
    if (!nx && !ny) return;
    left_x -= nx * CLICK_POINTS;
    left_y -= ny * CLICK_POINTS;
    wait_x += nx;
    wait_y += ny;
    if (starting) choose();
    if (dev && (starting || reset)) {
        step(0, 0);
        XFlush(xdpy);
        if (!settle_id) settle_id = g_timeout_add(SETTLE_MS, settled, NULL);
    }
    starting = reset = false;
    if (!settle_id) send_waiting();
}

void wheel_describe(char *out, size_t len)
{
    scroller s = find();
    if (!s.id) snprintf(out, len, "as wheel buttons 4-7 (no pointer has smooth-scroll axes)");
    else
        snprintf(out, len, "through the scroll axes of \"%s\" (XInput device %lu%s)", s.name, (unsigned long)s.id,
                 s.finger ? ", a touchpad" : "");
}
