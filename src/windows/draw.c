/* See draw.h. The numbers are those of src/linux/draw.c, in points; every
 * public function that takes a scale turns them into pixels itself, because
 * GDI+ hints text to the pixel grid only when it isn't transformed. GDI+ objects
 * may be used by one thread at a time, so the engine's thread and the UI's each
 * have fonts of their own. */
#include "draw.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../linux/describe.h"

static ARGB argb(uint32_t c, double alpha)
{
    ARGB a = (ARGB)lround((c & 0xff) * alpha);
    return a << 24 | c >> 8;
}

static uint32_t opaque(uint32_t rgb) { return rgb << 8 | 0xff; }

static BOOL CALLBACK start_gdiplus(PINIT_ONCE once, void *ok, void **ctx)
{
    static ULONG_PTR token;
    GdiplusStartupInput in = {.GdiplusVersion = 1};
    (void)once; (void)ctx;
    *(bool *)ok = GdiplusStartup(&token, &in, NULL) == Ok;
    return TRUE;
}

static bool start(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    static bool ok;
    InitOnceExecuteOnce(&once, start_gdiplus, &ok, NULL);
    return ok;
}

/* ------------------------------------------------------------------ canvas */

bool canvas_open(canvas *c, int w, int h)
{
    memset(c, 0, sizeof *c);
    if (!start() || w < 1 || h < 1) return false;
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = w;
    bi.bmiHeader.biHeight = -h;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void *bits = NULL;
    c->dc = CreateCompatibleDC(NULL);
    c->bitmap = c->dc ? CreateDIBSection(c->dc, &bi, DIB_RGB_COLORS, &bits, NULL, 0) : NULL;
    if (!c->bitmap) {
        canvas_close(c);
        return false;
    }
    c->old = SelectObject(c->dc, c->bitmap);
    c->bits = bits;
    c->w = w;
    c->h = h;
    if (GdipCreateBitmapFromScan0(w, h, w * 4, PixelFormat32bppPARGB, bits, &c->image) != Ok ||
        GdipGetImageGraphicsContext((GpImage *)c->image, &c->g) != Ok) {
        canvas_close(c);
        return false;
    }
    GdipSetSmoothingMode(c->g, SmoothingModeAntiAlias);
    GdipSetPixelOffsetMode(c->g, PixelOffsetModeHalf);
    GdipSetTextRenderingHint(c->g, TextRenderingHintAntiAliasGridFit);
    return true;
}

void canvas_close(canvas *c)
{
    if (c->g) GdipDeleteGraphics(c->g);
    if (c->image) GdipDisposeImage((GpImage *)c->image);
    if (c->old) SelectObject(c->dc, c->old);
    if (c->bitmap) DeleteObject(c->bitmap);
    if (c->dc) DeleteDC(c->dc);
    memset(c, 0, sizeof *c);
}

bool canvas_save_png(canvas *c, const wchar_t *path)
{
    static const CLSID PNG = {0x557cf406, 0x1a04, 0x11d3, {0x9a, 0x73, 0x00, 0x00, 0xf8, 0x1e, 0xf3, 0x2e}};
    GdiFlush();
    GdipFlush(c->g, FlushIntentionSync);
    return GdipSaveImageToFile((GpImage *)c->image, path, &PNG, NULL) == Ok;
}

HICON canvas_icon(canvas *c)
{
    HICON icon = NULL;
    GdipFlush(c->g, FlushIntentionSync);
    return GdipCreateHICONFromBitmap(c->image, &icon) == Ok ? icon : NULL;
}

/* ------------------------------------------------------------------ shapes */

static void round_path(GpPath *p, double x, double y, double w, double h, double r)
{
    REAL d = (REAL)(2 * fmin(r, fmin(w, h) / 2)), X = (REAL)x, Y = (REAL)y, R = (REAL)(x + w), B = (REAL)(y + h);
    if (d <= 0) {
        GdipAddPathRectangle(p, X, Y, (REAL)w, (REAL)h);
        return;
    }
    GdipAddPathArc(p, X, Y, d, d, 180, 90);
    GdipAddPathArc(p, R - d, Y, d, d, 270, 90);
    GdipAddPathArc(p, R - d, B - d, d, d, 0, 90);
    GdipAddPathArc(p, X, B - d, d, d, 90, 90);
    GdipClosePathFigure(p);
}

static GpBrush *solid(ARGB color)
{
    GpSolidFill *b = NULL;
    GdipCreateSolidFill(color, &b);
    return (GpBrush *)b;
}

static GpPen *pen(ARGB color, double width)
{
    GpPen *p = NULL;
    GdipCreatePen1(color, (REAL)width, UnitPixel, &p);
    return p;
}

void draw_round_rect(GpGraphics *g, double x, double y, double w, double h, double r, uint32_t fill, uint32_t line,
                     double width)
{
    GpPath *p = NULL;
    if (w <= 0 || h <= 0 || GdipCreatePath(FillModeAlternate, &p) != Ok) return;
    if (fill & 0xff) {
        GpBrush *b = solid(argb(fill, 1));
        round_path(p, x, y, w, h, r);
        GdipFillPath(g, b, p);
        GdipDeleteBrush(b);
    }
    if ((line & 0xff) && width > 0) {
        GpPen *pe = pen(argb(line, 1), width);
        GdipResetPath(p);
        round_path(p, x + width / 2, y + width / 2, w - width, h - width, r - width / 2);
        GdipDrawPath(g, pe, p);
        GdipDeletePen(pe);
    }
    GdipDeletePath(p);
}

void draw_disc(GpGraphics *g, double cx, double cy, double r, uint32_t fill)
{
    GpBrush *b = solid(argb(fill, 1));
    GdipFillEllipse(g, b, (REAL)(cx - r), (REAL)(cy - r), (REAL)(2 * r), (REAL)(2 * r));
    GdipDeleteBrush(b);
}

static void circle(GpGraphics *g, double cx, double cy, double r, ARGB color, double width)
{
    GpPen *p = pen(color, width);
    GdipDrawEllipse(g, p, (REAL)(cx - r), (REAL)(cy - r), (REAL)(2 * r), (REAL)(2 * r));
    GdipDeletePen(p);
}

static void stroke(GpGraphics *g, double x1, double y1, double x2, double y2, ARGB color, double width, bool round_ends)
{
    GpPen *p = pen(color, width);
    if (round_ends) GdipSetPenLineCap197819(p, LineCapRound, LineCapRound, DashCapRound);
    GdipDrawLine(g, p, (REAL)x1, (REAL)y1, (REAL)x2, (REAL)y2);
    GdipDeletePen(p);
}

void draw_line(GpGraphics *g, double x1, double y1, double x2, double y2, uint32_t rgba, double width)
{
    stroke(g, x1, y1, x2, y2, argb(rgba, 1), width, false);
}

static void rect_fill(GpGraphics *g, double x, double y, double w, double h, ARGB color)
{
    if (w <= 0 || h <= 0) return;
    GpBrush *b = solid(color);
    GdipFillRectangle(g, b, (REAL)x, (REAL)y, (REAL)w, (REAL)h);
    GdipDeleteBrush(b);
}

/* ------------------------------------------------------------------ text */

typedef enum { FACE_MONO, FACE_UI, FACE_SEMIBOLD } typeface;
typedef struct { typeface family; double size; bool bold; } face;
typedef struct { typeface family; int px4; bool bold; GpFont *font; double height; } cached_font;

#define CACHED_FONTS 16

/* Fonts in use lately, one set per thread. */
static const cached_font *font(face f, double scale)
{
    static const wchar_t *const NAMES[][3] = {
        [FACE_MONO] = {L"Cascadia Mono", L"Consolas", L"Courier New"},
        [FACE_UI] = {L"Segoe UI", L"Tahoma", L"Arial"},
        [FACE_SEMIBOLD] = {L"Segoe UI Semibold", L"Segoe UI", L"Arial"},
    };
    static __thread cached_font cache[CACHED_FONTS];
    static __thread int next;
    int px4 = (int)lround(f.size * scale * 4);      /* quarters of a pixel */
    for (int i = 0; i < CACHED_FONTS; i++)
        if (cache[i].font && cache[i].family == f.family && cache[i].px4 == px4 && cache[i].bold == f.bold)
            return &cache[i];
    GpFontFamily *ff = NULL;
    for (int i = 0; i < 3 && !ff; i++)
        if (GdipCreateFontFamilyFromName(NAMES[f.family][i], NULL, &ff) != Ok) ff = NULL;
    if (!ff) GdipGetGenericFontFamilySansSerif(&ff);
    cached_font *c = &cache[next++ % CACHED_FONTS];
    if (c->font) GdipDeleteFont(c->font);
    *c = (cached_font){f.family, px4, f.bold, NULL, 0};
    INT style = f.bold ? FontStyleBold : FontStyleRegular;
    UINT16 em = 2048, line = 2400;
    GdipCreateFont(ff, (REAL)(px4 / 4.0), style, UnitPixel, &c->font);
    GdipGetEmHeight(ff, style, &em);
    GdipGetLineSpacing(ff, style, &line);
    c->height = px4 / 4.0 * line / em;
    GdipDeleteFontFamily(ff);
    return c;
}

static const GpStringFormat *format(void)
{
    static __thread GpStringFormat *f;
    if (!f) {
        GpStringFormat *generic;
        GdipStringFormatGetGenericTypographic(&generic);
        GdipCloneStringFormat(generic, &f);
        GdipSetStringFormatFlags(f, StringFormatFlagsNoWrap | StringFormatFlagsNoClip |
                                        StringFormatFlagsMeasureTrailingSpaces);
    }
    return f;
}

static int widen(const char *s, wchar_t *w, int len)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, w, len);
    return n > 0 ? n - 1 : 0;
}

/* Width in whole pixels, height of a line. */
static void text_size(GpGraphics *g, face f, const char *s, double scale, double *w, double *h)
{
    wchar_t t[256];
    int n = widen(s, t, 256);
    const cached_font *cf = font(f, scale);
    RectF at = {0, 0, 10000, 1000}, box = {0, 0, 0, 0};
    GdipMeasureString(g, t, n, cf->font, &at, format(), &box, NULL, NULL);
    *w = ceil(box.Width - 0.01);
    *h = ceil(cf->height - 0.01);
}

/* The left edge at x, centred in a box of height box_h that starts at y. */
static void text_draw(GpGraphics *g, face f, const char *s, double x, double y, double box_h, ARGB color, double scale)
{
    wchar_t t[256];
    int n = widen(s, t, 256);
    const cached_font *cf = font(f, scale);
    GpBrush *b = solid(color);
    RectF at = {(REAL)round(x), (REAL)round(y + (box_h - cf->height) / 2), 10000, (REAL)cf->height + 8};
    GdipDrawString(g, t, n, cf->font, &at, format(), b);
    GdipDeleteBrush(b);
}

/* ------------------------------------------------------------------ pointer ring */

void draw_ring(GpGraphics *g, double cx, double cy, double diameter, uint32_t rgba, bool dragging, double scale)
{
    double r = (diameter / 2 - 2) * scale;
    if (dragging) draw_disc(g, cx, cy, r, (rgba & ~0xffu) | (uint32_t)lround((rgba & 0xff) * 0.35));
    circle(g, cx, cy, r, argb(rgba, 1), 2.5 * scale);
}

/* ------------------------------------------------------------------ hint labels */

static void upper(const char *s, char *out, size_t len)
{
    size_t n = 0;
    for (; s[n] && n + 1 < len; n++) out[n] = s[n] >= 'a' && s[n] <= 'z' ? (char)(s[n] - 32) : s[n];
    out[n] = 0;
}

double draw_hint_width(GpGraphics *g, const char *label, const config *c, double scale)
{
    char text[16];
    double w, h;
    upper(label, text, sizeof text);
    text_size(g, (face){FACE_MONO, c->hint_font_size, true}, text, scale, &w, &h);
    return w + 10 * scale;
}

void draw_hint(GpGraphics *g, double cx, double cy, const char *label, int typed, const config *c, double scale)
{
    face f = {FACE_MONO, c->hint_font_size, true};
    char text[16], first[16];
    upper(label, text, sizeof text);
    int len = (int)strlen(text);
    typed = typed < 0 ? 0 : typed > len ? len : typed;
    snprintf(first, sizeof first, "%.*s", typed, text);
    double w, h, tw = 0, th;
    text_size(g, f, text, scale, &w, &h);
    if (typed) text_size(g, f, first, scale, &tw, &th);
    double x = round(cx - w / 2 - 5 * scale), y = round(cy - h / 2 - 2 * scale);
    draw_round_rect(g, x, y, w + 10 * scale, h + 4 * scale, 4 * scale, c->color_hint_bg, 0, 0);
    if (typed) text_draw(g, f, first, x + 5 * scale, y + 2 * scale, h, argb(c->color_hint_typed, 1), scale);
    text_draw(g, f, text + typed, x + 5 * scale + tw, y + 2 * scale, h, argb(c->color_hint_fg, 1), scale);
}

/* ------------------------------------------------------------------ grid */

static void grid_label(GpGraphics *g, const char *s, double cx, double cy, double size, ARGB color, double scale)
{
    face f = {FACE_MONO, size, true};
    double w, h;
    text_size(g, f, s, scale, &w, &h);
    text_draw(g, f, s, cx - w / 2, cy - h / 2, h, color, scale);
}

void draw_grid(GpGraphics *g, double w, double h, prect a, uint32_t rgba, bool dim, double scale)
{
    /* whole pixels keep the lines sharp */
    double x0 = round(a.x), y0 = round(a.y), x1 = round(a.x + a.w), y1 = round(a.y + a.h);
    if (dim) {
        ARGB shade = 0x40000000;
        double top = fmin(h, fmax(0, y0)), bottom = fmin(h, fmax(0, y1));
        rect_fill(g, 0, 0, w, top, shade);
        rect_fill(g, 0, bottom, w, h - bottom, shade);
        rect_fill(g, 0, top, fmin(w, x0), bottom - top, shade);
        rect_fill(g, fmax(0, x1), top, w - fmax(0, x1), bottom - top, shade);
    }
    if (x0 >= w || y0 >= h || x1 <= 0 || y1 <= 0) return;
    rect_fill(g, x0, y0, x1 - x0, y1 - y0, argb(rgba, 0.08));

    double frame = fmax(1, round(2 * scale)), hair = fmax(1, round(scale)), inner_h = y1 - y0 - 2 * frame;
    ARGB line = argb(rgba, 1), faint = argb(rgba, 0.7);
    rect_fill(g, x0, y0, x1 - x0, frame, line);
    rect_fill(g, x0, y1 - frame, x1 - x0, frame, line);
    rect_fill(g, x0, y0 + frame, frame, inner_h, line);
    rect_fill(g, x1 - frame, y0 + frame, frame, inner_h, line);
    double mx = round((x0 + x1 - hair) / 2), my = round((y0 + y1 - hair) / 2);
    rect_fill(g, mx, y0 + frame, hair, inner_h, faint);
    rect_fill(g, x0 + frame, my, x1 - x0 - 2 * frame, hair, faint);

    if (a.w > 120 * scale && a.h > 120 * scale) {
        double size = fmin(28, fmax(12, fmin(a.w, a.h) / scale / 12)), off = size * scale;
        double cx = a.x + a.w / 2, cy = a.y + a.h / 2;
        ARGB ink = argb(rgba, 0.9);
        grid_label(g, "H", a.x + a.w * 0.25, cy - off, size, ink, scale);
        grid_label(g, "L", a.x + a.w * 0.75, cy - off, size, ink, scale);
        grid_label(g, "K", cx + off, a.y + a.h * 0.25, size, ink, scale);
        grid_label(g, "J", cx + off, a.y + a.h * 0.75, size, ink, scale);
    }
}

/* ------------------------------------------------------------------ cheat sheet */

static const face TITLE = {FACE_SEMIBOLD, 15, false};
static const face CAPTION = {FACE_UI, 11, false};
static const face GROUP_NAME = {FACE_UI, 10.5, true};
static const face KEYCAP = {FACE_SEMIBOLD, 12, false};
static const face ACTION = {FACE_UI, 13, false};

enum {
    PAD = 16, RING_SIZE = 14, HEADER_GAP = 8, COLUMN_GAP = 26, GROUP_GAP = 12, ROW_GAP = 5, KEY_GAP = 4,
    KEY_ACTION_GAP = 10, KEY_COLUMN_MIN = 84, SHEET_MIN_WIDTH = 300, CAP_MIN_W = 22, CAP_MIN_H = 20,
    CAP_PAD = 6, MAX_CHORDS_SHOWN = 3, SPLIT_ROWS = 9, MAX_GROUPS = 8,
};

#define WHITE(alpha) argb(0xffffffffu, alpha)

typedef struct {
    describe_row *rows;
    int           nrows;
    char          title[64];
    int           ngroups, first[MAX_GROUPS], count[MAX_GROUPS];   /* rows of group g: first[g] .. +count[g] */
    int           ncolumns, column_first[2], column_groups[2];     /* groups of column k */
} key_sheet;

/* The hint mode starts with a made-up row: the first hint letters, then "…". */
static void hint_sample_row(const config *c, describe_row *row)
{
    memset(row, 0, sizeof *row);
    for (int i = 0; i < 3 && c->hint_chars[i]; i++) {
        char one[2] = {c->hint_chars[i], 0};
        upper(one, row->keys[row->nkeys++], sizeof row->keys[0]);
    }
    snprintf(row->keys[row->nkeys++], sizeof row->keys[0], "…");
    snprintf(row->action, sizeof row->action, "Type a label to jump there");
    row->group = "Hints";
}

static void sheet_split(key_sheet *s)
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

static bool sheet_load(key_sheet *s, const config *c, int mode)
{
    memset(s, 0, sizeof *s);
    s->rows = calloc(MAX_BINDS + 1, sizeof *s->rows);
    if (!s->rows) return false;
    const char *name = describe_mode_name(c, mode);
    describe_mode_title(name, s->title, sizeof s->title);
    int at = 0;
    if (!strcmp(name, "hint")) hint_sample_row(c, &s->rows[at++]);
    s->nrows = at + describe_rows(c, mode, s->rows + at, MAX_BINDS);
    for (int i = at; i < s->nrows; i++)             /* long lists keep their first keys */
        if (s->rows[i].nkeys > MAX_CHORDS_SHOWN) s->rows[i].nkeys = MAX_CHORDS_SHOWN;
    sheet_split(s);
    return true;
}

/* Lays the sheet out and, with paint, draws it: one walk for both, so the size
 * measured is the size painted. Everything from here on is in pixels. */
typedef struct {
    GpGraphics *g;
    double      scale;
    bool        paint;
} pass;

static double px(const pass *p, double points) { return round(points * p->scale); }

static void sheet_row(const pass *p, const describe_row *row, double x, double y, double *w, double *h)
{
    double cap_h, cx = x, tw, th, aw, ah;
    text_size(p->g, KEYCAP, "Hg", p->scale, &tw, &th);
    cap_h = fmax(px(p, CAP_MIN_H), th);
    text_size(p->g, ACTION, row->action, p->scale, &aw, &ah);
    *h = fmax(cap_h, ah);
    for (int i = 0; i < row->nkeys; i++) {
        text_size(p->g, KEYCAP, row->keys[i], p->scale, &tw, &th);
        double cw = fmax(px(p, CAP_MIN_W), tw + 2 * px(p, CAP_PAD));
        if (p->paint) {
            double cy = y + round((*h - cap_h) / 2);
            draw_round_rect(p->g, cx, cy, cw, cap_h, 5 * p->scale, 0xffffff12u, 0xffffff29u, fmax(1, px(p, 1)));
            text_draw(p->g, KEYCAP, row->keys[i], cx + (cw - tw) / 2, cy, cap_h, WHITE(0.88), p->scale);
        }
        cx += cw + px(p, KEY_GAP);
    }
    double keys = fmax(px(p, KEY_COLUMN_MIN), cx - px(p, KEY_GAP) - x), ax = x + keys + px(p, KEY_ACTION_GAP);
    if (p->paint) text_draw(p->g, ACTION, row->action, ax, y, *h, WHITE(0.8), p->scale);
    *w = ax + aw - x;
}

static void sheet_group(const pass *p, const key_sheet *s, int group, double x, double y, double *w, double *h)
{
    char name[32];
    double tw, th;
    upper(s->rows[s->first[group]].group, name, sizeof name);
    text_size(p->g, GROUP_NAME, name, p->scale, &tw, &th);
    if (p->paint) text_draw(p->g, GROUP_NAME, name, x, y, th, argb(opaque(BRAND_TEAL), 1), p->scale);
    *w = tw;
    *h = th;
    for (int i = 0; i < s->count[group]; i++) {
        double rw, rh;
        *h += px(p, ROW_GAP);
        sheet_row(p, &s->rows[s->first[group] + i], x, y + *h, &rw, &rh);
        *w = fmax(*w, rw);
        *h += rh;
    }
}

static void sheet_walk(const pass *p, const key_sheet *s, double *w, double *h, double full_w)
{
    static const char HIDES[] = "? hides this";
    double pad = px(p, PAD), ring = px(p, RING_SIZE), title_w, title_h, cap_w, cap_h;
    text_size(p->g, TITLE, s->title, p->scale, &title_w, &title_h);
    text_size(p->g, CAPTION, HIDES, p->scale, &cap_w, &cap_h);
    double head = fmax(ring, title_h);
    if (p->paint) {
        circle(p->g, pad + ring / 2, pad + head / 2, ring / 2 - 1.25 * p->scale, argb(opaque(BRAND_TEAL), 1),
               2.5 * p->scale);
        text_draw(p->g, TITLE, s->title, pad + ring + px(p, HEADER_GAP), pad, head, WHITE(0.88), p->scale);
        text_draw(p->g, CAPTION, HIDES, full_w - pad - cap_w, pad, head, WHITE(0.6), p->scale);
    }
    double x = pad, top = pad + head + px(p, GROUP_GAP), bottom = top;
    for (int k = 0; k < s->ncolumns; k++) {
        double y = top, col = 0;
        for (int i = 0; i < s->column_groups[k]; i++) {
            double gw, gh;
            if (i) y += px(p, GROUP_GAP);
            sheet_group(p, s, s->column_first[k] + i, x, y, &gw, &gh);
            col = fmax(col, gw);
            y += gh;
        }
        bottom = fmax(bottom, y);
        x += col + (k + 1 < s->ncolumns ? px(p, COLUMN_GAP) : 0);
    }
    double header = pad + ring + px(p, HEADER_GAP) + title_w + 2 * px(p, HEADER_GAP) + cap_w;
    *w = fmax(px(p, SHEET_MIN_WIDTH), fmax(header, x) + pad);
    *h = bottom + pad;
}

void draw_cheatsheet_size(const config *c, int mode, double scale, int *w, int *h)
{
    static __thread canvas small;       /* only to measure text on */
    key_sheet s;
    *w = *h = 0;
    if ((!small.g && !canvas_open(&small, 1, 1)) || !sheet_load(&s, c, mode)) return;
    pass p = {small.g, scale, false};
    double pw, ph;
    sheet_walk(&p, &s, &pw, &ph, 0);
    *w = (int)ceil(pw);
    *h = (int)ceil(ph);
    free(s.rows);
}

void draw_cheatsheet(GpGraphics *g, const config *c, int mode, double scale)
{
    int w, h;
    key_sheet s;
    draw_cheatsheet_size(c, mode, scale, &w, &h);
    if (!w || !sheet_load(&s, c, mode)) return;
    draw_round_rect(g, 0, 0, w, h, 14 * scale, BRAND_SLATE << 8 | 0xf0, 0xffffff1au, fmax(1, round(scale)));
    pass p = {g, scale, true};
    double pw, ph;
    sheet_walk(&p, &s, &pw, &ph, w);
    free(s.rows);
}

/* ------------------------------------------------------------------ app icon */

/* The four directions of h j k l: up, right, down, left. */
static const double ARROWS[4][2] = {{0, -1}, {1, 0}, {0, 1}, {-1, 0}};

/* The drawing is 1024 units wide with its body 100 from the edges; this maps
 * its units to pixels. */
typedef struct { double s, ox, oy; } mapping;

static PointF at_unit(mapping m, double x, double y)
{
    return (PointF){(REAL)(m.ox + x * m.s), (REAL)(m.oy + y * m.s)};
}

static void icon_body(GpGraphics *g, mapping m)
{
    GpPath *p = NULL;
    if (GdipCreatePath(FillModeAlternate, &p) != Ok) return;
    PointF corner = at_unit(m, 100, 100), top = at_unit(m, 512, 99), end = at_unit(m, 512, 925);
    round_path(p, corner.X, corner.Y, 824 * m.s, 824 * m.s, 185 * m.s);
    GpLineGradient *bg = NULL;
    GdipCreateLineBrush(&top, &end, argb(opaque(BRAND_SLATE_TOP), 1), argb(opaque(BRAND_SLATE), 1), WrapModeTileFlipXY,
                        &bg);
    GdipFillPath(g, (GpBrush *)bg, p);
    GdipDeleteBrush((GpBrush *)bg);

    /* a faint teal light behind the ring */
    PointF glow_at = at_unit(m, 152, 152);
    REAL d = (REAL)(720 * m.s);
    GpPathGradient *glow = NULL;
    GdipResetPath(p);
    GdipAddPathEllipse(p, glow_at.X, glow_at.Y, d, d);
    if (GdipCreatePathGradientFromPath(p, &glow) == Ok) {
        ARGB edge = argb(opaque(BRAND_TEAL), 0);
        INT one = 1;
        GdipSetPathGradientCenterColor(glow, argb(opaque(BRAND_TEAL), 0.16));
        GdipSetPathGradientSurroundColorsWithCount(glow, &edge, &one);
        GdipFillPath(g, (GpBrush *)glow, p);
        GdipDeleteBrush((GpBrush *)glow);
    }
    GdipDeletePath(p);
}

void draw_app_icon(GpGraphics *g, double x, double y, double size, double margin)
{
    double s = size / 1024 * (1024 - 2 * margin) / 824;
    mapping m = {s, x + size / 2 - 512 * s, y + size / 2 - 512 * s};
    icon_body(g, m);

    GpPen *arrow = pen(argb(opaque(BRAND_MIST), 0.92), 30 * s);
    GdipSetPenLineCap197819(arrow, LineCapRound, LineCapRound, DashCapRound);
    GdipSetPenLineJoin(arrow, LineJoinRound);
    for (int i = 0; i < 4; i++) {
        double dx = ARROWS[i][0], dy = ARROWS[i][1], qx = -dy, qy = dx;
        PointF pt[3] = {at_unit(m, 512 + dx * 318 + qx * 44, 512 + dy * 318 + qy * 44),
                        at_unit(m, 512 + dx * 348, 512 + dy * 348),
                        at_unit(m, 512 + dx * 318 - qx * 44, 512 + dy * 318 - qy * 44)};
        GdipDrawLines(g, arrow, pt, 3);
    }
    GdipDeletePen(arrow);

    PointF top = at_unit(m, 512, 512 - 229), end = at_unit(m, 512, 512 + 229), corner = at_unit(m, 316, 316);
    GpLineGradient *shine = NULL;
    GpPen *ring = NULL;
    GdipCreateLineBrush(&top, &end, argb(opaque(BRAND_TEAL_LIGHT), 1), argb(opaque(BRAND_TEAL), 1), WrapModeTileFlipXY,
                        &shine);
    GdipCreatePen2((GpBrush *)shine, (REAL)(64 * s), UnitPixel, &ring);
    GdipDrawEllipse(g, ring, corner.X, corner.Y, (REAL)(392 * s), (REAL)(392 * s));
    GdipDeletePen(ring);
    GdipDeleteBrush((GpBrush *)shine);
    draw_disc(g, x + size / 2, y + size / 2, 54 * s, opaque(BRAND_AMBER));
}

/* ------------------------------------------------------------------ tray glyphs */

/* Coordinates are Brand.swift's statusImage, an 18 x 18 square, with y down. */
#define GLYPH_RING_R 5.6

typedef struct { GpGraphics *g; double x, y, u; ARGB c; } glyph;

static void glyph_ticks(const glyph *k)
{
    for (int i = 0; i < 4; i++) {
        double dx = ARROWS[i][0], dy = ARROWS[i][1];
        stroke(k->g, k->x + (9 + dx * 6.9) * k->u, k->y + (9 + dy * 6.9) * k->u, k->x + (9 + dx * 8.4) * k->u,
               k->y + (9 + dy * 8.4) * k->u, k->c, 1.5 * k->u, true);
    }
}

static void glyph_arc(const glyph *k, double x, double y, double d, double from, double sweep, double width)
{
    GpPen *p = pen(k->c, width * k->u);
    GdipDrawArc(k->g, p, (REAL)(k->x + x * k->u), (REAL)(k->y + y * k->u), (REAL)(d * k->u), (REAL)(d * k->u),
                (REAL)from, (REAL)sweep);
    GdipDeletePen(p);
}

void draw_glyph(GpGraphics *g, double x, double y, double size, draw_glyph_kind kind, uint32_t rgba)
{
    glyph k = {g, x, y, size / 18, argb(rgba, 1)};
    double u = k.u, cx = x + 9 * u, cy = y + 9 * u;
    switch (kind) {
    case GLYPH_IDLE:
        circle(g, cx, cy, GLYPH_RING_R * u, k.c, 1.6 * u);
        draw_disc(g, cx, cy, 1.7 * u, rgba);
        glyph_ticks(&k);
        break;
    case GLYPH_PAUSED:
        for (int i = 0; i < 9; i++)     /* nine dashes, so the pattern closes evenly */
            glyph_arc(&k, 9 - GLYPH_RING_R, 9 - GLYPH_RING_R, 2 * GLYPH_RING_R, i * 40, 21.6, 1.6);
        draw_disc(g, cx, cy, 1.7 * u, rgba);
        break;
    case GLYPH_ACTIVE:                  /* a disc with a hole in the middle: a very thick ring */
        circle(g, cx, cy, (GLYPH_RING_R + 0.8 + 1.9) / 2 * u, k.c, (GLYPH_RING_R + 0.8 - 1.9) * u);
        glyph_ticks(&k);
        break;
    case GLYPH_BUSY:
        glyph_arc(&k, 6, 4.8, 6, 180, 180, 1.5);
        draw_round_rect(g, x + 4.6 * u, y + 7.6 * u, 8.8 * u, 7.2 * u, 1.6 * u, rgba, 0, 0);
        break;
    case GLYPH_PROBLEM:
        circle(g, cx, cy, GLYPH_RING_R * u, k.c, 1.6 * u);
        stroke(g, cx, y + 6.4 * u, cx, y + 9.6 * u, k.c, 1.8 * u, true);
        draw_disc(g, cx, y + 11.65 * u, 0.95 * u, rgba);
        break;
    }
}
