/* The drawn parts of i3-mouse on Linux, with cairo and pango: the pointer
 * ring, hint labels, the grid, the cheat sheet, the app icon and the tray
 * glyphs. The X11 overlay draws with these, and so do the Settings previews,
 * so what a preview shows is exactly what the overlay will.
 *
 * Coordinates are device pixels of the target surface; `scale` is device
 * pixels per point (app_scale()), and every size below is in points. Colours
 * are 0xRRGGBBAA, as in the config. No function here talks to X or GTK. */
#ifndef I3M_DRAW_H
#define I3M_DRAW_H

#include <cairo.h>
#include <stdbool.h>
#include <stdint.h>

#include "../config.h"
#include "../platform.h"

/* Brand colours (sRGB, 0xRRGGBB), the same as src/macos/ui/Brand.swift. */
#define BRAND_SLATE      0x15191du
#define BRAND_SLATE_TOP  0x262e37u
#define BRAND_TEAL       0x4cc3bcu
#define BRAND_TEAL_LIGHT 0x74dad2u
#define BRAND_AMBER      0xe3a84au
#define BRAND_MIST       0xe6eaeeu

/* The ring around the cursor, centred on cx,cy, `diameter` points across:
 * a 2.5 pt stroke inset 2 pt; while dragging also filled at 35 % of the colour. */
void draw_ring(cairo_t *cr, double cx, double cy, double diameter, uint32_t rgba, bool dragging, double scale);

/* One hint label centred on cx,cy: a rounded pill (radius 4 pt, padding 5x2 pt)
 * in color_hint_bg, the label upper-cased in a bold monospace face of
 * hint_font_size points, its first `typed` letters in color_hint_typed and
 * the rest in color_hint_fg. */
void draw_hint(cairo_t *cr, double cx, double cy, const char *label, int typed, const config *c, double scale);

/* The grid over a surface of w x h pixels: everything outside `area` (in this
 * surface's pixels) dimmed to 25 % black when `dim`, the area tinted 8 % with
 * a 2 pt frame, a 1 pt cross through its middle at 70 %, and H J K L labels
 * at 90 % when the area is larger than 120 points both ways. */
void draw_grid(cairo_t *cr, double w, double h, prect area, uint32_t rgba, bool dim, double scale);

/* The cheat sheet of mode `mode`: a dark slate panel (94 % opaque, radius
 * 14 pt, 1 pt white 10 % border) with the mode's title next to a small teal
 * ring, "? hides this" on the right, and the rows of describe_rows() grouped
 * under teal capitals, in two columns when there are more than 9 rows. For
 * the hint mode the first row is the first three hint characters and "…",
 * "Type a label to jump there". draw_cheatsheet_size gives the size in pixels
 * of what draw_cheatsheet paints at 0,0. */
void draw_cheatsheet_size(const config *c, int mode, double scale, int *w, int *h);
void draw_cheatsheet(cairo_t *cr, const config *c, int mode, double scale);

/* The app icon in a size x size square at 0,0: the slate rounded square
 * (824/1024 of the canvas), the teal ring, the amber centre and four chevrons;
 * the same drawing as drawAppIcon in Brand.swift (whose y axis points up). */
void draw_app_icon(cairo_t *cr, double size);

/* Tray icon glyphs, one colour on a transparent size x size square. */
typedef enum {
    GLYPH_IDLE,      /* ring with a dot and four ticks */
    GLYPH_ACTIVE,    /* filled ring, a mode is on */
    GLYPH_PAUSED,    /* dashed ring */
    GLYPH_BUSY,      /* padlock: another program holds the keyboard */
    GLYPH_PROBLEM,   /* ring with "!": something needs attention */
} draw_glyph_kind;
void draw_glyph(cairo_t *cr, double size, draw_glyph_kind g, uint32_t rgba);

#endif
