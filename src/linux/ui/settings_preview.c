/* The previews of Hints and Appearance: hint labels, the pointer ring and the
 * grid drawn by draw.c, the same functions the overlay draws with, in the
 * colours and sizes being chosen. The C twin of the previews in
 * SettingsPanes.swift and DesktopBackdrop and HintLabel in
 * SettingsComponents.swift. */
#include <math.h>
#include <string.h>

#include "settings_panes.h"

#define HINT_PREVIEW_HEIGHT   74
#define LOOK_PREVIEW_HEIGHT  148

/* draw.c reads the look of a hint from a config: the values being chosen,
 * which may not have reached the engine yet. */
static const config *look(double font_size)
{
    static config c;   /* large: not on the stack */
    const settings_values *v = &model()->values;
    c.hint_font_size = font_size;
    c.color_hint_bg = v->color_hint_bg;
    c.color_hint_fg = v->color_hint_fg;
    c.color_hint_typed = v->color_hint_typed;
    return &c;
}

/* draw.c's points are GTK's logical pixels here: GTK already maps them to
 * device pixels by the window's scale factor. The backend's scale (Xft.dpi /
 * 96) is not applied on top: on X11 GTK keeps scale factor 1 at Xft.dpi 192
 * and only draws text larger, so the previews would double and overlap. They
 * show the look, not the size on screen. */
#define POINT 1.0

/* About as wide as draw_hint makes a label: monospace letters of 0.6 em and 5 pt padding a side. */
static double hint_width(const char *label, double font_size, double scale)
{
    return (g_utf8_strlen(label, -1) * 0.6 * font_size + 10) * scale;
}

/* Labels in a row, centred on cy, `gap` apart. */
static void draw_hints(cairo_t *cr, double cx, double cy, char labels[][16], int n, const config *c, double gap,
                       double scale)
{
    double total = (n - 1) * gap;
    for (int i = 0; i < n; i++) total += hint_width(labels[i], c->hint_font_size, scale);
    double x = cx - total / 2;
    for (int i = 0; i < n; i++) {
        double w = hint_width(labels[i], c->hint_font_size, scale);
        draw_hint(cr, x + w / 2, cy, labels[i], 1, c, scale);
        x += w + gap;
    }
}

static void rounded(cairo_t *cr, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, w - r, r, r, -M_PI / 2, 0);
    cairo_arc(cr, w - r, h - r, r, 0, M_PI / 2);
    cairo_arc(cr, r, h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, r, r, r, M_PI, 1.5 * M_PI);
    cairo_close_path(cr);
}

/* ---------------------------------------------------------------- hints */

/* The first hint character with each of the next three: AS AD AF. */
static int preview_labels(char labels[][16], int n)
{
    g_autofree char *chars = g_utf8_strup(model_text(SETTING_HINT_CHARS), -1);
    long count = g_utf8_strlen(chars, -1);
    char first[8] = "A";
    if (count > 0) g_utf8_strncpy(first, chars, 1);
    for (int i = 0; i < n; i++) {
        char other[8] = "S";
        if (i + 1 < count) g_utf8_strncpy(other, g_utf8_offset_to_pointer(chars, i + 1), 1);
        snprintf(labels[i], 16, "%s%s", first, other);
    }
    return n;
}

static void paint_hints(GtkDrawingArea *a, cairo_t *cr, int w, int h, gpointer data)
{
    (void)a; (void)data;
    double scale = POINT;
    /* a neutral grey, so no colour of the labels is favoured or lost */
    rounded(cr, w, h, 8);
    cairo_pattern_t *bg = cairo_pattern_create_linear(0, 0, 0, h);
    cairo_pattern_add_color_stop_rgb(bg, 0, 0.56, 0.58, 0.60);
    cairo_pattern_add_color_stop_rgb(bg, 1, 0.44, 0.46, 0.48);
    cairo_set_source(cr, bg);
    cairo_fill(cr);
    cairo_pattern_destroy(bg);

    const settings_values *v = &model()->values;
    char labels[3][16];
    int n = preview_labels(labels, 3);
    draw_hints(cr, w / 2.0, h / 2.0, labels, n, look(v->hint_font_size), fmax(10, v->hint_spacing * 0.5) * scale,
               scale);
}

static void redraw(gpointer data) { gtk_widget_queue_draw(data); }

static GtkWidget *preview_area_new(int height, GtkDrawingAreaDrawFunc paint, const char *label)
{
    GtkWidget *a = g_object_new(GTK_TYPE_DRAWING_AREA, "accessible-role", GTK_ACCESSIBLE_ROLE_IMG, NULL);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(a), height);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a), paint, NULL, NULL);
    gtk_widget_set_hexpand(a, TRUE);
    gtk_accessible_update_property(GTK_ACCESSIBLE(a), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    model_listen_widget(a, redraw, a);
    return a;
}

GtkWidget *settings_hint_preview_new(void)
{
    return preview_area_new(HINT_PREVIEW_HEIGHT, paint_hints, "Preview of hint labels");
}

/* ---------------------------------------------------------------- appearance */

/* Something like a desktop wallpaper, for the overlay to sit on. */
static void paint_backdrop(cairo_t *cr, double w, double h)
{
    cairo_pattern_t *p = cairo_pattern_create_linear(0, 0, w, h);
    cairo_pattern_add_color_stop_rgb(p, 0, 0.16, 0.24, 0.42);
    cairo_pattern_add_color_stop_rgb(p, 0.5, 0.42, 0.30, 0.54);
    cairo_pattern_add_color_stop_rgb(p, 1, 0.80, 0.50, 0.46);
    rounded(cr, w, h, 12);
    cairo_set_source(cr, p);
    cairo_fill(cr);
    cairo_pattern_destroy(p);
}

/* The arrow pointer, its tip at x,y, white with a dark edge. */
static void paint_pointer(cairo_t *cr, double x, double y, double scale)
{
    static const double ARROW[][2] = {{0, 0}, {0, 17}, {4.2, 13}, {7, 19.2}, {9.6, 18}, {6.9, 12}, {12, 12}};
    cairo_save(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, scale, scale);
    for (size_t i = 0; i < G_N_ELEMENTS(ARROW); i++) cairo_line_to(cr, ARROW[i][0], ARROW[i][1]);
    cairo_close_path(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_fill_preserve(cr);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.7);
    cairo_set_line_width(cr, 1);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_stroke(cr);
    cairo_restore(cr);
}

static void paint_caption(GtkWidget *w, cairo_t *cr, double cx, double y, const char *text)
{
    PangoLayout *layout = gtk_widget_create_pango_layout(w, text);
    PangoAttrList *attrs = pango_attr_list_new();
    pango_attr_list_insert(attrs, pango_attr_weight_new(PANGO_WEIGHT_SEMIBOLD));
    pango_attr_list_insert(attrs, pango_attr_scale_new(0.85));
    pango_layout_set_attributes(layout, attrs);
    pango_attr_list_unref(attrs);
    int tw, th;
    pango_layout_get_pixel_size(layout, &tw, &th);
    cairo_move_to(cr, cx - tw / 2.0, y);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.85);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
}

static void paint_look(GtkDrawingArea *a, cairo_t *cr, int w, int h, gpointer data)
{
    (void)data;
    double scale = POINT;
    const settings_values *v = &model()->values;
    paint_backdrop(cr, w, h);

    /* four stages side by side: the thing itself above, its name under it */
    double stage = (w - 12) / 4.0, cy = h / 2.0 - 12, caption_y = h / 2.0 + 32;
    double x[4];
    for (int i = 0; i < 4; i++) x[i] = 6 + stage * (i + 0.5);

    draw_ring(cr, x[0], cy, v->indicator_size, v->color_indicator, false, scale);
    paint_pointer(cr, x[0], cy, scale);
    draw_ring(cr, x[1], cy, v->indicator_size, v->color_indicator_drag, true, scale);
    paint_pointer(cr, x[1], cy, scale);

    char labels[3][16] = {"AS", "AD", "AF"};
    draw_hints(cr, x[2], cy, labels, 3, look(fmin(v->hint_font_size, 15)), 5 * scale, scale);

    double gw = 70 * scale, gh = 50 * scale;
    cairo_save(cr);
    cairo_translate(cr, round(x[3] - gw / 2), round(cy - gh / 2));
    draw_grid(cr, gw, gh, (prect){0, 0, gw, gh}, v->color_grid, false, scale);
    cairo_restore(cr);

    static const char *const NAMES[] = {"Pointer", "Dragging", "Hints", "Grid"};
    for (int i = 0; i < 4; i++) paint_caption(GTK_WIDGET(a), cr, x[i], caption_y, NAMES[i]);

    /* a hairline edge, as around a card */
    rounded(cr, w, h, 12);
    cairo_set_source_rgba(cr, 0, 0, 0, 0.12);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

GtkWidget *settings_appearance_preview_new(void)
{
    return preview_area_new(LOOK_PREVIEW_HEIGHT, paint_look,
                            "Preview of the pointer ring, the ring while dragging, hint labels and the grid");
}
