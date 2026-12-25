/* The overlay on Windows: the ring around the pointer (a small window that
 * follows it), one window per display for hints and the grid, and the cheat
 * sheet. Each is a layered window, see-through by the pixel, that is never
 * active, never in the taskbar, and lets clicks through.
 *
 * plat_overlay only notes what to show. The drawing waits for ov_flush, after
 * the keyboard hook has answered: a display full of hints takes some 20 ms. */
#include "win.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "draw.h"

#define CHEAT_MARGIN 24      /* points between the cheat sheet and the display's edges */
#define CHEAT_AVOID  40      /* points: a pointer this close sends the sheet to the other corner */

typedef struct {
    HWND wnd;
    bool shown;
} layer;

static bool ready;
static overlay_t ov;                 /* what the engine last asked for */
static char ov_typed[8];
static bool ring_moved, ring_changed, screens_changed, sheet_changed;
static layer ring, sheet, screens[MAX_MONITORS];
static win_monitor on[MAX_MONITORS]; /* the display of each screens[] */
static int nscreens;
static bool sheet_on;

/* ------------------------------------------------------------------ layered windows */

static bool layer_make(layer *l)
{
    if (!l->wnd)
        l->wnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
                                 L"i3-mouse overlay", L"", WS_POPUP, 0, 0, 0, 0, NULL, NULL, win_instance, NULL);
    return l->wnd != NULL;
}

/* Puts the drawing on the screen at x,y. */
static void layer_show(layer *l, canvas *c, int x, int y)
{
    POINT at = {x, y}, from = {0, 0};
    SIZE size = {c->w, c->h};
    BLENDFUNCTION blend = {AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    GdipFlush(c->g, FlushIntentionSync);
    UpdateLayeredWindow(l->wnd, NULL, &at, &size, c->dc, &from, 0, &blend, ULW_ALPHA);
    /* to the top again each time: other topmost windows may have come since */
    SetWindowPos(l->wnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
    l->shown = true;
}

static void layer_hide(layer *l)
{
    if (l->shown) ShowWindow(l->wnd, SW_HIDE);
    l->shown = false;
}

static void layer_drop(layer *l)
{
    if (l->wnd) DestroyWindow(l->wnd);
    *l = (layer){NULL, false};
}

/* ------------------------------------------------------------------ ring */

static void ring_update(void)
{
    static double drawn_size, drawn_scale;
    static bool drawn_dragging;
    if (!ov.visible || !ov.indicator) {
        layer_hide(&ring);
        return;
    }
    const config *c = engine_config();
    double scale = plat_scale(ov.cx, ov.cy), points = c->indicator_size;
    int size = (int)ceil(points * scale) | 1;    /* odd: the pointer's pixel is in the middle */
    int x = (int)lround(ov.cx) - size / 2, y = (int)lround(ov.cy) - size / 2;
    if (ring.shown && !ring_changed && drawn_size == points && drawn_scale == scale && drawn_dragging == ov.dragging) {
        SetWindowPos(ring.wnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW);
        return;
    }
    canvas cv;
    if (!layer_make(&ring) || !canvas_open(&cv, size, size)) return;
    draw_ring(cv.g, size / 2.0, size / 2.0, points, ov.dragging ? c->color_indicator_drag : c->color_indicator,
              ov.dragging, scale);
    layer_show(&ring, &cv, x, y);
    canvas_close(&cv);
    drawn_size = points;
    drawn_scale = scale;
    drawn_dragging = ov.dragging;
}

/* ------------------------------------------------------------------ hints and grid */

static bool inside(const RECT *r, double x, double y)
{
    return x >= r->left && x < r->right && y >= r->top && y < r->bottom;
}

static void paint_screen(canvas *cv, const win_monitor *m)
{
    const config *c = engine_config();
    if (ov.grid) {
        prect a = {ov.grid_rect.x - m->r.left, ov.grid_rect.y - m->r.top, ov.grid_rect.w, ov.grid_rect.h};
        draw_grid(cv->g, cv->w, cv->h, a, c->color_grid, true, m->scale);
    }
    int typed = (int)strlen(ov_typed);
    for (int i = 0; i < ov.nhints; i++) {
        const hint_t *h = &ov.hints[i];
        if (strncmp(h->label, ov_typed, (size_t)typed) || !inside(&m->r, h->x, h->y)) continue;
        draw_hint(cv->g, h->x - m->r.left, h->y - m->r.top, h->label, typed, c, m->scale);
    }
}

static void drop_screens(void)
{
    for (int i = 0; i < nscreens; i++) layer_drop(&screens[i]);
    nscreens = 0;
}

static void screens_update(void)
{
    if (!ov.visible || !(ov.nhints || ov.grid)) {
        drop_screens();              /* Windows keeps their pixels: 15 MB for 2560 x 1440 */
        return;
    }
    if (!nscreens) nscreens = win_monitors(on, MAX_MONITORS);
    for (int i = 0; i < nscreens; i++) {
        canvas cv;
        if (!layer_make(&screens[i]) ||
            !canvas_open(&cv, on[i].r.right - on[i].r.left, on[i].r.bottom - on[i].r.top)) continue;
        paint_screen(&cv, &on[i]);
        layer_show(&screens[i], &cv, on[i].r.left, on[i].r.top);
        canvas_close(&cv);
    }
    ring_changed = true;             /* the ring goes above the hints */
}

/* ------------------------------------------------------------------ cheat sheet */

/* Bottom right of the display with the pointer, above the taskbar; bottom left
 * when the pointer is near that spot, as on macOS. */
static void sheet_update(void)
{
    if (!sheet_on) {
        layer_hide(&sheet);
        return;
    }
    const config *c = engine_config();
    double cx, cy;
    int w, h;
    plat_cursor(&cx, &cy);
    win_monitor m = win_monitor_at(cx, cy);
    draw_cheatsheet_size(c, engine_mode(), m.scale, &w, &h);
    canvas cv;
    if (!w || !layer_make(&sheet) || !canvas_open(&cv, w, h)) return;
    draw_cheatsheet(cv.g, c, engine_mode(), m.scale);
    double margin = CHEAT_MARGIN * m.scale, avoid = CHEAT_AVOID * m.scale;
    double x = m.work.right - margin - w, y = m.work.bottom - margin - h;
    if (cx >= x - avoid && cx < x + w + avoid && cy >= y - avoid && cy < y + h + avoid) x = m.work.left + margin;
    /* a sheet larger than its display keeps its title in view */
    layer_show(&sheet, &cv, (int)fmax(x, m.r.left), (int)fmax(y, m.r.top));
    canvas_close(&cv);
    ring_changed = true;
}

void ov_cheat_sheet(bool show)
{
    sheet_on = show && ready;
    sheet_changed = true;
}

bool ov_cheat_sheet_on(void) { return sheet_on; }

/* ------------------------------------------------------------------ what changed */

void plat_overlay(const overlay_t *o)
{
    const char *typed = o->typed ? o->typed : "";
    if (o->visible != ov.visible || o->nhints != ov.nhints || o->grid != ov.grid ||
        memcmp(&o->grid_rect, &ov.grid_rect, sizeof ov.grid_rect) || strcmp(typed, ov_typed))
        screens_changed = true;
    ov = *o;
    snprintf(ov_typed, sizeof ov_typed, "%s", typed);
    ring_moved = true;
}

void ov_flush(void)
{
    if (!ready) return;
    if (screens_changed) screens_update();
    if (sheet_changed) sheet_update();
    if (ring_moved || ring_changed) ring_update();
    ring_moved = ring_changed = screens_changed = sheet_changed = false;
}

void ov_refresh(void)
{
    ring_changed = screens_changed = true;
    if (sheet_on) sheet_changed = true;
}

void ov_screens_changed(void)
{
    drop_screens();
    ov_refresh();
}

bool ov_init(void)
{
    WNDCLASSW wc = {.lpfnWndProc = DefWindowProcW, .hInstance = win_instance, .lpszClassName = L"i3-mouse overlay"};
    canvas probe;
    if (!RegisterClassW(&wc) || !canvas_open(&probe, 1, 1)) return false;
    canvas_close(&probe);
    ready = true;
    return true;
}

void ov_shutdown(void)
{
    ready = false;
    layer_drop(&ring);
    layer_drop(&sheet);
    drop_screens();
}
