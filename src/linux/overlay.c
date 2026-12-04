/* The overlay on X11: the ring around the pointer, hints and the grid (one
 * window per monitor), and the cheat sheet. Each is an override-redirect window
 * of the 32-bit ARGB visual with an empty input shape, so clicks go through to
 * the windows below (keynav #79), and WM_CLASS "i3-mouse" for picom rules.
 * draw.h paints into a cairo image, which is then copied into the window.
 *
 * With a compositor the windows are see-through. Without one an ARGB window
 * shows its transparent parts black, so each window is cut to the pixels it
 * draws instead, and the grid leaves out its dimming. Windows are raised on
 * every show and redraw, since other override-redirect windows can cover them
 * (warpd #134), and are made anew when the monitors change (warpd #164). */
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/Xfixes.h>
#include <X11/extensions/shape.h>
#include <cairo-xlib.h>
#include <cairo.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../engine.h"
#include "app.h"
#include "draw.h"
#include "x11.h"

#define CHEAT_MARGIN 24      /* points between the cheat sheet and the monitor's edges */
#define CHEAT_AVOID  40      /* points: a pointer this close sends the sheet to the other corner */
#define MAX_HINTS    1024    /* the engine's own limit */

typedef struct {
    Window           win;
    cairo_surface_t *xs;     /* the window, to copy img into */
    cairo_surface_t *img;    /* what it shows, ARGB32 premultiplied; NULL while hidden */
    int              x, y, w, h;
    bool             mapped, shaped;
} ovwin;

static bool ready;           /* ov_init found what the overlay needs */
static Visual *visual;
static Colormap cmap;
static Atom cm_atom;         /* _NET_WM_CM_S<screen>, owned by the compositor */
static int xfixes_event = -1;
static bool composited;

static overlay_t ov;         /* the engine's last overlay state, with its strings copied */
static char ov_typed[8];
static hint_t ov_hints[MAX_HINTS];

static ovwin ring;
static uint32_t ring_color;  /* what the ring was last drawn with */
static bool ring_drag;
static ovwin screens[MAX_MONITORS];
static int nscreens;
static ovwin sheet;
static bool sheet_on;

/* ------------------------------------------------------------------ windows */

static void ovwin_create(ovwin *o, int x, int y, int w, int h)
{
    XSetWindowAttributes a = {0};
    a.override_redirect = True;
    a.colormap = cmap;
    a.border_pixel = 0;
    a.background_pixel = 0;
    a.event_mask = ExposureMask;
    *o = (ovwin){.x = x, .y = y, .w = w, .h = h};
    o->win = XCreateWindow(xdpy, xroot, x, y, (unsigned)w, (unsigned)h, 0, 32, InputOutput, visual,
                           CWOverrideRedirect | CWColormap | CWBorderPixel | CWBackPixel | CWEventMask, &a);
    XShapeCombineRectangles(xdpy, o->win, ShapeInput, 0, 0, NULL, 0, ShapeSet, Unsorted);
    char name[] = "i3-mouse";
    XClassHint ch = {name, name};
    XSetClassHint(xdpy, o->win, &ch);
    XStoreName(xdpy, o->win, name);
    o->xs = cairo_xlib_surface_create(xdpy, o->win, visual, w, h);
}

static void ovwin_drop_image(ovwin *o)
{
    if (o->img) cairo_surface_destroy(o->img);
    o->img = NULL;
}

static void ovwin_destroy(ovwin *o)
{
    if (!o->win) return;
    ovwin_drop_image(o);
    cairo_surface_destroy(o->xs);
    XDestroyWindow(xdpy, o->win);
    *o = (ovwin){0};
}

static void ovwin_place(ovwin *o, int x, int y, int w, int h)
{
    if (!o->win) {
        ovwin_create(o, x, y, w, h);
        return;
    }
    if (x == o->x && y == o->y && w == o->w && h == o->h) return;
    XMoveResizeWindow(xdpy, o->win, x, y, (unsigned)w, (unsigned)h);
    if (w != o->w || h != o->h) {
        cairo_xlib_surface_set_size(o->xs, w, h);
        ovwin_drop_image(o);
    }
    o->x = x;
    o->y = y;
    o->w = w;
    o->h = h;
}

static void ovwin_hide(ovwin *o)
{
    if (o->mapped) XUnmapWindow(xdpy, o->win);
    o->mapped = false;
    ovwin_drop_image(o);
}

static void ovwin_present(ovwin *o)
{
    if (!o->img || !o->mapped) return;
    cairo_t *cr = cairo_create(o->xs);
    cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
    cairo_set_source_surface(cr, o->img, 0, 0);
    cairo_paint(cr);
    cairo_destroy(cr);
    cairo_surface_flush(o->xs);
}

/* A cleared image of the window's size to draw into. */
static cairo_t *ovwin_begin(ovwin *o)
{
    if (!o->img) o->img = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, o->w, o->h);
    cairo_t *cr = cairo_create(o->img);
    cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
    cairo_paint(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    return cr;
}

/* Without a compositor: a bounding shape of the pixels more than half opaque,
 * and those pixels at full strength, since the server shows the colour values
 * as they are and premultiplied ones would come out dark. */
static void cut_to_shape(ovwin *o)
{
    int stride = cairo_image_surface_get_stride(o->img), bstride = (o->w + 7) / 8;
    unsigned char *data = cairo_image_surface_get_data(o->img);
    char *bits = calloc((size_t)bstride * (size_t)o->h, 1);
    if (!bits) return;
    for (int y = 0; y < o->h; y++) {
        uint32_t *row = (uint32_t *)(void *)(data + (size_t)y * (size_t)stride);
        for (int x = 0; x < o->w; x++) {
            uint32_t p = row[x], a = p >> 24;
            if (a < 128) continue;
            bits[(size_t)y * (size_t)bstride + (size_t)(x / 8)] |= (char)(1 << (x % 8));
            if (a == 255) continue;
            uint32_t r = ((p >> 16) & 0xff) * 255 / a, g = ((p >> 8) & 0xff) * 255 / a, b = (p & 0xff) * 255 / a;
            row[x] = 0xff000000u | r << 16 | g << 8 | b;
        }
    }
    cairo_surface_mark_dirty(o->img);
    Pixmap mask = XCreateBitmapFromData(xdpy, o->win, bits, (unsigned)o->w, (unsigned)o->h);
    XShapeCombineMask(xdpy, o->win, ShapeBounding, 0, 0, mask, ShapeSet);
    XFreePixmap(xdpy, mask);
    free(bits);
    o->shaped = true;
}

/* Shows the drawing: cut to shape when nothing composites, mapped or raised to
 * the top, and copied in. */
static void ovwin_finish(ovwin *o, cairo_t *cr)
{
    cairo_destroy(cr);
    cairo_surface_flush(o->img);
    if (!composited) {
        cut_to_shape(o);
    } else if (o->shaped) {
        XShapeCombineMask(xdpy, o->win, ShapeBounding, 0, 0, None, ShapeSet);
        o->shaped = false;
    }
    if (o->mapped) XRaiseWindow(xdpy, o->win);
    else XMapRaised(xdpy, o->win);
    o->mapped = true;
    ovwin_present(o);
}

/* The cheat sheet above the hints, the ring above everything. */
static void restack(void)
{
    if (sheet.mapped) XRaiseWindow(xdpy, sheet.win);
    if (ring.mapped) XRaiseWindow(xdpy, ring.win);
}

/* ------------------------------------------------------------------ ring */

static void update_ring(void)
{
    if (!ov.visible || !ov.indicator) {
        ovwin_hide(&ring);
        return;
    }
    const config *c = engine_config();
    double scale = app_scale(), diameter = fmax(6, c->indicator_size);
    int n = (int)ceil(diameter * scale);
    int x = (int)lround(ov.cx * scale - n / 2.0), y = (int)lround(ov.cy * scale - n / 2.0);
    uint32_t col = ov.dragging ? c->color_indicator_drag : c->color_indicator;
    bool redraw = !ring.mapped || n != ring.w || col != ring_color || ov.dragging != ring_drag;
    if (ring.win && n == ring.w && (x != ring.x || y != ring.y)) {
        /* moved and raised in one request: it follows the pointer every tick */
        XWindowChanges wc = {.x = x, .y = y, .stack_mode = Above};
        XConfigureWindow(xdpy, ring.win, CWX | CWY | CWStackMode, &wc);
        ring.x = x;
        ring.y = y;
    }
    ovwin_place(&ring, x, y, n, n);
    if (!redraw) return;
    cairo_t *cr = ovwin_begin(&ring);
    draw_ring(cr, n / 2.0, n / 2.0, diameter, col, ov.dragging, scale);
    ovwin_finish(&ring, cr);
    ring_color = col;
    ring_drag = ov.dragging;
}

/* ------------------------------------------------------------------ hints and grid */

static bool screens_wanted(void) { return ov.visible && (ov.nhints > 0 || ov.grid); }

/* One monitor's share: the grid's dimming and area, and the hints that fall on
 * it, in this window's pixels. */
static void draw_screen(ovwin *o)
{
    const config *c = engine_config();
    double scale = app_scale();
    cairo_t *cr = ovwin_begin(o);
    if (ov.grid) {
        prect a = {ov.grid_rect.x * scale - o->x, ov.grid_rect.y * scale - o->y, ov.grid_rect.w * scale,
                   ov.grid_rect.h * scale};
        draw_grid(cr, o->w, o->h, a, c->color_grid, composited, scale);
    }
    size_t tl = strlen(ov_typed);
    for (int i = 0; i < ov.nhints; i++) {
        const hint_t *h = &ov_hints[i];
        if (strncmp(h->label, ov_typed, tl)) continue;
        double x = h->x * scale - o->x, y = h->y * scale - o->y;
        if (x < 0 || x >= o->w || y < 0 || y >= o->h) continue;
        draw_hint(cr, x, y, h->label, (int)tl, c, scale);
    }
    ovwin_finish(o, cr);
}

static void update_screens(void)
{
    if (!screens_wanted()) {
        for (int i = 0; i < nscreens; i++) ovwin_hide(&screens[i]);
        return;
    }
    if (!nscreens) {
        prect px[MAX_MONITORS];
        int n = x_monitors(px, MAX_MONITORS);
        for (int i = 0; i < n; i++)
            ovwin_create(&screens[i], (int)px[i].x, (int)px[i].y, (int)px[i].w, (int)px[i].h);
        nscreens = n;
    }
    for (int i = 0; i < nscreens; i++) draw_screen(&screens[i]);
}

void plat_overlay(const overlay_t *o)
{
    int nh = o->nhints < 0 ? 0 : o->nhints > MAX_HINTS ? MAX_HINTS : o->nhints;
    const char *typed = o->typed ? o->typed : "";
    bool big_changed = o->visible != ov.visible || nh != ov.nhints || o->grid != ov.grid ||
                       memcmp(&o->grid_rect, &ov.grid_rect, sizeof ov.grid_rect) || strcmp(typed, ov_typed) ||
                       (nh && memcmp(o->hints, ov_hints, (size_t)nh * sizeof *ov_hints));
    ov = *o;
    ov.nhints = nh;
    if (nh) memcpy(ov_hints, o->hints, (size_t)nh * sizeof *ov_hints);
    ov.hints = ov_hints;
    snprintf(ov_typed, sizeof ov_typed, "%s", typed);
    ov.typed = ov_typed;
    if (!ready) return;
    if (big_changed) update_screens();
    update_ring();
    if (big_changed) restack();
    XFlush(xdpy);
}

/* ------------------------------------------------------------------ cheat sheet */

static bool is_dock(Window w)
{
    unsigned long n = 0;
    unsigned long *types = x_longs(w, x_atom("_NET_WM_WINDOW_TYPE"), XA_ATOM, &n);
    bool dock = false;
    for (unsigned long i = 0; i < n; i++) dock |= types[i] == x_atom("_NET_WM_WINDOW_TYPE_DOCK");
    if (types) XFree(types);
    return dock;
}

/* A dock (a bar such as i3bar) at the bottom of monitor m: how far up it reaches. */
static double dock_reach_of(Window w, prect m)
{
    if (!is_dock(w)) return 0;
    XWindowAttributes wa;
    int x, y;
    Window child;
    x_trap_begin();
    bool ok = XGetWindowAttributes(xdpy, w, &wa) && XTranslateCoordinates(xdpy, w, xroot, 0, 0, &x, &y, &child);
    if (x_trap_end() || !ok || wa.map_state != IsViewable) return 0;
    bool across = x < m.x + m.w && x + wa.width > m.x;
    bool at_bottom = y + wa.height >= m.y + m.h - 2 && y > m.y + m.h / 2;
    return across && at_bottom ? m.y + m.h - y : 0;
}

/* How far up from monitor m's bottom edge docks reach. They are top-level
 * windows or, under a reparenting window manager such as i3, inside one. */
static double dock_reach(prect m)
{
    double reach = 0;
    Window r, parent, *kids = NULL;
    unsigned nkids = 0;
    if (!XQueryTree(xdpy, xroot, &r, &parent, &kids, &nkids)) return 0;
    for (unsigned i = 0; i < nkids; i++) {
        reach = fmax(reach, dock_reach_of(kids[i], m));
        Window *inner = NULL;
        unsigned ninner = 0;
        x_trap_begin();
        bool ok = XQueryTree(xdpy, kids[i], &r, &parent, &inner, &ninner);
        x_trap_end();
        for (unsigned j = 0; ok && j < ninner; j++) reach = fmax(reach, dock_reach_of(inner[j], m));
        if (inner) XFree(inner);
    }
    if (kids) XFree(kids);
    return reach;
}

/* Bottom right of the monitor with the pointer, above a bottom dock; bottom
 * left when the pointer is near that spot, as on macOS. */
static void draw_sheet(void)
{
    const config *c = engine_config();
    double scale = app_scale();
    int w = 0, h = 0;
    draw_cheatsheet_size(c, engine_mode(), scale, &w, &h);
    if (w < 1 || h < 1) return;

    Window r, child;
    int px = 0, py = 0, wx, wy;
    unsigned mask;
    XQueryPointer(xdpy, xroot, &r, &child, &px, &py, &wx, &wy, &mask);
    prect mons[MAX_MONITORS];
    int n = x_monitors(mons, MAX_MONITORS);
    prect m = mons[0];
    for (int i = 0; i < n; i++)
        if (px >= mons[i].x && px < mons[i].x + mons[i].w && py >= mons[i].y && py < mons[i].y + mons[i].h) m = mons[i];

    double margin = CHEAT_MARGIN * scale, avoid = CHEAT_AVOID * scale;
    double x = m.x + m.w - margin - w, y = m.y + m.h - dock_reach(m) - margin - h;
    if (px >= x - avoid && px < x + w + avoid && py >= y - avoid && py < y + h + avoid) x = m.x + margin;
    /* a sheet larger than its monitor keeps its title in view rather than
     * spilling onto the monitor next to it */
    x = fmax(x, m.x);
    y = fmax(y, m.y);
    ovwin_place(&sheet, (int)lround(x), (int)lround(y), w, h);
    cairo_t *cr = ovwin_begin(&sheet);
    draw_cheatsheet(cr, c, engine_mode(), scale);
    ovwin_finish(&sheet, cr);
    restack();
}

void app_cheat_sheet(bool show)
{
    if (!ready) return;
    sheet_on = show;
    if (show) draw_sheet();
    else ovwin_hide(&sheet);
    XFlush(xdpy);
}

bool app_cheat_sheet_visible(void) { return sheet_on; }

/* ------------------------------------------------------------------ changes */

void ov_refresh(bool reloaded)
{
    if (!ready) return;
    if (reloaded && screens_wanted()) {
        update_screens();
        restack();
    }
    if (sheet_on) draw_sheet();
    XFlush(xdpy);
}

/* Monitors, the scale or the compositor changed: every window is made anew. */
void ov_screens_changed(void)
{
    if (!ready) return;
    for (int i = 0; i < nscreens; i++) ovwin_destroy(&screens[i]);
    nscreens = 0;
    ovwin_destroy(&ring);
    ovwin_destroy(&sheet);
    update_screens();
    update_ring();
    if (sheet_on) draw_sheet();
    restack();
    XFlush(xdpy);
}

void ov_hide_all(void)
{
    if (!ready) return;
    sheet_on = false;
    ovwin_hide(&sheet);
    ovwin_hide(&ring);
    for (int i = 0; i < nscreens; i++) ovwin_hide(&screens[i]);
    XFlush(xdpy);
}

bool ov_owns(Window w)
{
    if (!w) return false;
    if (w == ring.win || w == sheet.win) return true;
    for (int i = 0; i < nscreens; i++)
        if (w == screens[i].win) return true;
    return false;
}

static void compositor_changed(void)
{
    bool now = XGetSelectionOwner(xdpy, cm_atom) != None;
    if (now == composited) return;
    composited = now;
    plat_log(now ? "i3-mouse: a compositor runs; the overlay is see-through\n"
                 : "i3-mouse: no compositor; the overlay is cut to shape\n");
    ov_screens_changed();
    x_ui_event(APP_EVENT_COMPOSITOR);
}

bool ov_event(XEvent *e)
{
    if (e->type == Expose) {
        if (!ov_owns(e->xexpose.window)) return false;
        if (e->xexpose.count) return true;
        if (e->xexpose.window == ring.win) ovwin_present(&ring);
        else if (e->xexpose.window == sheet.win) ovwin_present(&sheet);
        for (int i = 0; i < nscreens; i++)
            if (e->xexpose.window == screens[i].win) ovwin_present(&screens[i]);
        return true;
    }
    if (xfixes_event >= 0 && e->type == xfixes_event + XFixesSelectionNotify) {
        if (((XFixesSelectionNotifyEvent *)e)->selection == cm_atom) compositor_changed();
        return true;
    }
    return false;
}

bool app_compositor(void) { return composited; }

void ov_init(void)
{
    char name[32];
    snprintf(name, sizeof name, "_NET_WM_CM_S%d", xscreen);
    cm_atom = x_atom(name);
    int err, major = 5, minor = 0;
    if (XFixesQueryExtension(xdpy, &xfixes_event, &err) && XFixesQueryVersion(xdpy, &major, &minor))
        XFixesSelectSelectionInput(xdpy, xroot, cm_atom, XFixesSetSelectionOwnerNotifyMask |
                                   XFixesSelectionWindowDestroyNotifyMask | XFixesSelectionClientCloseNotifyMask);
    else
        xfixes_event = -1;   /* the compositor is then only looked for at startup */
    composited = XGetSelectionOwner(xdpy, cm_atom) != None;

    int shape_event;
    XVisualInfo vi;
    if (!XShapeQueryExtension(xdpy, &shape_event, &err)) {
        plat_log("i3-mouse: the X server has no SHAPE extension; the overlay is off\n");
    } else if (!XMatchVisualInfo(xdpy, xscreen, 32, TrueColor, &vi)) {
        plat_log("i3-mouse: the X server has no 32-bit visual; the overlay is off\n");
    } else {
        visual = vi.visual;
        cmap = XCreateColormap(xdpy, xroot, visual, AllocNone);
        ready = true;
    }
}
