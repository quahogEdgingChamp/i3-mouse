/* i3-mouse --doctor: what the X11 backend sees, for bug reports and for finding
 * out why a chord does nothing. It opens a display connection of its own, so
 * it can run while another copy runs; that copy is found on the session bus,
 * and the chords it grabs on the marker window it keeps (x_ident). */
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/XInput2.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/Xrandr.h>
#include <X11/extensions/shape.h>
#include <gio/gio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../engine.h"
#include "app.h"
#include "describe.h"
#include "x11.h"

#define LABEL "%-15s"

/* A string property (UTF8_STRING or STRING), or "" when there is none. */
static void text_property(Window w, const char *name, char *out, size_t len)
{
    Atom actual;
    int format;
    unsigned long n = 0, after;
    unsigned char *data = NULL;
    out[0] = 0;
    x_trap_begin();
    int r = XGetWindowProperty(xdpy, w, x_atom(name), 0, 4096, False, AnyPropertyType, &actual, &format, &n, &after,
                               &data);
    if (!x_trap_end() && r == Success && data && format == 8) snprintf(out, len, "%.*s", (int)n, (const char *)data);
    if (data) XFree(data);
}

static void extensions(void)
{
    int ev, err, major = 0, minor = 0, opcode;
    printf(LABEL, "Extensions");
    if (XTestQueryExtension(xdpy, &ev, &err, &major, &minor)) printf("XTEST %d.%d", major, minor);
    else printf("XTEST missing");
    major = 2;
    minor = 4;
    if (XQueryExtension(xdpy, "XInputExtension", &opcode, &ev, &err) && XIQueryVersion(xdpy, &major, &minor) == Success)
        printf(", XInput %d.%d%s", major, minor, major == 2 && minor < 2 ? " (2.2 needed)" : "");
    else printf(", XInput missing");
    major = 1;
    minor = 6;
    if (XRRQueryExtension(xdpy, &ev, &err) && XRRQueryVersion(xdpy, &major, &minor))
        printf(", RandR %d.%d%s", major, minor, major == 1 && minor < 5 ? " (monitors need 1.5)" : "");
    else printf(", RandR missing");
    if (XShapeQueryExtension(xdpy, &ev, &err) && XShapeQueryVersion(xdpy, &major, &minor))
        printf(", Shape %d.%d", major, minor);
    else printf(", Shape missing (no overlay)");
    major = 5;
    minor = 0;
    if (XFixesQueryExtension(xdpy, &ev, &err) && XFixesQueryVersion(xdpy, &major, &minor))
        printf(", XFixes %d.%d\n", major, minor);
    else printf(", XFixes missing\n");
}

static void compositor(void)
{
    char sel[32];
    snprintf(sel, sizeof sel, "_NET_WM_CM_S%d", xscreen);
    Window owner = XGetSelectionOwner(xdpy, x_atom(sel));
    printf(LABEL, "Compositor");
    if (!owner) {
        printf("none: the overlay is cut to shape and the grid is not dimmed\n");
        return;
    }
    char name[128], cls[128], inst[128];
    text_property(owner, "_NET_WM_NAME", name, sizeof name);
    if (!name[0] && x_wm_class(owner, cls, sizeof cls, inst, sizeof inst)) snprintf(name, sizeof name, "%s", cls);
    printf("running%s%s%s: the overlay is see-through\n", name[0] ? " (" : "", name, name[0] ? ")" : "");
}

static void monitors(void)
{
    /* x_read_scale never goes below 1, so a scale of 1 only says Xft.dpi is not above 96 */
    double scale = x_read_scale();
    if (scale > 1) printf(LABEL "%g pixels per point (Xft.dpi %g)\n", "Scale", scale, scale * 96);
    else printf(LABEL "1 pixel per point (Xft.dpi 96 or less, or not set)\n", "Scale");
    int ev, err, n = 0;
    XRRMonitorInfo *m = XRRQueryExtension(xdpy, &ev, &err) ? XRRGetMonitors(xdpy, xroot, True, &n) : NULL;
    if (!m || !n) {
        printf(LABEL "the whole screen, %dx%d pixels\n", "Monitors", DisplayWidth(xdpy, xscreen),
               DisplayHeight(xdpy, xscreen));
    }
    for (int i = 0; i < n; i++) {
        char *name = m[i].name ? XGetAtomName(xdpy, m[i].name) : NULL;
        printf(LABEL "%s %dx%d+%d+%d pixels%s\n", i ? "" : "Monitors", name ? name : "?", m[i].width, m[i].height,
               m[i].x, m[i].y, m[i].primary ? ", primary" : "");
        if (name) XFree(name);
    }
    if (m) XRRFreeMonitors(m);
}

static void window_manager(void)
{
    unsigned long n = 0;
    unsigned long *check = x_longs(xroot, x_atom("_NET_SUPPORTING_WM_CHECK"), XA_WINDOW, &n);
    char name[128] = "";
    if (check && n) text_property((Window)check[0], "_NET_WM_NAME", name, sizeof name);
    if (check) XFree(check);
    printf(LABEL "%s\n", "Window manager", name[0] ? name : "unknown (no _NET_SUPPORTING_WM_CHECK)");
}

/* The unique name of the running copy on the session bus, or "". */
static void running_copy(char *out, size_t len)
{
    out[0] = 0;
    GDBusConnection *bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
    if (!bus) return;
    GVariant *v = g_dbus_connection_call_sync(bus, "org.freedesktop.DBus", "/org/freedesktop/DBus",
                                              "org.freedesktop.DBus", "GetNameOwner", g_variant_new("(s)", APP_ID),
                                              G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, 2000, NULL, NULL);
    if (v) {
        const char *owner;
        g_variant_get(v, "(&s)", &owner);
        snprintf(out, len, "%s", owner);
        g_variant_unref(v);
    }
    g_object_unref(bus);
}

/* The chords the running copy grabs, one per line, or "". */
static void held_by_copy(char *out, size_t len)
{
    char sel[40];
    snprintf(sel, sizeof sel, X_IDENT_SELECTION, xscreen);
    Window w = XGetSelectionOwner(xdpy, x_atom(sel));
    out[0] = 0;
    if (w) text_property(w, X_HELD_PROPERTY, out, len);
}

static bool listed(const char *lines, const char *chord)
{
    size_t n = strlen(chord);
    for (const char *p = lines; (p = strstr(p, chord)); p += n)
        if ((p == lines || p[-1] == '\n') && p[n] == '\n') return true;
    return false;
}

/* The probe tries the root window, where another program's grab comes first. The
 * running copy grabs there only while no window has the focus. */
static bool copy_grabs_on_root(void)
{
    Window w;
    int revert;
    XGetInputFocus(xdpy, &w, &revert);
    return w == None || w == PointerRoot || w == xroot;
}

static void chords(bool copy_runs)
{
    char held[4096];
    held_by_copy(held, sizeof held);
    bool on_root = copy_grabs_on_root();
    const config *c = engine_config();
    printf("Chords of the default mode:\n");
    int shown = 0;
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        if (b->mode != MODE_DEFAULT) continue;
        bool seen = false;
        for (int j = 0; j < i && !seen; j++)
            seen = c->binds[j].mode == MODE_DEFAULT && c->binds[j].key == b->key && c->binds[j].mods == b->mods;
        if (seen) continue;
        char chord[64], what[64] = "";
        describe_config_chord(b->key, b->mods, chord, sizeof chord);
        if (b->ncmds && b->cmds[0].type == CMD_MODE)
            snprintf(what, sizeof what, "mode %s", describe_mode_name(c, b->cmds[0].arg));
        int r = kb_probe_chord(b->key, b->mods);
        const char *state = r < 0 ? "not on this keyboard"
                          : listed(held, chord) && (!r || on_root) ? "held by the running copy"
                          : r ? "taken by another program, probably an i3 bindsym"
                          : copy_runs ? "free (the running copy is not grabbing it now)"
                          : "free";
        printf("  %-18s %-14s %s\n", chord, what, state);
        shown++;
    }
    if (!shown) printf("  none: only i3-mouse --mode can start a mode\n");
}

static void files(void)
{
    const char *path = engine_config_path(), *err = engine_last_error();
    printf(LABEL "%s", "Config", path[0] ? path : "built-in (no config file)");
    if (err[0]) printf("\n" LABEL "error: %s; the built-in config runs until it is fixed\n", "", err);
    else printf(", loads fine\n");

    char log[512];
    struct stat st;
    x_log_path(log, sizeof log);
    if (stat(log, &st) == 0) printf(LABEL "%s, %lld KB\n", "Log", log, ((long long)st.st_size + 1023) / 1024);
    else printf(LABEL "%s, not written yet (started from a terminal, i3-mouse logs there)\n", "Log", log);

    const char *cfg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    char autostart[512];
    if (cfg && cfg[0] == '/') snprintf(autostart, sizeof autostart, "%s/autostart/" APP_ID ".desktop", cfg);
    else snprintf(autostart, sizeof autostart, "%s/.config/autostart/" APP_ID ".desktop", home ? home : "");
    printf(LABEL "%s %s\n", "Autostart", autostart, stat(autostart, &st) == 0 ? "exists" : "does not exist");
}

int app_doctor(void)
{
    printf("i3-mouse %s\n\n", app_version());
    const char *type = getenv("XDG_SESSION_TYPE"), *desktop = getenv("XDG_CURRENT_DESKTOP"), *wl = x_wayland();
    printf(LABEL "%s, desktop %s\n", "Session", type && type[0] ? type : "type unknown",
           desktop && desktop[0] ? desktop : "unknown");
    if (wl) printf(LABEL "Wayland: %s\n", "", wl);

    const char *display = getenv("DISPLAY");
    bool open = x_open();
    printf(LABEL "%s", "Display", display && display[0] ? display : "DISPLAY not set");
    if (open) printf(", %s release %d\n", ServerVendor(xdpy), VendorRelease(xdpy));
    else printf("\n");

    if (open) {
        int ev, err, major, minor, opcode;
        major = 2;
        minor = 2;
        if (!XTestQueryExtension(xdpy, &ev, &err, &major, &minor))
            x_set_problem("The X server has no XTEST extension.");
        else if (!XQueryExtension(xdpy, "XInputExtension", &opcode, &ev, &err) ||
                 XIQueryVersion(xdpy, &major, &minor) != Success || (major == 2 && minor < 2))
            x_set_problem("The X server has no XInput 2.2 extension.");
        extensions();
        compositor();
        monitors();
        window_manager();
        char wheel[160];
        wheel_describe(wheel, sizeof wheel);
        printf(LABEL "%s\n", "Scrolling", wheel);
    }

    char copy[128];
    running_copy(copy, sizeof copy);
    if (copy[0]) printf(LABEL "a copy runs (%s is %s on the session bus)\n", "i3-mouse", APP_ID, copy);
    else printf(LABEL "no copy runs\n", "i3-mouse");
    printf("\n");
    if (open) chords(copy[0] != 0);
    printf("\n");
    files();

    /* a config that does not load is a problem too, even though i3-mouse runs on */
    const char *problem = app_problem();
    bool config_broken = engine_last_error()[0] != 0;
    printf("\n%s\n", problem[0] ? problem
                     : config_broken ? "The config file has an error; i3-mouse runs on the built-in config."
                                     : "No problem found.");
    if (open) XCloseDisplay(xdpy);
    xdpy = NULL;
    return problem[0] || config_broken ? 1 : 0;
}
