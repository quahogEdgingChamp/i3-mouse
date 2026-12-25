/* The drawn parts of i3-mouse on Windows, with GDI+: the pointer ring, hint
 * labels, the grid, the cheat sheet, the app icon and the tray glyphs. Ports of
 * src/linux/draw.c, same sizes and colours. The overlay draws with these, and
 * so do the Settings previews, so what a preview shows is what the overlay will.
 *
 * Coordinates are pixels of the target; `scale` is pixels per point, and every
 * size below is in points. Colours are 0xRRGGBBAA, as in the config. */
#ifndef I3M_WINDOWS_DRAW_H
#define I3M_WINDOWS_DRAW_H

#include "sdk.h"
#include <objbase.h>
#include <gdiplus.h>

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

/* A 32-bit premultiplied bitmap to draw on, top row first, with a memory DC. */
typedef struct {
    HDC         dc;
    HBITMAP     bitmap;
    HGDIOBJ     old;
    uint32_t   *bits;
    int         w, h;
    GpBitmap   *image;
    GpGraphics *g;
} canvas;

bool canvas_open(canvas *c, int w, int h);      /* transparent; false when out of memory */
void canvas_close(canvas *c);
bool canvas_save_png(canvas *c, const wchar_t *path);
HICON canvas_icon(canvas *c);                   /* DestroyIcon it */

/* Shapes for the windows, too: a rounded rectangle filled and/or outlined
 * inside its edge (0 alpha: not at all). */
void draw_round_rect(GpGraphics *g, double x, double y, double w, double h, double r, uint32_t fill, uint32_t line,
                     double width);
void draw_disc(GpGraphics *g, double cx, double cy, double r, uint32_t fill);
void draw_line(GpGraphics *g, double x1, double y1, double x2, double y2, uint32_t rgba, double width);

/* The ring around the cursor, centred on cx,cy, `diameter` points across:
 * a 2.5 pt stroke inset 2 pt; while dragging also filled at 35 % of the colour. */
void draw_ring(GpGraphics *g, double cx, double cy, double diameter, uint32_t rgba, bool dragging, double scale);

/* One hint label centred on cx,cy: a rounded pill in color_hint_bg, the label
 * upper-cased in a bold monospace face, its first `typed` letters in
 * color_hint_typed and the rest in color_hint_fg. */
void draw_hint(GpGraphics *g, double cx, double cy, const char *label, int typed, const config *c, double scale);
double draw_hint_width(GpGraphics *g, const char *label, const config *c, double scale);

/* The grid over w x h pixels: everything outside `area` dimmed when `dim`, the
 * area tinted with a frame, a cross through its middle, and H J K L labels when
 * there is room. */
void draw_grid(GpGraphics *g, double w, double h, prect area, uint32_t rgba, bool dim, double scale);

/* The cheat sheet of mode `mode`; draw_cheatsheet_size gives the size in pixels
 * of what draw_cheatsheet paints at 0,0. */
void draw_cheatsheet_size(const config *c, int mode, double scale, int *w, int *h);
void draw_cheatsheet(GpGraphics *g, const config *c, int mode, double scale);

/* The app icon in a size x size square at x,y. margin 100 is the Mac's drawing
 * (824/1024 of the canvas); Windows icons fill theirs, so 24 there. */
void draw_app_icon(GpGraphics *g, double x, double y, double size, double margin);

/* Tray icon glyphs, one colour on a transparent size x size square at x,y. */
typedef enum {
    GLYPH_IDLE,      /* ring with a dot and four ticks */
    GLYPH_ACTIVE,    /* filled ring, a mode is on */
    GLYPH_PAUSED,    /* dashed ring */
    GLYPH_BUSY,      /* padlock: a program that runs as administrator is in front */
    GLYPH_PROBLEM,   /* ring with "!": something needs attention */
} draw_glyph_kind;
void draw_glyph(GpGraphics *g, double x, double y, double size, draw_glyph_kind k, uint32_t rgba);

#endif
