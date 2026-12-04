/* STUB, replaced by the describe/draw piece: just enough to link and show something. */
#include "draw.h"

#include <math.h>

static void rgba(cairo_t *cr, uint32_t c, double alpha)
{
    cairo_set_source_rgba(cr, ((c >> 24) & 0xff) / 255.0, ((c >> 16) & 0xff) / 255.0, ((c >> 8) & 0xff) / 255.0,
                          (c & 0xff) / 255.0 * alpha);
}

void draw_ring(cairo_t *cr, double cx, double cy, double diameter, uint32_t c, bool dragging, double scale)
{
    cairo_arc(cr, cx, cy, (diameter / 2 - 2) * scale, 0, 2 * M_PI);
    rgba(cr, c, dragging ? 0.35 : 0);
    cairo_fill_preserve(cr);
    rgba(cr, c, 1);
    cairo_set_line_width(cr, 2.5 * scale);
    cairo_stroke(cr);
}

void draw_hint(cairo_t *cr, double cx, double cy, const char *label, int typed, const config *c, double scale)
{
    (void)label; (void)typed;
    rgba(cr, c->color_hint_bg, 1);
    cairo_rectangle(cr, cx - 12 * scale, cy - 8 * scale, 24 * scale, 16 * scale);
    cairo_fill(cr);
}

void draw_grid(cairo_t *cr, double w, double h, prect a, uint32_t c, bool dim, double scale)
{
    (void)w; (void)h; (void)dim;
    rgba(cr, c, 1);
    cairo_set_line_width(cr, 2 * scale);
    cairo_rectangle(cr, a.x, a.y, a.w, a.h);
    cairo_stroke(cr);
}

void draw_cheatsheet_size(const config *c, int mode, double scale, int *w, int *h)
{
    (void)c; (void)mode;
    *w = (int)(300 * scale);
    *h = (int)(200 * scale);
}

void draw_cheatsheet(cairo_t *cr, const config *c, int mode, double scale)
{
    (void)c; (void)mode;
    cairo_set_source_rgba(cr, 0x15 / 255.0, 0x19 / 255.0, 0x1d / 255.0, 0.94);
    cairo_rectangle(cr, 0, 0, 300 * scale, 200 * scale);
    cairo_fill(cr);
}

void draw_app_icon(cairo_t *cr, double size)
{
    cairo_set_source_rgb(cr, 0x15 / 255.0, 0x19 / 255.0, 0x1d / 255.0);
    cairo_rectangle(cr, size * 0.1, size * 0.1, size * 0.8, size * 0.8);
    cairo_fill(cr);
    draw_ring(cr, size / 2, size / 2, size * 0.4, 0x4cc3bcff, false, size / 64);
}

void draw_glyph(cairo_t *cr, double size, draw_glyph_kind g, uint32_t c)
{
    draw_ring(cr, size / 2, size / 2, size * 0.7, c, g == GLYPH_ACTIVE, size / 18);
}
