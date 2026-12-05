/* Icons made at startup from the drawings in draw.c, so they always match the
 * overlay: symbolic tray glyphs (trays recolour named -symbolic icons to suit
 * the bar), light pixmaps for trays that only read pixels, and the app icon
 * for windows and the autostart entry. */
#include <glib/gstdio.h>
#include <stdio.h>
#include <string.h>

#include "shell.h"

#define GLYPH_COUNT (GLYPH_PROBLEM + 1)

static const char *const GLYPH_STATES[GLYPH_COUNT] = {"idle", "active", "paused", "busy", "problem"};

const char *icons_glyph_name(draw_glyph_kind g)
{
    static char names[GLYPH_COUNT][64];
    if (!names[g][0]) snprintf(names[g], sizeof names[g], APP_ID "-%s-symbolic", GLYPH_STATES[g]);
    return names[g];
}

/* Trays recolour a symbolic icon by setting the fill of every shape in it
 * (GTK 3 does it with a stylesheet), which would fill in a stroked ring. So the
 * glyph is traced into filled shapes only: drawn on a fine grid and written as
 * one path of pixel runs, which scales down smoothly to tray sizes. */
#define TRACE_GRID 96

static void write_glyph_svg(const char *dir, draw_glyph_kind g)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_A8, TRACE_GRID, TRACE_GRID);
    cairo_t *cr = cairo_create(s);
    draw_glyph(cr, TRACE_GRID, g, 0x000000ff);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    const unsigned char *data = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    GString *svg = g_string_new(NULL);
    g_string_append_printf(svg, "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"16\" height=\"16\" "
                                "viewBox=\"0 0 %d %d\">\n<path fill=\"#bebebe\" d=\"",
                           TRACE_GRID, TRACE_GRID);
    for (int y = 0; y < TRACE_GRID; y++) {
        const unsigned char *row = data + y * stride;
        for (int x = 0; x < TRACE_GRID;) {
            if (row[x] < 128) {
                x++;
                continue;
            }
            int from = x;
            while (x < TRACE_GRID && row[x] >= 128) x++;
            g_string_append_printf(svg, "M%d %dh%dv1h-%dz", from, y, x - from, x - from);
        }
    }
    g_string_append(svg, "\"/>\n</svg>\n");
    cairo_surface_destroy(s);

    g_autofree char *name = g_strconcat(icons_glyph_name(g), ".svg", NULL);
    g_autofree char *path = g_build_filename(dir, name, NULL);
    GError *err = NULL;
    if (!g_file_set_contents(path, svg->str, (gssize)svg->len, &err)) {   /* atomic: trays never see half an icon */
        g_warning("i3-mouse: can't write %s: %s", path, err->message);
        g_error_free(err);
    }
    g_string_free(svg, TRUE);
}

static const int APP_ICON_SIZES[] = {48, 256};
static char *icon_dir;   /* NULL until installed */

static void write_app_icon(const char *dir, int size)
{
    g_autofree char *sub = g_strdup_printf("%dx%d", size, size);
    g_autofree char *folder = g_build_filename(dir, "hicolor", sub, "apps", NULL);
    g_mkdir_with_parents(folder, 0700);
    g_autofree char *path = g_build_filename(folder, APP_ID ".png", NULL);
    g_autofree char *tmp = g_strconcat(path, ".tmp", NULL);
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create(s);
    draw_app_icon(cr, size);
    cairo_destroy(cr);
    if (cairo_surface_write_to_png(s, tmp) != CAIRO_STATUS_SUCCESS || g_rename(tmp, path) != 0)
        g_warning("i3-mouse: can't write %s", path);
    cairo_surface_destroy(s);
}

const char *icons_install(void)
{
    if (icon_dir) return icon_dir;
    char *dir = icon_dir = g_build_filename(g_get_user_runtime_dir(), "i3-mouse", "icons", NULL);
    g_autofree char *status = g_build_filename(dir, "hicolor", "scalable", "status", NULL);
    if (g_mkdir_with_parents(status, 0700) != 0) {
        g_warning("i3-mouse: can't create %s", status);
        return dir;
    }
    for (int g = 0; g < GLYPH_COUNT; g++) write_glyph_svg(status, (draw_glyph_kind)g);
    for (size_t i = 0; i < G_N_ELEMENTS(APP_ICON_SIZES); i++) write_app_icon(dir, APP_ICON_SIZES[i]);

    GdkDisplay *display = gdk_display_get_default();
    if (display) {
        gtk_icon_theme_add_search_path(gtk_icon_theme_get_for_display(display), dir);
        gtk_window_set_default_icon_name(APP_ID);
    }
    return dir;
}

/* Removes what icons_install wrote, file by file, and the folders once empty:
 * without $XDG_RUNTIME_DIR they are in ~/.cache, which nobody clears. */
void icons_remove(void)
{
    if (!icon_dir) return;
    g_autofree char *status = g_build_filename(icon_dir, "hicolor", "scalable", "status", NULL);
    for (int g = 0; g < GLYPH_COUNT; g++) {
        g_autofree char *name = g_strconcat(icons_glyph_name((draw_glyph_kind)g), ".svg", NULL);
        g_autofree char *path = g_build_filename(status, name, NULL);
        g_remove(path);
    }
    g_rmdir(status);
    for (size_t i = 0; i < G_N_ELEMENTS(APP_ICON_SIZES); i++) {
        g_autofree char *sub = g_strdup_printf("%dx%d", APP_ICON_SIZES[i], APP_ICON_SIZES[i]);
        g_autofree char *apps = g_build_filename(icon_dir, "hicolor", sub, "apps", NULL);
        g_autofree char *png = g_build_filename(apps, APP_ID ".png", NULL);
        g_remove(png);
        g_rmdir(apps);
        g_autofree char *size_dir = g_path_get_dirname(apps);
        g_rmdir(size_dir);
    }
    g_autofree char *hicolor = g_build_filename(icon_dir, "hicolor", NULL);
    g_autofree char *scalable = g_build_filename(hicolor, "scalable", NULL);
    g_autofree char *parent = g_path_get_dirname(icon_dir);
    g_rmdir(scalable);
    g_rmdir(hicolor);
    g_rmdir(icon_dir);
    g_rmdir(parent);
    g_clear_pointer(&icon_dir, g_free);
}

/* One size as the StatusNotifierItem spec wants it: ARGB32, not premultiplied,
 * in network byte order. */
static GVariant *pixmap(draw_glyph_kind g, int size)
{
    cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create(s);
    draw_glyph(cr, size, g, (BRAND_MIST << 8) | 0xff);
    cairo_destroy(cr);
    cairo_surface_flush(s);
    const unsigned char *data = cairo_image_surface_get_data(s);
    int stride = cairo_image_surface_get_stride(s);
    guint8 *out = g_malloc((gsize)size * size * 4);
    for (int y = 0; y < size; y++) {
        const uint32_t *row = (const uint32_t *)(data + y * stride);
        for (int x = 0; x < size; x++) {
            uint32_t p = row[x];
            unsigned a = p >> 24, r = (p >> 16) & 0xff, gr = (p >> 8) & 0xff, b = p & 0xff;
            if (a && a < 255) {
                r = r * 255 / a;
                gr = gr * 255 / a;
                b = b * 255 / a;
            }
            guint8 *o = out + ((gsize)y * size + x) * 4;
            o[0] = (guint8)a;
            o[1] = (guint8)r;
            o[2] = (guint8)gr;
            o[3] = (guint8)b;
        }
    }
    cairo_surface_destroy(s);
    GVariant *bytes = g_variant_new_from_data(G_VARIANT_TYPE("ay"), out, (gsize)size * size * 4, TRUE, g_free, out);
    return g_variant_new("(ii@ay)", size, size, bytes);
}

GVariant *icons_glyph_pixmaps(draw_glyph_kind g)
{
    static GVariant *cache[GLYPH_COUNT];
    if (!cache[g]) {
        static const int SIZES[] = {16, 22, 24, 32, 48};
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a(iiay)"));
        for (size_t i = 0; i < G_N_ELEMENTS(SIZES); i++) g_variant_builder_add_value(&b, pixmap(g, SIZES[i]));
        cache[g] = g_variant_ref_sink(g_variant_builder_end(&b));
    }
    return cache[g];
}
