/* The drawn parts of i3-mouse with cairo and pango. Ports of RingView and
 * ScreenView (src/macos/macos.m), CheatSheetView and KeyCap (src/macos/ui),
 * and drawAppIcon and statusImage (src/macos/ui/Brand.swift). Every public
 * function works in points: it scales the cairo matrix by `scale` once, so
 * the numbers below are the ones in the Swift and Objective-C originals. */
#include "draw.h"

#include <glib.h>
#include <math.h>
#include <pango/pangocairo.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "describe.h"

#define UI_FONT   "Inter, Cantarell, Noto Sans, Sans"
#define MONO_FONT "JetBrains Mono, DejaVu Sans Mono, Noto Sans Mono, Monospace"

/* ---- cairo helpers ---- */

/* Every public function starts and ends here, so the caller's state, path
 * and transformation are as they were, and nothing leaks in from them. */
static void enter(cairo_t *cr, double scale)
{
    cairo_save(cr);
    cairo_new_path(cr);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_DEFAULT);
    cairo_set_fill_rule(cr, CAIRO_FILL_RULE_WINDING);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_BUTT);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_MITER);
    cairo_set_miter_limit(cr, 10);
    cairo_set_dash(cr, NULL, 0, 0);
    cairo_scale(cr, scale, scale);
}

static void leave(cairo_t *cr)
{
    cairo_new_path(cr);
    cairo_restore(cr);
}

/* A colour as 0xRRGGBBAA, with its alpha scaled by `alpha`. */
static void source_rgba(cairo_t *cr, uint32_t c, double alpha)
{
    cairo_set_source_rgba(cr, ((c >> 24) & 0xff) / 255.0, ((c >> 16) & 0xff) / 255.0, ((c >> 8) & 0xff) / 255.0,
                          (c & 0xff) / 255.0 * alpha);
}

/* A brand colour (0xRRGGBB) at the given alpha. */
static void source_brand(cairo_t *cr, uint32_t rgb, double alpha)
{
    source_rgba(cr, rgb << 8 | 0xff, alpha);
}

static void add_stop(cairo_pattern_t *p, double at, uint32_t rgb, double alpha)
{
    cairo_pattern_add_color_stop_rgba(p, at, ((rgb >> 16) & 0xff) / 255.0, ((rgb >> 8) & 0xff) / 255.0,
                                      (rgb & 0xff) / 255.0, alpha);
}

/* Rounded rectangle path with circular corners. */
static void round_rect(cairo_t *cr, double x, double y, double w, double h, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
    cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
    cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
    cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
    cairo_close_path(cr);
}

/* A 1 pt-style border that lies inside the rectangle, like SwiftUI's strokeBorder. */
static void border_inside(cairo_t *cr, double x, double y, double w, double h, double r, double width)
{
    round_rect(cr, x + width / 2, y + width / 2, w - width, h - width, r - width / 2);
    cairo_set_line_width(cr, width);
    cairo_stroke(cr);
}

/* ---- text ---- */

typedef struct { const char *family; double size; PangoWeight weight; } face;

/* One layout per call. Hinting is fixed here rather than taken from the target
 * surface, so draw_cheatsheet_size measures exactly what draw_cheatsheet paints. */
static PangoLayout *make_layout(cairo_t *cr, face f, const char *text)
{
    PangoLayout *layout = pango_cairo_create_layout(cr);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_SLIGHT);
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    pango_cairo_context_set_font_options(pango_layout_get_context(layout), options);
    cairo_font_options_destroy(options);

    PangoFontDescription *desc = pango_font_description_new();
    pango_font_description_set_family(desc, f.family);
    pango_font_description_set_weight(desc, f.weight);
    pango_font_description_set_absolute_size(desc, f.size * PANGO_SCALE);
    pango_layout_set_font_description(layout, desc);
    pango_font_description_free(desc);
    pango_layout_context_changed(layout);
    pango_layout_set_text(layout, text, -1);
    return layout;
}

static void layout_size(PangoLayout *layout, double *w, double *h)
{
    PangoRectangle logical;
    pango_layout_get_extents(layout, NULL, &logical);
    *w = (double)logical.width / PANGO_SCALE;
    *h = (double)logical.height / PANGO_SCALE;
}

/* Rounds up to a whole device pixel, so layouts built from rounded sizes keep
 * their borders on the pixel grid and stay sharp at any scale. */
static double snap_up(double v, double scale)
{
    return ceil(v * scale - 1e-6) / scale;
}

static void text_size(cairo_t *cr, face f, const char *text, double scale, double *w, double *h)
{
    PangoLayout *layout = make_layout(cr, f, text);
    layout_size(layout, w, h);
    g_object_unref(layout);
    *w = snap_up(*w, scale);
    *h = snap_up(*h, scale);
}

/* Draws `text` in the current source with its left edge at x, vertically
 * centred in a box of height box_h starting at y. Returns the text width. */
static double text_draw(cairo_t *cr, face f, const char *text, double x, double y, double box_h, double scale)
{
    PangoLayout *layout = make_layout(cr, f, text);
    double w, h;
    layout_size(layout, &w, &h);
    cairo_move_to(cr, x, round((y + (box_h - h) / 2) * scale) / scale);
    pango_cairo_show_layout(cr, layout);
    g_object_unref(layout);
    return w;
}

static void text_draw_centered(cairo_t *cr, face f, const char *text, double cx, double cy, double scale)
{
    PangoLayout *layout = make_layout(cr, f, text);
    double w, h;
    layout_size(layout, &w, &h);
    g_object_unref(layout);
    text_draw(cr, f, text, cx - w / 2, cy - h / 2, h, scale);
}

/* ---- pointer ring ---- */

void draw_ring(cairo_t *cr, double cx, double cy, double diameter, uint32_t rgba, bool dragging, double scale)
{
    enter(cr, scale);
    cairo_arc(cr, cx / scale, cy / scale, diameter / 2 - 2, 0, 2 * M_PI);
    if (dragging) {
        source_rgba(cr, rgba, 0.35);
        cairo_fill_preserve(cr);
    }
    source_rgba(cr, rgba, 1);
    cairo_set_line_width(cr, 2.5);
    cairo_stroke(cr);
    leave(cr);
}

/* ---- hint labels ---- */

/* Byte offset of the first `letters` characters of a UTF-8 string. */
static int prefix_bytes(const char *s, int letters)
{
    const char *p = s;
    for (int i = 0; i < letters && *p; i++) p = g_utf8_next_char(p);
    return (int)(p - s);
}

static PangoAttribute *colour_attr(uint32_t c, guint start, guint end)
{
    PangoAttribute *a = pango_attr_foreground_new((guint16)(((c >> 24) & 0xff) * 257),
                                                  (guint16)(((c >> 16) & 0xff) * 257),
                                                  (guint16)(((c >> 8) & 0xff) * 257));
    a->start_index = start;
    a->end_index = end;
    return a;
}

static PangoAttribute *alpha_attr(uint32_t c, guint start, guint end)
{
    PangoAttribute *a = pango_attr_foreground_alpha_new((guint16)((c & 0xff) * 257));
    a->start_index = start;
    a->end_index = end;
    return a;
}

void draw_hint(cairo_t *cr, double cx, double cy, const char *label, int typed, const config *c, double scale)
{
    enter(cr, scale);
    face f = {MONO_FONT, c->hint_font_size, PANGO_WEIGHT_BOLD};
    char *upper = g_utf8_strup(label, -1);
    PangoLayout *layout = make_layout(cr, f, upper);

    /* typed letters in one colour, the rest in another */
    guint split = (guint)prefix_bytes(upper, typed < 0 ? 0 : typed), end_of_text = (guint)strlen(upper);
    PangoAttrList *attrs = pango_attr_list_new();
    pango_attr_list_insert(attrs, colour_attr(c->color_hint_typed, 0, split));
    pango_attr_list_insert(attrs, alpha_attr(c->color_hint_typed, 0, split));
    pango_attr_list_insert(attrs, colour_attr(c->color_hint_fg, split, end_of_text));
    pango_attr_list_insert(attrs, alpha_attr(c->color_hint_fg, split, end_of_text));
    pango_layout_set_attributes(layout, attrs);
    pango_attr_list_unref(attrs);

    double w, h;
    layout_size(layout, &w, &h);
    double x = cx / scale - w / 2 - 5, y = cy / scale - h / 2 - 2;
    source_rgba(cr, c->color_hint_bg, 1);
    round_rect(cr, x, y, w + 10, h + 4, 4);
    cairo_fill(cr);
    cairo_move_to(cr, x + 5, y + 2);
    pango_cairo_show_layout(cr, layout);

    g_object_unref(layout);
    g_free(upper);
    leave(cr);
}

/* ---- grid ---- */

/* The centre of a line `width` device pixels wide that falls on whole pixels. */
static double crisp(double v, double width)
{
    return ((long)lround(width) % 2) ? floor(v) + 0.5 : round(v);
}

static void grid_label(cairo_t *cr, const char *text, double cx, double cy, double size, double scale)
{
    face f = {MONO_FONT, size, PANGO_WEIGHT_BOLD};
    text_draw_centered(cr, f, text, cx, cy, scale);
}

static void grid_labels(cairo_t *cr, prect g, uint32_t rgba, double scale)
{
    double size = fmin(28, fmax(12, fmin(g.w, g.h) / 12)), midx = g.x + g.w / 2, midy = g.y + g.h / 2;
    source_rgba(cr, rgba, 0.9);
    grid_label(cr, "H", g.x + g.w * 0.25, midy - size, size, scale);
    grid_label(cr, "L", g.x + g.w * 0.75, midy - size, size, scale);
    grid_label(cr, "K", midx + size, g.y + g.h * 0.25, size, scale);
    grid_label(cr, "J", midx + size, g.y + g.h * 0.75, size, scale);
}

void draw_grid(cairo_t *cr, double w, double h, prect area, uint32_t rgba, bool dim, double scale)
{
    enter(cr, 1);
    if (dim) {
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        cairo_rectangle(cr, 0, 0, w, h);
        cairo_rectangle(cr, area.x, area.y, area.w, area.h);
        cairo_set_source_rgba(cr, 0, 0, 0, 0.25);
        cairo_fill(cr);
    }
    bool visible = area.x < w && area.y < h && area.x + area.w > 0 && area.y + area.h > 0;
    if (visible) {
        source_rgba(cr, rgba, 0.08);
        cairo_rectangle(cr, area.x, area.y, area.w, area.h);
        cairo_fill(cr);

        double frame = 2 * scale, hair = scale;
        source_rgba(cr, rgba, 1);
        cairo_set_line_width(cr, frame);
        cairo_rectangle(cr, area.x + scale, area.y + scale, area.w - frame, area.h - frame);
        cairo_stroke(cr);

        source_rgba(cr, rgba, 0.7);
        cairo_set_line_width(cr, hair);
        double mx = crisp(area.x + area.w / 2, hair), my = crisp(area.y + area.h / 2, hair);
        cairo_move_to(cr, mx, area.y);
        cairo_line_to(cr, mx, area.y + area.h);
        cairo_move_to(cr, area.x, my);
        cairo_line_to(cr, area.x + area.w, my);
        cairo_stroke(cr);

        if (area.w > 120 * scale && area.h > 120 * scale) {
            /* the labels are laid out in points, like everything else */
            cairo_scale(cr, scale, scale);
            prect pt = {area.x / scale, area.y / scale, area.w / scale, area.h / scale};
            grid_labels(cr, pt, rgba, scale);
        }
    }
    leave(cr);
}

/* ---- cheat sheet ---- */

static const face TITLE = {UI_FONT, 15, PANGO_WEIGHT_SEMIBOLD};
static const face CAPTION = {UI_FONT, 10, PANGO_WEIGHT_NORMAL};
static const face GROUP_NAME = {UI_FONT, 10, PANGO_WEIGHT_BOLD};
static const face KEYCAP = {UI_FONT, 12, PANGO_WEIGHT_MEDIUM};
static const face ACTION = {UI_FONT, 12.5, PANGO_WEIGHT_NORMAL};

enum {
    PAD = 16, RING_SIZE = 14, HEADER_GAP = 8, COLUMN_GAP = 26, GROUP_GAP = 12, ROW_GAP = 5, KEY_GAP = 4,
    KEY_ACTION_GAP = 10, KEY_COLUMN_MIN = 84, SHEET_MIN_WIDTH = 300, CAP_MIN_W = 22, CAP_MIN_H = 20,
    CAP_PAD = 6, MAX_CHORDS_SHOWN = 3, SPLIT_ROWS = 9, MAX_GROUPS = 8,
};

typedef struct {
    describe_row *rows;
    int           nrows;
    char          title[64];
    int           ngroups, first[MAX_GROUPS], count[MAX_GROUPS];   /* rows of group g: first[g] .. +count[g] */
    int           ncolumns, column_first[2], column_groups[2];     /* groups of column k */
} sheet;

/* The hint mode starts with a made-up row: the first hint letters, then "…". */
static void hint_sample_row(const config *c, describe_row *row)
{
    memset(row, 0, sizeof *row);
    const char *p = c->hint_chars;
    for (int i = 0; i < 3 && *p; i++) {
        char utf8[8];
        int n = g_unichar_to_utf8(g_unichar_toupper(g_utf8_get_char(p)), utf8);
        utf8[n] = '\0';
        snprintf(row->keys[row->nkeys++], sizeof row->keys[0], "%s", utf8);
        p = g_utf8_next_char(p);
    }
    snprintf(row->keys[row->nkeys++], sizeof row->keys[0], "…");
    snprintf(row->action, sizeof row->action, "Type a label to jump there");
    row->group = "Hints";
}

static void sheet_split(sheet *s)
{
    s->ngroups = 0;
    for (int i = 0; i < s->nrows; i++) {
        if (i == 0 || strcmp(s->rows[i].group, s->rows[i - 1].group)) {
            if (s->ngroups == MAX_GROUPS) break;
            s->first[s->ngroups] = i;
            s->count[s->ngroups++] = 0;
        }
        s->count[s->ngroups - 1]++;
    }
    int half = (s->ngroups + 1) / 2;
    bool two = s->nrows > SPLIT_ROWS && s->ngroups > 1;
    s->ncolumns = two ? 2 : 1;
    s->column_first[0] = 0;
    s->column_groups[0] = two ? half : s->ngroups;
    s->column_first[1] = half;
    s->column_groups[1] = s->ngroups - half;
}

static bool sheet_load(sheet *s, const config *c, int mode)
{
    memset(s, 0, sizeof *s);
    /* one spare slot in front for the hint mode's sample row */
    s->rows = calloc(MAX_BINDS + 1, sizeof *s->rows);
    if (!s->rows) return false;
    const char *name = describe_mode_name(c, mode);
    describe_mode_title(name, s->title, sizeof s->title);

    describe_row *rows = s->rows + 1;
    int n = describe_rows(c, mode, rows, MAX_BINDS);
    for (int i = 0; i < n; i++)
        if (rows[i].nkeys > MAX_CHORDS_SHOWN) rows[i].nkeys = MAX_CHORDS_SHOWN;   /* long lists keep their first keys */
    if (!strcmp(name, "hint")) {
        hint_sample_row(c, s->rows);
        s->nrows = n + 1;
    } else {
        memmove(s->rows, rows, (size_t)n * sizeof *rows);
        s->nrows = n;
    }
    sheet_split(s);
    return true;
}

static void sheet_free(sheet *s)
{
    free(s->rows);
}

typedef struct {
    double cap_w[DESCRIBE_MAX_KEYS], cap_h;
    double key_w;           /* width of the key column of this row: its caps, at least KEY_COLUMN_MIN */
    double w, h;
} row_metrics;

static void row_measure(cairo_t *cr, const describe_row *row, double scale, row_metrics *m)
{
    double caps = 0, th;
    m->cap_h = CAP_MIN_H;
    for (int i = 0; i < row->nkeys; i++) {
        double tw;
        text_size(cr, KEYCAP, row->keys[i], scale, &tw, &th);
        m->cap_w[i] = snap_up(fmax(CAP_MIN_W, tw + 2 * CAP_PAD), scale);
        m->cap_h = fmax(m->cap_h, snap_up(th, scale));
        caps += m->cap_w[i] + (i ? KEY_GAP : 0);
    }
    m->key_w = fmax(KEY_COLUMN_MIN, caps);
    double aw;
    text_size(cr, ACTION, row->action, scale, &aw, &th);
    m->w = m->key_w + KEY_ACTION_GAP + aw;
    m->h = fmax(m->cap_h, th);
}

/* The group's name in capitals, as the cheat sheet prints it. */
static void group_title(const sheet *s, int g, char out[32])
{
    snprintf(out, 32, "%s", s->rows[s->first[g]].group);
    for (char *p = out; *p; p++) *p = (char)g_ascii_toupper(*p);
}

static void group_measure(cairo_t *cr, const sheet *s, int g, double scale, double *w, double *h)
{
    char name[32];
    group_title(s, g, name);
    text_size(cr, GROUP_NAME, name, scale, w, h);
    for (int i = 0; i < s->count[g]; i++) {
        row_metrics m;
        row_measure(cr, &s->rows[s->first[g] + i], scale, &m);
        *w = fmax(*w, m.w);
        *h += ROW_GAP + m.h;
    }
}

static void column_measure(cairo_t *cr, const sheet *s, int k, double scale, double *w, double *h)
{
    *w = *h = 0;
    for (int i = 0; i < s->column_groups[k]; i++) {
        double gw, gh;
        group_measure(cr, s, s->column_first[k] + i, scale, &gw, &gh);
        *w = fmax(*w, gw);
        *h += gh + (i ? GROUP_GAP : 0);
    }
}

typedef struct {
    double w, h;                 /* the panel, whole device pixels */
    double header_h;
    double col_w[2];
    double title_w, caption_w;
} sheet_geometry;

static void sheet_measure(cairo_t *cr, const sheet *s, double scale, sheet_geometry *g)
{
    double th, cols_w = 0, cols_h = 0;
    text_size(cr, TITLE, s->title, scale, &g->title_w, &th);
    g->header_h = fmax(RING_SIZE, th);
    double ch;
    text_size(cr, CAPTION, "? hides this", scale, &g->caption_w, &ch);
    g->header_h = fmax(g->header_h, ch);
    double header_w = RING_SIZE + HEADER_GAP + g->title_w + 2 * HEADER_GAP + g->caption_w;

    for (int k = 0; k < s->ncolumns; k++) {
        double h;
        column_measure(cr, s, k, scale, &g->col_w[k], &h);
        cols_w += g->col_w[k] + (k ? COLUMN_GAP : 0);
        cols_h = fmax(cols_h, h);
    }
    g->w = snap_up(fmax(SHEET_MIN_WIDTH, fmax(header_w, cols_w) + 2 * PAD), scale);
    g->h = snap_up(PAD + g->header_h + GROUP_GAP + cols_h + PAD, scale);
}

static void paint_cap(cairo_t *cr, const char *text, double x, double y, double w, double h, double scale)
{
    cairo_set_source_rgba(cr, 1, 1, 1, 0.07);
    round_rect(cr, x, y, w, h, 5);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.16);
    border_inside(cr, x, y, w, h, 5, 1);

    double tw, th;
    text_size(cr, KEYCAP, text, scale, &tw, &th);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.88);
    text_draw(cr, KEYCAP, text, x + (w - tw) / 2, y, h, scale);
}

static void paint_row(cairo_t *cr, const describe_row *row, double x, double y, double scale)
{
    row_metrics m;
    row_measure(cr, row, scale, &m);
    double cx = x;
    for (int i = 0; i < row->nkeys; i++) {
        paint_cap(cr, row->keys[i], cx, y + (m.h - m.cap_h) / 2, m.cap_w[i], m.cap_h, scale);
        cx += m.cap_w[i] + KEY_GAP;
    }
    cairo_set_source_rgba(cr, 1, 1, 1, 0.8);
    text_draw(cr, ACTION, row->action, x + m.key_w + KEY_ACTION_GAP, y, m.h, scale);
}

static void paint_group(cairo_t *cr, const sheet *s, int g, double x, double y, double scale)
{
    char name[32];
    group_title(s, g, name);
    double tw, th;
    text_size(cr, GROUP_NAME, name, scale, &tw, &th);
    source_brand(cr, BRAND_TEAL, 1);
    text_draw(cr, GROUP_NAME, name, x, y, th, scale);
    y += th;
    for (int i = 0; i < s->count[g]; i++) {
        const describe_row *row = &s->rows[s->first[g] + i];
        row_metrics m;
        row_measure(cr, row, scale, &m);
        y += ROW_GAP;
        paint_row(cr, row, x, y, scale);
        y += m.h;
    }
}

static void paint_header(cairo_t *cr, const sheet *s, const sheet_geometry *g, double scale)
{
    double cy = PAD + g->header_h / 2;
    source_brand(cr, BRAND_TEAL, 1);
    cairo_set_line_width(cr, 2.5);
    cairo_arc(cr, PAD + RING_SIZE / 2.0, cy, RING_SIZE / 2.0 - 1.25, 0, 2 * M_PI);
    cairo_stroke(cr);

    cairo_set_source_rgba(cr, 1, 1, 1, 0.88);
    text_draw(cr, TITLE, s->title, PAD + RING_SIZE + HEADER_GAP, PAD, g->header_h, scale);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.6);
    text_draw(cr, CAPTION, "? hides this", g->w - PAD - g->caption_w, PAD, g->header_h, scale);
}

void draw_cheatsheet_size(const config *c, int mode, double scale, int *w, int *h)
{
    *w = *h = 0;
    sheet s;
    if (!sheet_load(&s, c, mode)) return;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1);
    cairo_t *cr = cairo_create(surface);
    enter(cr, scale);
    sheet_geometry g;
    sheet_measure(cr, &s, scale, &g);
    *w = (int)lround(g.w * scale);
    *h = (int)lround(g.h * scale);
    leave(cr);
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
    sheet_free(&s);
}

void draw_cheatsheet(cairo_t *cr, const config *c, int mode, double scale)
{
    sheet s;
    if (!sheet_load(&s, c, mode)) return;
    enter(cr, scale);
    sheet_geometry g;
    sheet_measure(cr, &s, scale, &g);

    source_brand(cr, BRAND_SLATE, 0.94);
    round_rect(cr, 0, 0, g.w, g.h, 14);
    cairo_fill(cr);
    cairo_set_source_rgba(cr, 1, 1, 1, 0.1);
    border_inside(cr, 0, 0, g.w, g.h, 14, 1);

    paint_header(cr, &s, &g, scale);
    double x = PAD, top = PAD + g.header_h + GROUP_GAP;
    for (int k = 0; k < s.ncolumns; k++) {
        double y = top;
        for (int i = 0; i < s.column_groups[k]; i++) {
            int group = s.column_first[k] + i;
            double gw, gh;
            group_measure(cr, &s, group, scale, &gw, &gh);
            paint_group(cr, &s, group, x, y, scale);
            y += gh + GROUP_GAP;
        }
        x += g.col_w[k] + COLUMN_GAP;
    }
    leave(cr);
    sheet_free(&s);
}

/* ---- app icon ---- */

/* The four directions of h j k l in the icon's y-up space: up, right, down, left. */
static const double ARROWS[4][2] = {{0, 1}, {1, 0}, {0, -1}, {-1, 0}};

static void icon_body(cairo_t *cr)
{
    cairo_save(cr);
    round_rect(cr, 100, 100, 824, 824, 185);
    cairo_clip(cr);

    cairo_pattern_t *bg = cairo_pattern_create_linear(512, 924, 512, 100);
    add_stop(bg, 0, BRAND_SLATE_TOP, 1);
    add_stop(bg, 1, BRAND_SLATE, 1);
    cairo_set_source(cr, bg);
    cairo_paint(cr);
    cairo_pattern_destroy(bg);

    /* a faint teal light behind the ring */
    cairo_pattern_t *glow = cairo_pattern_create_radial(512, 512, 0, 512, 512, 360);
    add_stop(glow, 0, BRAND_TEAL, 0.16);
    add_stop(glow, 1, BRAND_TEAL, 0);
    cairo_set_source(cr, glow);
    cairo_paint(cr);
    cairo_pattern_destroy(glow);
    cairo_restore(cr);
}

static void icon_chevrons(cairo_t *cr)
{
    const double d = 318, w = 44, h = 30;
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    cairo_set_line_width(cr, 30);
    source_brand(cr, BRAND_MIST, 0.92);
    for (int i = 0; i < 4; i++) {
        double dx = ARROWS[i][0], dy = ARROWS[i][1], px = -dy, py = dx;
        double bx = 512 + dx * d, by = 512 + dy * d;
        cairo_move_to(cr, bx + px * w, by + py * w);
        cairo_line_to(cr, 512 + dx * (d + h), 512 + dy * (d + h));
        cairo_line_to(cr, bx - px * w, by - py * w);
        cairo_stroke(cr);
    }
}

void draw_app_icon(cairo_t *cr, double size)
{
    enter(cr, 1);
    /* Brand.swift draws with y pointing up: flip into its space and scale 1024 to size */
    cairo_translate(cr, 0, size);
    cairo_scale(cr, size / 1024, -size / 1024);

    icon_body(cr);
    icon_chevrons(cr);

    const double r = 196;
    cairo_pattern_t *ring = cairo_pattern_create_linear(512, 512 + r + 32, 512, 512 - r - 32);
    add_stop(ring, 0, BRAND_TEAL_LIGHT, 1);
    add_stop(ring, 1, BRAND_TEAL, 1);
    cairo_set_source(cr, ring);
    cairo_set_line_width(cr, 64);
    cairo_arc(cr, 512, 512, r, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_pattern_destroy(ring);

    source_brand(cr, BRAND_AMBER, 1);
    cairo_arc(cr, 512, 512, 54, 0, 2 * M_PI);
    cairo_fill(cr);
    leave(cr);
}

/* ---- tray glyphs ---- */

/* All glyph coordinates are Brand.swift's statusImage: an 18 x 18 square, y up. */
#define GC 9.0
#define GLYPH_RING_R 5.6

static void glyph_ticks(cairo_t *cr)
{
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 1.5);
    for (int i = 0; i < 4; i++) {
        cairo_move_to(cr, GC + ARROWS[i][0] * 6.9, GC + ARROWS[i][1] * 6.9);
        cairo_line_to(cr, GC + ARROWS[i][0] * 8.4, GC + ARROWS[i][1] * 8.4);
    }
    cairo_stroke(cr);
}

static void glyph_dot(cairo_t *cr, double r)
{
    cairo_arc(cr, GC, GC, r, 0, 2 * M_PI);
    cairo_fill(cr);
}

static void glyph_ring(cairo_t *cr, bool dashed)
{
    cairo_set_line_width(cr, 1.6);
    if (dashed) {
        /* nine dashes, so the pattern closes evenly instead of ending in a stub */
        double period = 2 * M_PI * GLYPH_RING_R / 9, dash[2] = {period * 0.54, period * 0.46};
        cairo_set_dash(cr, dash, 2, 0);
    }
    cairo_arc(cr, GC, GC, GLYPH_RING_R, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
}

static void glyph_padlock(cairo_t *cr)
{
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 1.5);
    cairo_arc(cr, 9, 10.2, 3, 0, M_PI);
    cairo_stroke(cr);
    round_rect(cr, 4.6, 3.2, 8.8, 7.2, 1.6);
    cairo_fill(cr);
}

static void glyph_exclamation(cairo_t *cr)
{
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_width(cr, 1.8);
    cairo_move_to(cr, 9, 11.6);
    cairo_line_to(cr, 9, 8.4);
    cairo_stroke(cr);
    cairo_arc(cr, 9, 6.35, 0.95, 0, 2 * M_PI);
    cairo_fill(cr);
}

void draw_glyph(cairo_t *cr, double size, draw_glyph_kind g, uint32_t rgba)
{
    enter(cr, 1);
    /* Drawn opaque into a group and painted with the colour's alpha, so
     * overlapping strokes do not darken a translucent colour. */
    cairo_push_group(cr);
    cairo_save(cr);
    cairo_translate(cr, 0, size);
    cairo_scale(cr, size / 18, -size / 18);
    source_rgba(cr, rgba | 0xff, 1);

    switch (g) {
    case GLYPH_IDLE:
        glyph_ring(cr, false);
        glyph_dot(cr, 1.7);
        glyph_ticks(cr);
        break;
    case GLYPH_PAUSED:
        glyph_ring(cr, true);
        glyph_dot(cr, 1.7);
        break;
    case GLYPH_ACTIVE:
        /* a disc with a hole in the middle */
        cairo_set_fill_rule(cr, CAIRO_FILL_RULE_EVEN_ODD);
        cairo_arc(cr, GC, GC, GLYPH_RING_R + 0.8, 0, 2 * M_PI);
        cairo_new_sub_path(cr);
        cairo_arc(cr, GC, GC, 1.9, 0, 2 * M_PI);
        cairo_fill(cr);
        glyph_ticks(cr);
        break;
    case GLYPH_BUSY:
        glyph_padlock(cr);
        break;
    case GLYPH_PROBLEM:
        glyph_ring(cr, false);
        glyph_exclamation(cr);
        break;
    }
    cairo_restore(cr);
    cairo_pop_group_to_source(cr);
    cairo_paint_with_alpha(cr, (rgba & 0xff) / 255.0);
    leave(cr);
}
