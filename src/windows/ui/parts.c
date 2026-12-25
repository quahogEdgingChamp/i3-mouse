/* The parts of a page: see view.h. Each measures itself, and paints itself when
 * the walk is for painting. Positions are pixels from the top of the page;
 * drawing moves them up by what is scrolled away (u->top). */
#include "view_private.h"

#include <commctrl.h>
#include <math.h>
#include <shellscalingapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ helpers */

wchar_t *view_wide(const char *s, wchar_t *buf, int len)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, buf, len)) buf[len - 1] = 0;
    return buf;
}

COLORREF view_colorref(uint32_t c) { return RGB(c >> 24 & 0xff, c >> 16 & 0xff, c >> 8 & 0xff); }

void view_monitor_dpi(HMONITOR m, UINT *x, UINT *y) { GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, x, y); }

static int px(const ui *u, double points) { return (int)lround(points * u->v->scale); }
static int hairline(const ui *u) { return px(u, 1) > 1 ? px(u, 1) : 1; }
static bool in_sight(const ui *u, int y, int h) { return u->paint && y + h >= u->top && y <= u->bottom; }

/* c over back, as one opaque colour: GDI draws text with those only. */
static uint32_t mix(uint32_t c, uint32_t back)
{
    uint32_t a = c & 0xff, out = 0xff;
    for (int s = 8; s < 32; s += 8) out |= ((c >> s & 0xff) * a + (back >> s & 0xff) * (255 - a) + 127) / 255 << s;
    return out;
}

static bool same_part(const ui *u, int id, int index, int as_id, int as_index)
{
    (void)u;
    return id && id == as_id && index == as_index;
}

bool view_is_hot(const ui *u, int id, int index) { return same_part(u, id, index, u->v->hot_id, u->v->hot_index); }

static bool is_pressed(const ui *u, int id, int index)
{
    return view_is_hot(u, id, index) && same_part(u, id, index, u->v->press_id, u->v->press_index);
}

/* ------------------------------------------------------------------ drawing */

void view_fill(ui *u, RECT r, uint32_t c)
{
    if (!u->paint) return;
    OffsetRect(&r, 0, -u->top);
    SetDCBrushColor(u->dc, view_colorref(c));
    FillRect(u->dc, &r, GetStockObject(DC_BRUSH));
}

void view_box(ui *u, RECT r, double radius, uint32_t fill, uint32_t edge)
{
    if (!in_sight(u, r.top, r.bottom - r.top)) return;
    GdiFlush();                         /* GDI's part first; both write to the same pixels */
    draw_round_rect(u->g, r.left, r.top - u->top, r.right - r.left, r.bottom - r.top, radius * u->v->scale, fill, edge,
                    hairline(u));
}

void view_fill_soft(ui *u, RECT r, uint32_t c) { view_box(u, r, 0, c, 0); }

void view_focus_ring(ui *u, int id, int index, RECT r, double radius)
{
    const view *v = u->v;
    if (!u->paint || !v->keyboard || !v->wnd || GetFocus() != v->wnd) return;
    if (!same_part(u, id, index, v->focus_id, v->focus_index)) return;
    int out = px(u, 2);
    InflateRect(&r, out, out);
    GdiFlush();
    draw_round_rect(u->g, r.left, r.top - u->top, r.right - r.left, r.bottom - r.top, (radius + 2) * v->scale, 0,
                    v->colors.text, px(u, 2));
}

void view_wide_label(ui *u, const wchar_t *s, RECT r, uint32_t color, UINT align)
{
    if (!in_sight(u, r.top, r.bottom - r.top)) return;
    OffsetRect(&r, 0, -u->top);
    SetTextColor(u->dc, view_colorref(color));
    DrawTextW(u->dc, s, -1, &r, align | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
}

void view_label(ui *u, const char *s, RECT r, uint32_t color, UINT align)
{
    wchar_t w[512];
    if (s && s[0]) view_wide_label(u, view_wide(s, w, 512), r, color, align);
}

static int label_width(ui *u, const char *s)
{
    wchar_t w[512];
    SIZE size = {0, 0};
    view_wide(s, w, 512);
    GetTextExtentPoint32W(u->dc, w, lstrlenW(w), &size);
    return size.cx;
}

/* ------------------------------------------------------------------ text with markup */

/* Takes a tag or an entity at s, or one character. Returns how many bytes. */
static int next_char(const char *s, bool *bold, bool *mono, char out[8])
{
    static const struct { const char *text; char ch; } ENTITY[] = {{"&lt;", '<'}, {"&gt;", '>'}, {"&amp;", '&'}};
    out[0] = 0;
    if (!strncmp(s, "<b>", 3)) { *bold = true; return 3; }
    if (!strncmp(s, "</b>", 4)) { *bold = false; return 4; }
    if (!strncmp(s, "<tt>", 4)) { *mono = true; return 4; }
    if (!strncmp(s, "</tt>", 5)) { *mono = false; return 5; }
    for (int i = 0; i < 3; i++)
        if (!strncmp(s, ENTITY[i].text, strlen(ENTITY[i].text))) {
            out[0] = ENTITY[i].ch;
            out[1] = 0;
            return (int)strlen(ENTITY[i].text);
        }
    int n = 1;
    while (((unsigned char)s[n] & 0xc0) == 0x80 && n < 4) n++;
    memcpy(out, s, (size_t)n);
    out[n] = 0;
    return n;
}

static char *plain(view *v, const char *markup)
{
    size_t len = strlen(markup), n = 0;
    char *out = view_room(v, len);
    if (!out) return NULL;
    bool b = false, m = false;
    for (const char *s = markup; *s;) {
        char c[8];
        s += next_char(s, &b, &m, c);
        for (int i = 0; c[i]; i++) out[n++] = c[i];
    }
    out[n] = 0;
    return out;
}

typedef struct { font_kind normal, bold, mono; } fonts;
static const fonts BODY = {FONT_BODY, FONT_BOLD, FONT_MONO};
static const fonts SMALL = {FONT_SMALL, FONT_SMALL_BOLD, FONT_SMALL_MONO};

/* Wraps markup into a column and returns its height. Words of different fonts
 * share a baseline. */
static int flow(ui *u, const char *markup, int x, int y, int w, fonts f, uint32_t color, bool centered)
{
    enum { MAX_RUNS = 200 };
    typedef struct { wchar_t text[96]; int len, x, w; font_kind font; } run;
    static run line[MAX_RUNS];
    TEXTMETRICW tm;
    view_font(u, f.normal);
    GetTextMetricsW(u->dc, &tm);
    int space, step = (int)lround(tm.tmHeight * 1.12), top = y, nruns = 0, at = 0;
    SIZE sz;
    GetTextExtentPoint32W(u->dc, L" ", 1, &sz);
    space = sz.cx;
    bool bold = false, mono = false, more = true;
    const char *s = markup;
    while (more) {
        /* a word: runs without a space between them, each in one font */
        run word[8];
        int nword = 0, word_w = 0;
        bool spaced = false, broke = false;
        while (*s == ' ') { s++; spaced = true; }
        while (*s && *s != ' ' && *s != '\n') {
            char c[8];
            bool b = bold, m = mono;
            s += next_char(s, &bold, &mono, c);
            if (!c[0]) continue;
            b = bold;
            m = mono;
            font_kind k = m ? f.mono : b ? f.bold : f.normal;
            if ((!nword || word[nword - 1].font != k || word[nword - 1].len > 90) && nword < 8)
                word[nword++] = (run){.font = k};
            run *r = &word[nword - 1];
            if (r->len < 92) r->len += MultiByteToWideChar(CP_UTF8, 0, c, -1, r->text + r->len, 4) - 1;
            /* a space inside <tt> stays with its word */
            if (mono && *s == ' ' && r->len < 90) {
                r->text[r->len++] = L' ';
                s++;
            }
        }
        if (*s == '\n') { broke = true; s++; }
        else if (!*s) more = false;
        for (int i = 0; i < nword; i++) {
            view_font(u, word[i].font);
            GetTextExtentPoint32W(u->dc, word[i].text, word[i].len, &sz);
            word[i].w = sz.cx;
            word_w += sz.cx;
        }
        int gap = spaced && nruns ? space : 0;
        bool wrap = nruns && at + gap + word_w > w;
        for (int pass = 0; pass < 2; pass++) {
            /* first the line that is full, then, at the end or a break, this one */
            bool out = pass == 0 ? wrap : (broke || !more);
            if (pass == 1) {
                for (int i = 0; i < nword && nruns < MAX_RUNS; i++) {
                    at += i ? 0 : nruns ? gap : 0;
                    line[nruns] = word[i];
                    line[nruns++].x = at;
                    at += word[i].w;
                }
            }
            if (!out) continue;
            if (in_sight(u, y, step)) {
                int left = x + (centered ? (w - at) / 2 : 0);
                SetTextColor(u->dc, view_colorref(color));
                SetTextAlign(u->dc, TA_BASELINE);
                for (int i = 0; i < nruns; i++) {
                    view_font(u, line[i].font);
                    ExtTextOutW(u->dc, left + line[i].x, y - u->top + tm.tmAscent, 0, NULL, line[i].text,
                                (UINT)line[i].len, NULL);
                }
                SetTextAlign(u->dc, TA_TOP);
            }
            y += step;
            nruns = at = 0;
            gap = 0;
        }
    }
    return y - top;
}

/* The same, without painting. */
static int flow_height(ui *u, const char *markup, int w, fonts f)
{
    bool paint = u->paint;
    u->paint = false;
    int h = flow(u, markup, 0, 0, w, f, 0, false);
    u->paint = paint;
    return h;
}

static void text_part(ui *u, part_role role, const char *markup, RECT r)
{
    if (!u->paint) view_add_part(u, 0, role, plain(u->v, markup), r);
}

static void paragraph(ui *u, const char *markup, fonts f, uint32_t color, bool centered)
{
    int h = flow(u, markup, u->x, u->y, u->w, f, color, centered);
    text_part(u, PART_TEXT, markup, (RECT){u->x, u->y, u->x + u->w, u->y + h});
    u->y += h;
}

/* ------------------------------------------------------------------ text parts */

void ui_gap(ui *u, double points) { u->y += px(u, points); }

/* Space before a part inside a card, where rows bring their own. */
static void inside(ui *u, double points)
{
    if (u->in_card) ui_gap(u, points);
}

void ui_title(ui *u, const wchar_t *icon, const char *text)
{
    int h = px(u, 36), left = u->x;
    if (icon) {
        RECT box = {u->x, u->y, u->x + h, u->y + h};
        view_box(u, box, 9, u->v->colors.soft, 0);
        view_font(u, FONT_BIG_ICON);
        view_wide_label(u, icon, box, u->v->colors.accent, DT_CENTER);
        left += h + px(u, 12);
    }
    RECT r = {left, u->y, u->x + u->w, u->y + h};
    view_font(u, FONT_TITLE);
    view_label(u, text, r, u->v->colors.text, DT_LEFT);
    view_add_part(u, 0, PART_HEADING, text, r);
    u->y += h + px(u, 14);
}

void ui_heading(ui *u, const char *text)
{
    RECT r = {u->x, u->y, u->x + u->w, u->y + px(u, 22)};
    view_font(u, FONT_HEADING);
    view_label(u, text, r, u->v->colors.text, DT_LEFT);
    view_add_part(u, 0, PART_HEADING, text, r);
    u->y = r.bottom + px(u, 8);
}

void ui_text(ui *u, const char *markup)
{
    inside(u, 10);
    paragraph(u, markup, BODY, u->v->colors.text, false);
    ui_gap(u, u->in_card ? 10 : 12);
}

void ui_note(ui *u, const char *markup)
{
    inside(u, 10);
    paragraph(u, markup, SMALL, u->v->colors.dim, false);
    ui_gap(u, u->in_card ? 10 : 12);
}

void ui_centered(ui *u, const char *text, int size, bool dim)
{
    static const font_kind KIND[] = {FONT_SMALL, FONT_BODY, FONT_TITLE};
    fonts f = {KIND[size], KIND[size], KIND[size]};
    paragraph(u, text, f, dim ? u->v->colors.dim : u->v->colors.text, true);
    ui_gap(u, 6);
}

void ui_code(ui *u, const char *text)
{
    int pad = px(u, 12), lines = 1, line_h = px(u, 19), y;
    for (const char *s = text; *s; s++) lines += *s == '\n';
    inside(u, 10);
    RECT r = {u->x, u->y, u->x + u->w, u->y + lines * line_h + 2 * px(u, 9)};
    view_box(u, r, 7, u->v->colors.code, u->v->colors.edge);
    view_font(u, FONT_MONO);
    y = r.top + px(u, 9);
    for (const char *s = text; ; y += line_h) {
        size_t n = strcspn(s, "\n");
        char one[256];
        snprintf(one, sizeof one, "%.*s", (int)n, s);
        view_label(u, one, (RECT){r.left + pad, y, r.right - pad, y + line_h}, u->v->colors.text, DT_LEFT);
        if (!s[n]) break;
        s += n + 1;
    }
    view_add_part(u, 0, PART_TEXT, text, r);
    u->y = r.bottom + px(u, 12);
}

void ui_callout(ui *u, bool warning, const char *title, const char *markup)
{
    const palette *c = &u->v->colors;
    uint32_t tone = warning ? c->warn : c->accent;
    int pad = px(u, 14), icon_w = px(u, 26), inner = u->w - 2 * pad - icon_w;
    int title_h = title ? flow_height(u, title, inner, (fonts){FONT_BOLD, FONT_BOLD, FONT_MONO}) + px(u, 3) : 0;
    int text_h = flow_height(u, markup, inner, SMALL);
    inside(u, 10);
    RECT r = {u->x, u->y, u->x + u->w, u->y + title_h + text_h + 2 * px(u, 11)};
    view_box(u, r, 8, warning ? c->warn_soft : c->soft, 0);
    view_font(u, FONT_ICON);
    RECT ir = {r.left + pad, r.top + px(u, 11), r.left + pad + icon_w, r.top + px(u, 31)};
    view_wide_label(u, warning ? L"\xE7BA" : L"\xE946", ir, tone, DT_LEFT);
    int x = r.left + pad + icon_w, y = r.top + px(u, 11);
    if (title) {
        flow(u, title, x, y, inner, (fonts){FONT_BOLD, FONT_BOLD, FONT_MONO}, c->text, false);
        text_part(u, PART_TEXT, title, (RECT){x, y, x + inner, y + title_h});
    }
    flow(u, markup, x, y + title_h, inner, SMALL, c->text, false);
    text_part(u, PART_TEXT, markup, (RECT){x, y + title_h, x + inner, y + title_h + text_h});
    u->y = r.bottom + px(u, 14);
}

void ui_custom(ui *u, double height, const char *name, void (*paint)(GpGraphics *, double, double, double, double, double))
{
    int h = px(u, height);
    RECT r = {u->x, u->y, u->x + u->w, u->y + h};
    if (in_sight(u, r.top, h)) {
        GdiFlush();
        paint(u->g, r.left, r.top - u->top, u->w, h, u->v->scale);
    }
    if (name) view_add_part(u, 0, PART_IMAGE, name, r);
    u->y += h;
    ui_gap(u, 12);
}

/* ------------------------------------------------------------------ cards and rows */

void ui_card(ui *u)
{
    view *v = u->v;
    int k = u->card++;
    if (u->paint && k < v->ncards) view_box(u, v->cards[k], 9, v->colors.card, v->colors.edge);
    if (!u->paint && k < MAX_CARDS) {
        v->cards[k] = (RECT){u->x, u->y, u->x + u->w, u->y};
        v->ncards = k + 1;
    }
    u->card_x = u->x;
    u->card_w = u->w;
    u->x += px(u, 16);
    u->w -= 2 * px(u, 16);
    u->rows = 0;
    u->in_card = true;
}

void ui_card_end(ui *u)
{
    int k = u->card - 1;
    if (!u->paint && k < MAX_CARDS) u->v->cards[k].bottom = u->y;
    u->x = u->card_x;
    u->w = u->card_w;
    u->in_card = false;
    ui_gap(u, 24);
}

static void row_line(ui *u)
{
    if (u->in_card && u->rows++) {
        RECT r = {u->x, u->y, u->x + u->w, u->y + hairline(u)};
        view_fill_soft(u, r, u->v->colors.line);
    }
}

/* A row with its title and the line under it on the left, leaving `control`
 * pixels on the right; indent is for a dot or an icon. Returns the control's
 * place, as high as the row. */
static RECT row(ui *u, const char *title, const char *sub, int control, int indent)
{
    row_line(u);
    fonts name = {FONT_BODY, FONT_BOLD, FONT_MONO};
    int w = u->w - control - (control ? px(u, 16) : 0) - indent, x = u->x + indent;
    int th = flow_height(u, title, w, name), sh = sub && sub[0] ? flow_height(u, sub, w, SMALL) + px(u, 1) : 0;
    int h = th + sh + 2 * px(u, 10), min = px(u, 48);
    if (h < min) h = min;
    int y = u->y + (h - th - sh) / 2;
    flow(u, title, x, y, w, name, u->v->colors.text, false);
    if (sh) flow(u, sub, x, y + th + px(u, 1), w, SMALL, u->v->colors.dim, false);
    RECT r = {u->x + u->w - control, u->y, u->x + u->w, u->y + h};
    u->y += h;
    return r;
}

/* What a screen reader says for a row: its title and the line under it. */
static const char *row_name(ui *u, const char *title, const char *sub)
{
    if (u->paint) return "";
    char all[600];
    snprintf(all, sizeof all, "%s%s%s", title, sub && sub[0] ? ". " : "", sub ? sub : "");
    return plain(u->v, all);
}

static RECT middle(RECT r, int h)
{
    r.top += (r.bottom - r.top - h) / 2;
    r.bottom = r.top + h;
    return r;
}

void ui_status(ui *u, uint32_t dot, const char *title, const char *sub)
{
    RECT r = row(u, title, sub, 0, px(u, 24));
    if (in_sight(u, r.top, r.bottom - r.top)) {
        GdiFlush();
        draw_disc(u->g, u->x + px(u, 7), (r.top + r.bottom) / 2.0 - u->top, 4.5 * u->v->scale, dot);
    }
    text_part(u, PART_TEXT, row_name(u, title, sub), (RECT){u->x, r.top, u->x + u->w, r.bottom});
}

void ui_line(ui *u, const char *title, const char *sub)
{
    RECT r = row(u, title, sub, 0, 0);
    text_part(u, PART_TEXT, row_name(u, title, sub), (RECT){u->x, r.top, u->x + u->w, r.bottom});
}

static void paint_switch(ui *u, RECT r, bool on, bool hot)
{
    const palette *c = &u->v->colors;
    int h = r.bottom - r.top;
    view_box(u, r, h / 2.0, on ? c->accent : hot ? c->control_hot : c->control, on ? 0 : c->off);
    if (!in_sight(u, r.top, h)) return;
    double knob = h * (hot ? 0.33 : 0.29), cx = on ? r.right - h / 2.0 : r.left + h / 2.0;
    draw_disc(u->g, cx, (r.top + r.bottom) / 2.0 - u->top, knob, on ? c->on_accent : c->off);
}

void ui_switch(ui *u, int id, const char *title, const char *sub, bool on)
{
    int left = u->x, right = u->x + u->w;
    RECT r = row(u, title, sub, px(u, 42), 0), s = middle(r, px(u, 21));
    paint_switch(u, s, on, view_is_hot(u, id, 0));
    view_focus_ring(u, id, 0, s, 11);
    part *p = view_add_part(u, id, PART_SWITCH, row_name(u, title, sub), (RECT){left, r.top, right, r.bottom});
    if (p) p->on = on;
}

static void format_value(double v, double step, const char *unit, char *out, size_t len)
{
    char num[32];
    snprintf(num, sizeof num, "%.*f", step < 0.1 ? 2 : step < 1 ? 1 : 0, v);
    if (strchr(num, '.')) {
        char *end = num + strlen(num) - 1;
        while (*end == '0') *end-- = 0;
        if (*end == '.') *end = 0;
    }
    snprintf(out, len, "%s%s", num, unit);
}

void ui_slider(ui *u, int id, const char *title, const char *sub, double value, double lo, double hi, double step,
               const char *unit, bool logarithmic)
{
    const palette *c = &u->v->colors;
    int text_w = px(u, 84);
    RECT r = row(u, title, sub, px(u, 200) + text_w, 0), track = middle(r, px(u, 28));
    char text[48];
    format_value(value, step, unit, text, sizeof text);
    view_font(u, FONT_SMALL);
    view_label(u, text, (RECT){r.right - text_w + px(u, 8), r.top, r.right, r.bottom}, c->dim, DT_RIGHT);
    track.right -= text_w;

    double at = logarithmic ? log(value / lo) / log(hi / lo) : (value - lo) / (hi - lo);
    at = at < 0 || at != at ? 0 : at > 1 ? 1 : at;
    double inset = SLIDER_THUMB / 2.0 * u->v->scale, cy = (track.top + track.bottom) / 2.0;
    double x0 = track.left + inset, x1 = track.right - inset, x = x0 + (x1 - x0) * at;
    int half = px(u, 2);
    view_box(u, (RECT){(LONG)x0, (LONG)cy - half, (LONG)x1, (LONG)cy + half}, 2, c->control_edge, 0);
    view_box(u, (RECT){(LONG)x0, (LONG)cy - half, (LONG)x, (LONG)cy + half}, 2, c->accent, 0);
    if (in_sight(u, r.top, r.bottom - r.top)) {
        bool held = u->v->drag_id == id, hot = view_is_hot(u, id, 0);
        draw_disc(u->g, x, cy - u->top, inset, mix(c->edge, c->card));
        draw_disc(u->g, x, cy - u->top, inset - 1 * u->v->scale, u->v->dark ? 0x3a4149ffu : 0xffffffffu);
        draw_disc(u->g, x, cy - u->top, inset * (held ? 0.42 : hot ? 0.62 : 0.52), c->accent);
    }
    view_focus_ring(u, id, 0, track, 6);
    part *p = view_add_part(u, id, PART_SLIDER, row_name(u, title, sub), track);
    if (p) {
        p->v = value;
        p->lo = lo;
        p->hi = hi;
        p->step = step;
        p->logarithmic = logarithmic;
        p->value = view_keep(u->v, text);
    }
}

static void paint_button(ui *u, int id, int index, RECT r, const char *label, bool primary, bool disabled)
{
    const palette *c = &u->v->colors;
    bool hot = view_is_hot(u, id, index) && !disabled, down = is_pressed(u, id, index);
    uint32_t back = primary ? (down ? mix((c->accent & ~0xffu) | 0xc0, c->window) : hot ? mix((c->accent & ~0xffu) | 0xe0, c->window) : c->accent)
                            : down ? c->control : hot ? c->control_hot : c->control;
    view_box(u, r, 6, back, primary ? 0 : c->control_edge);
    view_font(u, primary ? FONT_BOLD : FONT_BODY);
    view_label(u, label, r, disabled ? c->off : primary ? c->on_accent : c->text, DT_CENTER);
    view_focus_ring(u, id, index, r, 6);
}

static int button_width(ui *u, const char *label, bool primary)
{
    view_font(u, primary ? FONT_BOLD : FONT_BODY);
    int w = label_width(u, label) + 2 * px(u, 14), min = px(u, 76);
    return w < min ? min : w;
}

static void button_part(ui *u, int id, RECT r, const char *label, bool disabled)
{
    part *p = view_add_part(u, id, PART_BUTTON, label, r);
    if (p) p->disabled = disabled;
}

void ui_choice(ui *u, int id, const char *title, const char *sub, const char *const *options, int n, int selected)
{
    const palette *c = &u->v->colors;
    int wide = px(u, 110);
    view_font(u, FONT_BODY);
    for (int i = 0; i < n; i++) {
        int w = label_width(u, options[i]) + px(u, 44);
        if (w > wide) wide = w;
    }
    RECT r = row(u, title, sub, wide, 0), box = middle(r, px(u, 30));
    const char *now = selected >= 0 && selected < n ? options[selected] : "";
    view_box(u, box, 6, view_is_hot(u, id, 0) ? c->control_hot : c->control, c->control_edge);
    view_font(u, FONT_BODY);
    view_label(u, now, (RECT){box.left + px(u, 12), box.top, box.right - px(u, 28), box.bottom}, c->text, DT_LEFT);
    view_font(u, FONT_SMALL);
    RECT arrow = {box.right - px(u, 26), box.top, box.right - px(u, 8), box.bottom};
    if (in_sight(u, box.top, box.bottom - box.top)) {
        double ax = (arrow.left + arrow.right) / 2.0, ay = (arrow.top + arrow.bottom) / 2.0 - u->top, s = u->v->scale;
        GdiFlush();
        draw_line(u->g, ax - 4 * s, ay - 2 * s, ax, ay + 2 * s, c->dim, 1.4 * s);
        draw_line(u->g, ax, ay + 2 * s, ax + 4 * s, ay - 2 * s, c->dim, 1.4 * s);
    }
    view_focus_ring(u, id, 0, box, 6);
    part *p = view_add_part(u, id, PART_CHOICE, row_name(u, title, sub), box);
    if (!p) return;
    size_t len = 1;
    for (int i = 0; i < n; i++) len += strlen(options[i]) + 1;
    p->value = view_keep(u->v, now);
    p->selected = selected;
    p->options = view_room(u->v, len);
    char *o = p->options;
    for (int i = 0; o && i < n; i++) o += sprintf(o, "%s", options[i]) + 1;
    if (o) *o = 0;
}

void ui_color(ui *u, int id, const char *title, uint32_t rgba)
{
    const palette *c = &u->v->colors;
    char hex[16];
    snprintf(hex, sizeof hex, (rgba & 0xff) == 0xff ? "#%06x" : "#%08x", (rgba & 0xff) == 0xff ? rgba >> 8 : rgba);
    RECT r = row(u, title, NULL, px(u, 142), 0), box = middle(r, px(u, 26));
    view_font(u, FONT_SMALL_MONO);
    view_label(u, hex, (RECT){box.left, box.top, box.right - px(u, 58), box.bottom}, c->dim, DT_RIGHT);
    box.left = box.right - px(u, 48);
    view_box(u, box, 6, rgba, c->control_edge);
    view_focus_ring(u, id, 0, box, 6);
    part *p = view_add_part(u, id, PART_BUTTON, title, box);
    if (p) p->value = view_keep(u->v, hex);
}

void ui_row_button(ui *u, int id, const char *title, const char *sub, const char *label)
{
    int w = button_width(u, label, false);
    RECT b = middle(row(u, title, sub, w, 0), px(u, 30));
    paint_button(u, id, 0, b, label, false, false);
    text_part(u, PART_TEXT, row_name(u, title, sub), (RECT){u->x, b.top, b.left, b.bottom});
    button_part(u, id, b, label, false);
}

/* ------------------------------------------------------------------ entries: real edit controls in a painted box */

void view_entry_box(ui *u, int id, const char *name, const char *text, RECT r, bool search)
{
    view *v = u->v;
    const palette *c = &v->colors;
    HWND wnd = NULL;
    for (int i = 0; i < v->nentries; i++)
        if (v->entries[i].id == id) wnd = v->entries[i].wnd;
    bool focused = wnd && GetFocus() == wnd;
    v->entry_back = mix(c->control, search ? c->sidebar : c->card);
    view_box(u, r, 6, v->entry_back, focused ? c->accent : c->control_edge);
    if (search) {
        view_font(u, FONT_ICON);
        view_wide_label(u, L"\xE721", (RECT){r.left + px(u, 8), r.top, r.left + px(u, 28), r.bottom}, c->dim, DT_LEFT);
    }
    if (u->paint && !wnd) {             /* --render-ui has no control to show the text */
        view_font(u, search ? FONT_BODY : FONT_MONO);
        view_label(u, text[0] || !search ? text : name,
                   (RECT){r.left + px(u, search ? 32 : 10), r.top, r.right - px(u, 8), r.bottom},
                   text[0] ? c->text : c->dim, DT_LEFT);
    }
    part *p = view_add_part(u, id, PART_ENTRY, name, r);
    if (p) p->value = view_keep(v, text);
}

void ui_entry(ui *u, int id, const char *title, const char *sub, const char *text, double width)
{
    RECT box = middle(row(u, title, sub, px(u, width), 0), px(u, 32));
    view_entry_box(u, id, row_name(u, title, sub), text, box, false);
}

static LRESULT CALLBACK entry_proc(HWND h, UINT m, WPARAM w, LPARAM l, UINT_PTR id, DWORD_PTR data)
{
    view *v = (view *)data;
    if (m == WM_KEYDOWN && w == VK_RETURN) {
        view_entry_changed(v, EN_KILLFOCUS, h);
        return 0;
    }
    if (m == WM_KEYDOWN && view_key(v, w)) return 0;
    if (m == WM_CHAR && (w == L'\r' || w == L'\t' || w == 0x06 || w == 0x17)) return 0;    /* no beep for the keys above */
    if (m == WM_MOUSEWHEEL) return SendMessageW(v->wnd, m, w, l);
    if (m == WM_NCDESTROY) RemoveWindowSubclass(h, entry_proc, id);
    return DefSubclassProc(h, m, w, l);
}

void view_entry_fonts(view *v)
{
    ui u = {.v = v, .dc = GetDC(NULL)};
    for (int i = 0; i < v->nentries; i++) {
        bool search = v->entries[i].id == v->spec.search_id;
        view_font(&u, search ? FONT_BODY : FONT_MONO);
        SendMessageW(v->entries[i].wnd, WM_SETFONT, (WPARAM)v->fonts[search ? FONT_BODY : FONT_MONO], TRUE);
    }
    ReleaseDC(NULL, u.dc);
}

void view_entry_make(view *v, entry *e)
{
    e->wnd = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL, 0, 0, 10, 10, v->wnd, (HMENU)(INT_PTR)(1000 + e->id),
                             GetModuleHandleW(NULL), NULL);
    SendMessageW(e->wnd, EM_LIMITTEXT, 120, 0);
    if (e->id == v->spec.search_id) SendMessageW(e->wnd, EM_SETCUEBANNER, TRUE, (LPARAM)L"Search help");
    SetWindowSubclass(e->wnd, entry_proc, 1, (DWORD_PTR)v);
    view_entry_fonts(v);
}

void view_entry_set(entry *e, const char *text)
{
    wchar_t now[256], want[256];
    GetWindowTextW(e->wnd, now, 256);
    if (!lstrcmpW(now, view_wide(text, want, 256))) return;
    e->setting = true;
    SetWindowTextW(e->wnd, want);
    e->setting = false;
}

void view_entry_text(view *v, int id, char *out, int len)
{
    wchar_t w[256] = L"";
    for (int i = 0; i < v->nentries; i++)
        if (v->entries[i].id == id) GetWindowTextW(v->entries[i].wnd, w, 256);
    if (!WideCharToMultiByte(CP_UTF8, 0, w, -1, out, len, NULL, NULL)) out[0] = 0;
}

void view_entry_changed(view *v, int code, HWND wnd)
{
    for (int i = 0; i < v->nentries; i++) {
        entry *e = &v->entries[i];
        if (e->wnd != wnd || e->setting) continue;
        if (code == EN_SETFOCUS) v->focus_id = e->id;
        if (code == EN_SETFOCUS || code == EN_KILLFOCUS) InvalidateRect(v->wnd, NULL, FALSE);
        if (code == EN_CHANGE || code == EN_KILLFOCUS) v->spec.act(v, e->id, code == EN_KILLFOCUS, v->spec.data);
        return;
    }
}

/* ------------------------------------------------------------------ keys */

/* The caps of "Win+Shift+M H ←": chords stand apart, keys of one chord close.
 * Returns the width; paints when x >= 0. */
static int caps(ui *u, const char *keys, int x, int mid)
{
    const palette *c = &u->v->colors;
    int h = px(u, 22), at = 0;
    view_font(u, FONT_KEYCAP);
    for (const char *s = keys; *s;) {
        while (*s == ' ') s++;
        size_t n = strcspn(s, " ");
        if (!n) break;
        if (at) at += px(u, 9);
        for (size_t from = 0; from < n;) {
            size_t to = from + 1;       /* "Win++" is Win and + */
            while (to < n && s[to] != '+') to++;
            char cap[48];
            snprintf(cap, sizeof cap, "%.*s", (int)(to - from), s + from);
            int w = label_width(u, cap) + 2 * px(u, 7);
            if (w < h) w = h;
            if (from) at += px(u, 4);
            if (x >= 0) {
                RECT r = {x + at, mid - h / 2, x + at + w, mid - h / 2 + h};
                view_box(u, r, 5, c->control, c->control_edge);
                view_label(u, cap, r, c->text, DT_CENTER);
            }
            at += w;
            from = to + 1;
        }
        s += n;
    }
    return at;
}

void ui_chord(ui *u, int id, const char *title, const char *sub, const char *keys, bool recording)
{
    static const char PROMPT[] = "Type a shortcut… (Esc cancels)";
    int pad = px(u, 8), w;
    if (recording) {
        view_font(u, FONT_BODY);
        w = label_width(u, PROMPT) + 2 * pad;
    } else {
        w = caps(u, keys, -1, 0) + (id ? 2 * pad : 0);
    }
    int left = u->x, right = u->x + u->w;
    RECT r = row(u, title, sub, w, 0), box = middle(r, px(u, 32));
    if (id && (recording || view_is_hot(u, id, 0))) view_box(u, box, 7, recording ? u->v->colors.soft : u->v->colors.control, 0);
    if (recording) {
        view_font(u, FONT_BODY);
        view_label(u, PROMPT, box, u->v->colors.accent, DT_CENTER);
    } else {
        caps(u, keys, box.left + (id ? pad : 0), (box.top + box.bottom) / 2);
    }
    view_focus_ring(u, id, 0, box, 7);
    part *p = view_add_part(u, id, id ? PART_BUTTON : PART_TEXT, row_name(u, title, sub),
                            id ? (RECT){left, r.top, right, r.bottom} : box);
    if (p) p->value = view_keep(u->v, recording ? "recording" : keys);
}

void ui_keys(ui *u, const char *keys, const char *markup)
{
    int column = px(u, u->in_card ? 158 : 128), need = caps(u, keys, -1, 0) + px(u, 14);
    if (need > column) column = need;
    int text_h = flow_height(u, markup, u->w - column, BODY), h = text_h > px(u, 24) ? text_h : px(u, 24);
    if (u->in_card) u->y += px(u, u->rows++ ? 4 : 10);
    TEXTMETRICW tm;
    view_font(u, FONT_BODY);
    GetTextMetricsW(u->dc, &tm);
    int first = u->y + (h - text_h) / 2;
    caps(u, keys, u->x, first + tm.tmHeight / 2 + px(u, 1));
    flow(u, markup, u->x + column, first, u->w - column, BODY, u->v->colors.text, false);
    if (!u->paint) {
        char all[700];
        snprintf(all, sizeof all, "%s: %s", keys, markup);
        text_part(u, PART_TEXT, all, (RECT){u->x, u->y, u->x + u->w, u->y + h});
    }
    u->y += h + px(u, 6);
}

void ui_step(ui *u, int number, const char *title, const char *keys, const char *markup)
{
    const palette *c = &u->v->colors;
    int disc = px(u, 24), x = u->x + disc + px(u, 12), w = u->w - disc - px(u, 12), top;
    u->y += px(u, u->rows++ ? 8 : 14);
    top = u->y;
    if (in_sight(u, top, disc)) {
        GdiFlush();
        draw_disc(u->g, u->x + disc / 2.0, top + disc / 2.0 - u->top, disc / 2.0, c->accent);
    }
    char n[12];
    snprintf(n, sizeof n, "%d", number);
    view_font(u, FONT_SMALL_BOLD);
    view_label(u, n, (RECT){u->x, top, u->x + disc, top + disc}, c->on_accent, DT_CENTER);
    view_font(u, FONT_BOLD);
    int tw = label_width(u, title);
    view_label(u, title, (RECT){x, top, x + w, top + disc}, c->text, DT_LEFT);
    if (keys && keys[0]) caps(u, keys, x + tw + px(u, 12), top + disc / 2);
    int h = flow(u, markup, x, top + disc + px(u, 2), w, BODY, c->dim, false);
    if (!u->paint) {
        char all[900];
        snprintf(all, sizeof all, "%d. %s%s%s. %s", number, title, keys && keys[0] ? ": " : "", keys ? keys : "", markup);
        text_part(u, PART_TEXT, all, (RECT){u->x, top, u->x + u->w, top + disc + h});
    }
    u->y = top + disc + px(u, 2) + h + px(u, 8);
}

void ui_ref(ui *u, const char *name, const char *markup)
{
    fonts f = {FONT_MONO, FONT_MONO, FONT_MONO};
    int top;
    row_line(u);
    u->y += px(u, 9);
    top = u->y;
    u->y += flow(u, name, u->x, u->y, u->w, f, u->v->colors.accent, false) + px(u, 1);
    u->y += flow(u, markup, u->x, u->y, u->w, SMALL, u->v->colors.text, false);
    if (!u->paint) {
        char all[900];
        snprintf(all, sizeof all, "%s: %s", name, markup);
        text_part(u, PART_TEXT, all, (RECT){u->x, top, u->x + u->w, u->y});
    }
    u->y += px(u, 9);
}

void ui_glyph_row(ui *u, draw_glyph_kind glyph, const char *title, const char *text)
{
    RECT r = row(u, title, text, 0, px(u, 34));
    if (in_sight(u, r.top, r.bottom - r.top)) {
        GdiFlush();
        draw_glyph(u->g, u->x, (r.top + r.bottom) / 2.0 - u->top - px(u, 10), px(u, 20), glyph, u->v->colors.text);
    }
    text_part(u, PART_TEXT, row_name(u, title, text), (RECT){u->x, r.top, u->x + u->w, r.bottom});
}

void ui_group(ui *u, const char *text)
{
    char upper[64];
    size_t n = 0;
    for (; text[n] && n + 1 < sizeof upper; n++)
        upper[n] = text[n] >= 'a' && text[n] <= 'z' ? (char)(text[n] - 32) : text[n];
    upper[n] = 0;
    u->y += px(u, u->rows ? 8 : 12);
    RECT r = {u->x, u->y, u->x + u->w, u->y + px(u, 16)};
    view_font(u, FONT_GROUP);
    view_label(u, upper, r, u->v->colors.accent, DT_LEFT);
    view_add_part(u, 0, PART_HEADING, text, r);
    u->y = r.bottom;
    if (!u->rows) u->rows = 1;
}

/* ------------------------------------------------------------------ buttons, check boxes, segments */

static void buttons(ui *u, const ui_button *b, int n, bool centered)
{
    int h = px(u, 32), gap = px(u, 8), total = 0, x;
    for (int i = 0; i < n; i++) total += button_width(u, b[i].label, b[i].primary) + (i ? gap : 0);
    inside(u, 12);
    x = u->x + (centered ? (u->w - total) / 2 : 0);
    int left = x;
    for (int i = 0; i < n; i++) {
        int w = button_width(u, b[i].label, b[i].primary);
        if (x > left && x + w > u->x + u->w) {      /* no room: the rest goes under them */
            x = left;
            u->y += h + gap;
        }
        RECT r = {x, u->y, x + w, u->y + h};
        paint_button(u, b[i].id, 0, r, b[i].label, b[i].primary, b[i].disabled);
        button_part(u, b[i].id, r, b[i].label, b[i].disabled);
        x += w + gap;
    }
    u->y += h + px(u, u->in_card ? 14 : 12);
}

void ui_buttons(ui *u, const ui_button *b, int n) { buttons(u, b, n, false); }
void ui_buttons_centered(ui *u, const ui_button *b, int n) { buttons(u, b, n, true); }

static void check(ui *u, int id, const char *label, bool on, int x, int y, int h)
{
    const palette *c = &u->v->colors;
    int box = px(u, 18);
    view_font(u, FONT_BODY);
    RECT r = {x, y, x + box + px(u, 8) + label_width(u, label), y + h}, b = middle(r, box);
    b.right = b.left + box;
    bool hot = view_is_hot(u, id, 0);
    view_box(u, b, 4, on ? c->accent : hot ? c->control_hot : c->control, on ? 0 : c->off);
    if (on && in_sight(u, y, h)) {
        double s = u->v->scale, bx = b.left, by = b.top - u->top;
        GdiFlush();
        draw_line(u->g, bx + 4.5 * s, by + 9.3 * s, bx + 7.7 * s, by + 12.4 * s, c->on_accent, 1.8 * s);
        draw_line(u->g, bx + 7.4 * s, by + 12.4 * s, bx + 13.6 * s, by + 5.9 * s, c->on_accent, 1.8 * s);
    }
    view_font(u, FONT_BODY);
    view_label(u, label, (RECT){b.right + px(u, 8), r.top, r.right + px(u, 4), r.bottom}, c->text, DT_LEFT);
    view_focus_ring(u, id, 0, b, 4);
    part *p = view_add_part(u, id, PART_CHECK, label, r);
    if (p) p->on = on;
}

void ui_check(ui *u, int id, const char *label, bool on, bool centered)
{
    view_font(u, FONT_BODY);
    int w = px(u, 26) + label_width(u, label);
    check(u, id, label, on, u->x + (centered ? (u->w - w) / 2 : 0), u->y, px(u, 26));
    u->y += px(u, 34);
}

void ui_segments(ui *u, int id, const char *const *labels, int n, int selected)
{
    const palette *c = &u->v->colors;
    int h = px(u, 32), w = 0, each;
    view_font(u, FONT_BOLD);
    for (int i = 0; i < n; i++) {
        int l = label_width(u, labels[i]) + 2 * px(u, 12);
        if (l > w) w = l;
    }
    each = w * n > u->w ? u->w / n : w;
    RECT all = {u->x, u->y, u->x + each * n, u->y + h};
    view_box(u, all, 7, c->control, c->control_edge);
    for (int i = 0; i < n; i++) {
        RECT r = {all.left + i * each, all.top, all.left + (i + 1) * each, all.bottom}, in = r;
        InflateRect(&in, -px(u, 3), -px(u, 3));
        bool sel = i == selected;
        if (sel || view_is_hot(u, id, i)) view_box(u, in, 5, sel ? c->accent : c->control_hot, 0);
        view_font(u, sel ? FONT_BOLD : FONT_BODY);
        view_label(u, labels[i], in, sel ? c->on_accent : c->text, DT_CENTER);
        view_focus_ring(u, id, i, in, 5);
        part *p = view_add_part(u, id, PART_SEGMENT, labels[i], r);
        if (p) {
            p->index = i;
            p->on = sel;
        }
    }
    u->y += h + px(u, 16);
}

/* ------------------------------------------------------------------ footers */

void ui_footer_button(ui *u, int id, const char *label, bool primary)
{
    int w = button_width(u, label, primary), h = px(u, 32);
    RECT r = {u->w - w, u->y + px(u, 12), u->w, u->y + px(u, 12) + h};
    paint_button(u, id, 0, r, label, primary, false);
    button_part(u, id, r, label, false);
    u->w = r.left - px(u, 8);
}

void ui_footer_check(ui *u, int id, const char *label, bool on)
{
    check(u, id, label, on, u->x, u->y + px(u, 12), px(u, 32));
    u->x += px(u, 26) + label_width(u, label) + px(u, 24);
}
