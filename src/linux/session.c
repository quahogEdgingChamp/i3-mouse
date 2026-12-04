/* Sleep, the lock screen and screen lockers. A keyboard grab held while the
 * screen locks keeps the locker from taking the keyboard: i3lock then gives up
 * with "Cannot grab pointer/keyboard" and leaves the screen unlocked (warpd
 * #194). So i3-mouse leaves its modes and lets go of the keyboard when logind
 * says the machine goes to sleep or this session locks, when a screensaver
 * service says it starts, and when another client maps an override-redirect
 * window over a whole monitor, which i3lock, xsecurelock and slock do before
 * they grab. After waking and unlocking it reads the held keys again.
 *
 * D-Bus is asynchronous throughout. Without logind or a screensaver service
 * (a container, a test desktop) the window watch is all there is. */
#include <X11/Xlib.h>
#include <X11/extensions/shape.h>
#include <gio/gio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "x11.h"

#define LOGIND         "org.freedesktop.login1"
#define LOGIND_PATH    "/org/freedesktop/login1"
#define SCREENSAVER    "org.freedesktop.ScreenSaver"

static Window locker;        /* the full-monitor window we let go of the keyboard for */

static bool active_of(GVariant *params)
{
    gboolean on = FALSE;
    if (g_variant_is_of_type(params, G_VARIANT_TYPE("(b)"))) g_variant_get(params, "(b)", &on);
    return on;
}

static void on_sleep(GDBusConnection *bus, const gchar *sender, const gchar *path, const gchar *iface,
                     const gchar *signal, GVariant *params, gpointer data)
{
    (void)bus; (void)sender; (void)path; (void)iface; (void)signal; (void)data;
    if (active_of(params)) kb_suspend("the computer goes to sleep", false);
    else kb_wake();
}

static void on_lock(GDBusConnection *bus, const gchar *sender, const gchar *path, const gchar *iface,
                    const gchar *signal, GVariant *params, gpointer data)
{
    (void)bus; (void)sender; (void)path; (void)iface; (void)params; (void)data;
    if (!strcmp(signal, "Lock")) kb_suspend("the session locks", false);
    else if (!strcmp(signal, "Unlock")) kb_wake();
}

static void on_screensaver(GDBusConnection *bus, const gchar *sender, const gchar *path, const gchar *iface,
                           const gchar *signal, GVariant *params, gpointer data)
{
    (void)bus; (void)sender; (void)path; (void)iface; (void)signal; (void)data;
    if (active_of(params)) kb_suspend("the screensaver starts", false);
    else kb_wake();
}

/* Our login session: the one this process belongs to, else $XDG_SESSION_ID,
 * else logind's "auto" (the user's graphical session), for a copy started by
 * a systemd user service, which belongs to no session. */
static void got_session(GObject *src, GAsyncResult *res, gpointer by_pid)
{
    GDBusConnection *bus = G_DBUS_CONNECTION(src);
    GError *err = NULL;
    GVariant *v = g_dbus_connection_call_finish(bus, res, &err);
    if (v) {
        const char *path;
        g_variant_get(v, "(&o)", &path);
        g_dbus_connection_signal_subscribe(bus, LOGIND, LOGIND ".Session", NULL, path, NULL,
                                           G_DBUS_SIGNAL_FLAGS_NONE, on_lock, NULL, NULL);
        g_variant_unref(v);
        return;
    }
    if (by_pid) {
        g_error_free(err);
        const char *id = getenv("XDG_SESSION_ID");
        g_dbus_connection_call(bus, LOGIND, LOGIND_PATH, LOGIND ".Manager", "GetSession",
                               g_variant_new("(s)", id && id[0] ? id : "auto"), G_VARIANT_TYPE("(o)"),
                               G_DBUS_CALL_FLAGS_NONE, -1, NULL, got_session, NULL);
        return;
    }
    plat_log("i3-mouse: no logind session (%s); a screen locker is noticed by its window only\n", err->message);
    g_error_free(err);
}

static void got_system_bus(GObject *src, GAsyncResult *res, gpointer data)
{
    (void)src; (void)data;
    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_finish(res, &err);
    if (!bus) {
        plat_log("i3-mouse: no system bus (%s); sleep goes unnoticed\n", err->message);
        g_error_free(err);
        return;
    }
    g_dbus_connection_signal_subscribe(bus, LOGIND, LOGIND ".Manager", "PrepareForSleep", LOGIND_PATH, NULL,
                                       G_DBUS_SIGNAL_FLAGS_NONE, on_sleep, NULL, NULL);
    g_dbus_connection_call(bus, LOGIND, LOGIND_PATH, LOGIND ".Manager", "GetSessionByPID",
                           g_variant_new("(u)", (guint32)getpid()), G_VARIANT_TYPE("(o)"), G_DBUS_CALL_FLAGS_NONE,
                           -1, NULL, got_session, GINT_TO_POINTER(1));
}

/* The bus routes signals sent under a well-known name from whoever owns it, so
 * this costs nothing while no screensaver service runs. */
static void got_session_bus(GObject *src, GAsyncResult *res, gpointer data)
{
    (void)src; (void)data;
    GError *err = NULL;
    GDBusConnection *bus = g_bus_get_finish(res, &err);
    if (!bus) {
        plat_log("i3-mouse: no session bus (%s); screensavers go unnoticed\n", err->message);
        g_error_free(err);
        return;
    }
    g_dbus_connection_signal_subscribe(bus, SCREENSAVER, SCREENSAVER, "ActiveChanged", NULL, NULL,
                                       G_DBUS_SIGNAL_FLAGS_NONE, on_screensaver, NULL, NULL);
}

void session_start(void)
{
    g_bus_get(G_BUS_TYPE_SYSTEM, NULL, got_system_bus, NULL);
    g_bus_get(G_BUS_TYPE_SESSION, NULL, got_session_bus, NULL);
}

static bool covers_a_monitor(Window w)
{
    XWindowAttributes wa;
    x_trap_begin();
    bool ok = XGetWindowAttributes(xdpy, w, &wa);
    if (x_trap_end() || !ok) return false;
    int right = wa.x + wa.width + 2 * wa.border_width, bottom = wa.y + wa.height + 2 * wa.border_width;
    prect mons[MAX_MONITORS];
    int n = x_monitors(mons, MAX_MONITORS);
    for (int i = 0; i < n; i++)
        if (wa.x <= mons[i].x && wa.y <= mons[i].y && right >= mons[i].x + mons[i].w && bottom >= mons[i].y + mons[i].h)
            return true;
    return false;
}

/* The compositor's overlay window covers the screen too, but lets every click
 * through (an empty input shape); a locker's window does not. */
static bool takes_input(Window w)
{
    int n = 0, ordering;
    x_trap_begin();
    XRectangle *r = XShapeGetRectangles(xdpy, w, ShapeInput, &n, &ordering);
    bool failed = x_trap_end();
    if (r) XFree(r);
    return !failed && n > 0;
}

bool session_event(XEvent *e)
{
    if (e->type == MapNotify) {
        const XMapEvent *m = &e->xmap;
        if (m->event != xroot || !m->override_redirect || ov_owns(m->window) || !covers_a_monitor(m->window) ||
            !takes_input(m->window))
            return false;
        locker = m->window;
        kb_suspend("a full-screen window appeared, probably a screen locker", true);
        return true;
    }
    Window gone = e->type == UnmapNotify     ? e->xunmap.window
                : e->type == DestroyNotify ? e->xdestroywindow.window
                                           : None;
    if (!locker || gone != locker) return false;
    locker = None;
    kb_wake();
    return true;
}
