/* Renders the app icon into a freedesktop icon theme folder, from the same
 * drawing the app uses (draw_app_icon in src/linux/draw.c):
 *
 *   make-icons DIR   writes DIR/hicolor/<n>x<n>/apps/local.i3mouse.png for the
 *                    usual sizes, DIR/hicolor/scalable/apps/local.i3mouse.svg and
 *                    DIR/hicolor/symbolic/apps/local.i3mouse-symbolic.svg
 *
 * The Linux twin of packaging/macos/make-icon.swift. */
#include <cairo-svg.h>
#include <cairo.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#include "../../src/linux/app.h"
#include "../../src/linux/draw.h"

static const int SIZES[] = {16, 22, 24, 32, 48, 64, 128, 256, 512};

static int mkdirs(const char *path)
{
    char buf[1024];
    snprintf(buf, sizeof buf, "%s", path);
    for (char *p = buf + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(buf, 0755) && errno != EEXIST) return -1;
        *p = '/';
    }
    return mkdir(buf, 0755) && errno != EEXIST ? -1 : 0;
}

static int png(const char *dir, int size)
{
    char folder[1024], path[1100];
    snprintf(folder, sizeof folder, "%s/hicolor/%dx%d/apps", dir, size, size);
    snprintf(path, sizeof path, "%s/" APP_ID ".png", folder);
    if (mkdirs(folder)) return -1;
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create(s);
    draw_app_icon(cr, size);
    cairo_destroy(cr);
    cairo_status_t st = cairo_surface_write_to_png(s, path);
    cairo_surface_destroy(s);
    return st == CAIRO_STATUS_SUCCESS ? 0 : -1;
}

/* An SVG surface records the cairo drawing as vector paths. */
static int svg(const char *dir, const char *kind, const char *name, int size, void (*paint)(cairo_t *, double))
{
    char folder[1024], path[1100];
    snprintf(folder, sizeof folder, "%s/hicolor/%s/apps", dir, kind);
    snprintf(path, sizeof path, "%s/%s", folder, name);
    if (mkdirs(folder)) return -1;
    cairo_surface_t *s = cairo_svg_surface_create(path, size, size);
    cairo_t *cr = cairo_create(s);
    paint(cr, size);
    cairo_destroy(cr);
    cairo_surface_finish(s);
    cairo_status_t st = cairo_surface_status(s);
    cairo_surface_destroy(s);
    return st == CAIRO_STATUS_SUCCESS ? 0 : -1;
}

static void paint_icon(cairo_t *cr, double size) { draw_app_icon(cr, size); }

/* Symbolic icons are drawn in one dark colour; themes recolour them. */
static void paint_symbolic(cairo_t *cr, double size) { draw_glyph(cr, size, GLYPH_IDLE, 0x2e3436ff); }

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: make-icons DIR\n");
        return 2;
    }
    const char *dir = argv[1];
    for (size_t i = 0; i < sizeof SIZES / sizeof SIZES[0]; i++)
        if (png(dir, SIZES[i])) {
            fprintf(stderr, "make-icons: cannot write the %d px icon into %s\n", SIZES[i], dir);
            return 1;
        }
    if (svg(dir, "scalable", APP_ID ".svg", 128, paint_icon) ||
        svg(dir, "symbolic", APP_ID "-symbolic.svg", 16, paint_symbolic)) {
        fprintf(stderr, "make-icons: cannot write the SVG icons into %s\n", dir);
        return 1;
    }
    return 0;
}
