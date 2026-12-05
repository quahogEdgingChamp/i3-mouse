/* Renders every drawing of src/linux/draw.c into PNG files, for looking at.
 *   draw_shots DIR
 * Needs no display: it draws into cairo image surfaces. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/linux/describe.h"
#include "../src/linux/draw.h"

typedef struct {
    cairo_surface_t *surface;
    cairo_t         *cr;
    char             path[512];
} canvas;

static int problems;

static void fail(const char *what, const char *detail)
{
    fprintf(stderr, "draw_shots: %s: %s\n", what, detail);
    problems++;
}

/* A w x h canvas filled with 0xRRGGBBAA; written to dir/name when finished. */
static canvas canvas_open(const char *dir, const char *name, int w, int h, uint32_t background)
{
    canvas k;
    snprintf(k.path, sizeof k.path, "%s/%s", dir, name);
    k.surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    k.cr = cairo_create(k.surface);
    cairo_set_source_rgba(k.cr, ((background >> 24) & 0xff) / 255.0, ((background >> 16) & 0xff) / 255.0,
                          ((background >> 8) & 0xff) / 255.0, (background & 0xff) / 255.0);
    cairo_paint(k.cr);
    return k;
}

static void canvas_close(canvas *k)
{
    cairo_status_t st = cairo_status(k->cr);
    if (st != CAIRO_STATUS_SUCCESS) fail(k->path, cairo_status_to_string(st));
    st = cairo_surface_write_to_png(k->surface, k->path);
    if (st != CAIRO_STATUS_SUCCESS) fail(k->path, cairo_status_to_string(st));
    cairo_destroy(k->cr);
    cairo_surface_destroy(k->surface);
}

static void ring_shots(const char *dir, const config *c)
{
    for (int scale = 1; scale <= 2; scale++) {
        for (int dragging = 0; dragging <= 1; dragging++) {
            char name[64];
            snprintf(name, sizeof name, "ring-%s@%dx.png", dragging ? "dragging" : "idle", scale);
            int px = 48 * scale;
            canvas k = canvas_open(dir, name, px, px, 0x808080ff);
            uint32_t colour = dragging ? c->color_indicator_drag : c->color_indicator;
            draw_ring(k.cr, px / 2.0, px / 2.0, c->indicator_size, colour, dragging, scale);
            canvas_close(&k);
        }
    }
}

static void hint_shots(const char *dir, const config *c)
{
    static const char *const labels[] = {"as", "ad", "af", "sj"};
    for (int scale = 1; scale <= 2; scale++) {
        for (int typed = 0; typed <= 2; typed++) {
            char name[64];
            snprintf(name, sizeof name, "hints-typed%d@%dx.png", typed, scale);
            canvas k = canvas_open(dir, name, 220 * scale, 48 * scale, 0x808080ff);
            for (int i = 0; i < 4; i++) draw_hint(k.cr, (28 + 54 * i) * scale, 24 * scale, labels[i], typed, c, scale);
            canvas_close(&k);
        }
    }
}

static void grid_shots(const char *dir, const config *c)
{
    for (int scale = 1; scale <= 2; scale++) {
        for (int dim = 0; dim <= 1; dim++) {
            char name[64];
            snprintf(name, sizeof name, "grid-%s@%dx.png", dim ? "dimmed" : "plain", scale);
            canvas k = canvas_open(dir, name, 800 * scale, 500 * scale, 0x808080ff);
            prect area = {200 * scale, 90 * scale, 400 * scale, 300 * scale};
            draw_grid(k.cr, 800 * scale, 500 * scale, area, c->color_grid, dim, scale);
            canvas_close(&k);
        }
    }
    /* a small area gets no letters */
    canvas k = canvas_open(dir, "grid-small@1x.png", 300, 200, 0x808080ff);
    prect small = {40, 30, 100, 80};
    draw_grid(k.cr, 300, 200, small, c->color_grid, true, 1);
    canvas_close(&k);
}

static void sheet_shots(const char *dir, const config *c)
{
    for (int mode = 0; mode < c->nmodes; mode++) {
        for (int scale = 1; scale <= 2; scale++) {
            char name[96];
            snprintf(name, sizeof name, "cheatsheet-%s@%dx.png", describe_mode_name(c, mode), scale);
            int w, h;
            draw_cheatsheet_size(c, mode, scale, &w, &h);
            if (w <= 0 || h <= 0) fail(name, "size is empty");
            canvas k = canvas_open(dir, name, w, h, 0xffffffff);
            draw_cheatsheet(k.cr, c, mode, scale);
            /* the panel must reach the last pixel row and column it announced */
            cairo_surface_flush(k.surface);
            const unsigned char *px = cairo_image_surface_get_data(k.surface);
            int stride = cairo_image_surface_get_stride(k.surface);
            if (px[(h / 2) * stride + (w - 1) * 4 + 3] == 0 || px[(h - 1) * stride + (w / 2) * 4 + 3] == 0)
                fail(name, "panel does not reach its edge");
            canvas_close(&k);
        }
    }
}

static void icon_shots(const char *dir)
{
    static const int sizes[] = {64, 256, 1024};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        char name[64];
        snprintf(name, sizeof name, "icon-%d.png", sizes[i]);
        canvas k = canvas_open(dir, name, sizes[i], sizes[i], 0xffffffff);
        draw_app_icon(k.cr, sizes[i]);
        canvas_close(&k);
    }
}

static void glyph_shots(const char *dir)
{
    static const draw_glyph_kind kinds[] = {GLYPH_IDLE, GLYPH_ACTIVE, GLYPH_PAUSED, GLYPH_BUSY, GLYPH_PROBLEM};
    static const int sizes[] = {16, 22, 32};
    static const struct { const char *name; uint32_t colour, background; } looks[] = {
        {"white", 0xffffffff, 0x303030ff}, {"black", 0x000000ff, 0xe8e8e8ff},
    };
    for (int l = 0; l < 2; l++) {
        char name[64];
        snprintf(name, sizeof name, "glyphs-%s.png", looks[l].name);
        canvas k = canvas_open(dir, name, 5 * 44, 3 * 44, looks[l].background);
        for (int row = 0; row < 3; row++) {
            for (int col = 0; col < 5; col++) {
                int size = sizes[row];
                cairo_save(k.cr);
                cairo_translate(k.cr, col * 44 + (44 - size) / 2, row * 44 + (44 - size) / 2);
                draw_glyph(k.cr, size, kinds[col], looks[l].colour);
                cairo_restore(k.cr);
            }
        }
        canvas_close(&k);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: draw_shots DIR\n");
        return 2;
    }
    config *c = malloc(sizeof *c);
    char err[256];
    if (!c || !config_parse(config_default_text(), c, err, sizeof err)) {
        fprintf(stderr, "draw_shots: the built-in config does not parse: %s\n", err);
        return 2;
    }
    ring_shots(argv[1], c);
    hint_shots(argv[1], c);
    grid_shots(argv[1], c);
    sheet_shots(argv[1], c);
    icon_shots(argv[1]);
    glyph_shots(argv[1]);
    free(c);
    if (!problems) printf("wrote every image to %s\n", argv[1]);
    return problems ? 1 : 0;
}
