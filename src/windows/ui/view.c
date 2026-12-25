/* See view.h. The window side: fonts and colours, input, scrolling, painting.
 * The parts themselves are in parts.c. */
#include "view_private.h"

#include <commctrl.h>
#include <dwmapi.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windowsx.h>

#include "../../linux/describe.h"

#define SIDEBAR_W   196
#define FOOTER_H    56
#define BAR_W       6           /* the scroll bar */
#define TOAST_MS    3500
#define WHEEL_STEP  96          /* points per notch */

enum { TIMER_TOAST = 1 };

static view *views[8];          /* every view, for a change of theme */

/* ------------------------------------------------------------------ colours */

static const palette DARK = {
    .window = 0x1c2025ff, .sidebar = 0x15191dff, .card = 0x272c33ff, .edge = 0xffffff14, .line = 0xffffff12,
    .text = 0xeef1f3ff, .dim = 0xa3adb5ff, .accent = 0x4cc3bcff, .on_accent = 0x0d1a1aff, .soft = 0x4cc3bc2e,
    .control = 0xffffff14, .control_hot = 0xffffff22, .control_edge = 0xffffff26, .off = 0x8a949cff,
    .code = 0x12161aff, .warn = 0xe3a84aff, .warn_soft = 0xe3a84a26, .good = 0x4bc07cff, .bad = 0xf07167ff,
};
static const palette LIGHT = {
    .window = 0xf5f6f7ff, .sidebar = 0xeaecefff, .card = 0xffffffff, .edge = 0x00000017, .line = 0x00000012,
    .text = 0x1b1f24ff, .dim = 0x5a646cff, .accent = 0x14807aff, .on_accent = 0xffffffff, .soft = 0x14807a22,
    .control = 0x0000000d, .control_hot = 0x00000018, .control_edge = 0x00000026, .off = 0x767f87ff,
    .code = 0xeef0f2ff, .warn = 0x9a5b00ff, .warn_soft = 0xe3a84a33, .good = 0x1f8a4cff, .bad = 0xc0392bff,
};

static uint32_t system_color(int which)
{
    COLORREF c = GetSysColor(which);
    return (uint32_t)GetRValue(c) << 24 | (uint32_t)GetGValue(c) << 16 | (uint32_t)GetBValue(c) << 8 | 0xff;
}

/* A contrast theme's own colours, and only those. */
static palette contrast_palette(void)
{
    uint32_t back = system_color(COLOR_WINDOW), ink = system_color(COLOR_WINDOWTEXT), pick = system_color(COLOR_HIGHLIGHT);
    return (palette){.window = back, .sidebar = back, .card = back, .edge = ink, .line = ink, .text = ink, .dim = ink,
                     .accent = pick, .on_accent = system_color(COLOR_HIGHLIGHTTEXT), .soft = back, .control = back,
                     .control_hot = back, .control_edge = ink, .off = ink, .code = back, .warn = ink, .warn_soft = back,
                     .good = ink, .bad = ink};
}

bool view_dark_mode(void)
{
    DWORD light = 1, n = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &light, &n);
    return !light;
}

static bool high_contrast(void)
{
    HIGHCONTRASTW hc = {.cbSize = sizeof hc};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON);
}

static void take_theme(view *v)
{
    v->dark = view_dark_mode();
    v->colors = high_contrast() ? contrast_palette() : v->dark ? DARK : LIGHT;
    if (v->wnd) {
        BOOL dark = v->dark;
        DwmSetWindowAttribute(v->wnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof dark);
    }
    if (v->entry_brush) DeleteObject(v->entry_brush);
    v->entry_brush = NULL;
}

/* ------------------------------------------------------------------ fonts */

static BOOL CALLBACK found_font(const LOGFONTW *f, const TEXTMETRICW *m, DWORD type, LPARAM found)
{
    (void)f; (void)m; (void)type;
    *(bool *)found = true;
    return FALSE;
}

static bool have_font(const wchar_t *name)
{
    bool found = false;
    HDC dc = GetDC(NULL);
    LOGFONTW f = {.lfCharSet = DEFAULT_CHARSET};
    lstrcpynW(f.lfFaceName, name, LF_FACESIZE);
    EnumFontFamiliesExW(dc, &f, (FONTENUMPROCW)found_font, (LPARAM)&found, 0);
    ReleaseDC(NULL, dc);
    return found;
}

static const wchar_t *icon_font(void)
{
    static const wchar_t *name;
    if (!name) name = have_font(L"Segoe Fluent Icons") ? L"Segoe Fluent Icons" : L"Segoe MDL2 Assets";
    return name;
}

static const wchar_t *mono_font(void)
{
    static const wchar_t *name;
    if (!name) name = have_font(L"Cascadia Mono") ? L"Cascadia Mono" : L"Consolas";
    return name;
}

void view_font(ui *u, font_kind k)
{
    static const struct { double size; int weight; } KIND[FONT_COUNT] = {
        [FONT_BODY] = {14, FW_NORMAL}, [FONT_BOLD] = {14, FW_SEMIBOLD}, [FONT_SMALL] = {12.5, FW_NORMAL},
        [FONT_SMALL_BOLD] = {12.5, FW_SEMIBOLD}, [FONT_HEADING] = {15, FW_SEMIBOLD}, [FONT_TITLE] = {25, FW_SEMIBOLD},
        [FONT_KEYCAP] = {12.5, FW_SEMIBOLD}, [FONT_GROUP] = {11, FW_BOLD}, [FONT_MONO] = {13, FW_NORMAL},
        [FONT_SMALL_MONO] = {12, FW_NORMAL}, [FONT_ICON] = {16, FW_NORMAL}, [FONT_BIG_ICON] = {20, FW_NORMAL},
    };
    view *v = u->v;
    if (!v->fonts[k]) {
        LOGFONTW f = {.lfHeight = -(LONG)lround(KIND[k].size * v->scale), .lfWeight = KIND[k].weight,
                      .lfCharSet = DEFAULT_CHARSET, .lfQuality = v->rendering ? ANTIALIASED_QUALITY : CLEARTYPE_QUALITY};
        const wchar_t *name = k == FONT_ICON || k == FONT_BIG_ICON ? icon_font()
                              : k == FONT_MONO || k == FONT_SMALL_MONO ? mono_font() : L"Segoe UI";
        lstrcpynW(f.lfFaceName, name, LF_FACESIZE);
        v->fonts[k] = CreateFontIndirectW(&f);
    }
    SelectObject(u->dc, v->fonts[k]);
}

static void drop_fonts(view *v)
{
    for (int i = 0; i < FONT_COUNT; i++) {
        if (v->fonts[i]) DeleteObject(v->fonts[i]);
        v->fonts[i] = NULL;
    }
}

/* ------------------------------------------------------------------ strings that live as long as a layout */

char *view_room(view *v, size_t len)
{
    if (!v->strings || v->strings->used + len + 1 > v->strings->size) {
        size_t size = len + 1 > 8192 ? len + 1 : 8192;
        string_block *b = malloc(sizeof *b + size);
        if (!b) return NULL;
        *b = (string_block){v->strings, 0, size};
        v->strings = b;
    }
    char *out = (char *)(v->strings + 1) + v->strings->used;
    memset(out, 0, len + 1);
    v->strings->used += len + 1;
    return out;
}

char *view_keep(view *v, const char *s)
{
    size_t len = s ? strlen(s) : 0;
    char *out = s ? view_room(v, len) : NULL;
    if (out) memcpy(out, s, len);
    return out;
}

static void drop_strings(view *v)
{
    while (v->strings) {
        string_block *next = v->strings->next;
        free(v->strings);
        v->strings = next;
    }
}

part *view_add_part(ui *u, int id, part_role role, const char *name, RECT r)
{
    view *v = u->v;
    if (u->paint) return NULL;
    if (v->nparts == v->cap) {
        int cap = v->cap ? v->cap * 2 : 128;
        part *p = realloc(v->parts, sizeof *p * (size_t)cap);
        if (!p) return NULL;
        v->parts = p;
        v->cap = cap;
    }
    part *p = &v->parts[v->nparts++];
    *p = (part){.id = id, .role = role, .zone = u->zone, .r = r, .name = view_keep(v, name)};
    return p;
}

/* ------------------------------------------------------------------ geometry */

static int pts(const view *v, double points) { return (int)lround(points * v->scale); }

static RECT zone_rect(const view *v, int zone)
{
    int side = v->spec.sidebar ? pts(v, SIDEBAR_W) : 0, foot = v->spec.footer && !v->footless ? pts(v, FOOTER_H) : 0;
    switch (zone) {
    case ZONE_SIDEBAR: return (RECT){0, 0, side, v->h};
    case ZONE_FOOTER:  return (RECT){side, v->h - foot, v->w, v->h};
    default:           return (RECT){side, 0, v->w, v->h - foot};
    }
}

static int max_scroll(const view *v)
{
    RECT p = zone_rect(v, ZONE_PAGE);
    int m = v->page_h - (p.bottom - p.top);
    return m > 0 ? m : 0;
}

/* Where a part is in the window now. */
static RECT part_in_window(const view *v, const part *p)
{
    RECT r = p->r;
    if (p->zone == ZONE_PAGE) OffsetRect(&r, 0, -v->scroll);
    return r;
}

/* ------------------------------------------------------------------ laying out and painting */

static void walk_sidebar(ui *u)
{
    view *v = u->v;
    RECT z = zone_rect(v, ZONE_SIDEBAR);
    u->zone = ZONE_SIDEBAR;
    if (u->paint) view_fill(u, z, v->colors.sidebar);
    int pad = pts(v, 10), y = pts(v, 18);
    view_font(u, FONT_HEADING);
    RECT head = {pts(v, 20), y, z.right - pad, y + pts(v, 22)};
    view_label(u, v->spec.sidebar, head, v->colors.text, DT_LEFT);
    y = head.bottom + pts(v, 14);
    if (v->spec.search_id) {
        RECT box = {pad, y, z.right - pad, y + pts(v, 32)};
        view_entry_box(u, v->spec.search_id, "Search", "", box, true);
        y = box.bottom + pts(v, 10);
    }
    for (int i = 0; i < v->ntabs; i++) {
        RECT r = {pad, y, z.right - pad, y + pts(v, 36)};
        bool sel = i == v->selected;
        part *p = view_add_part(u, VIEW_TAB, PART_TAB, v->tabs[i].title, r);
        if (p) {
            p->on = sel;
            p->index = i;
        }
        if (u->paint) {
            bool hot = view_is_hot(u, VIEW_TAB, i);
            if (sel || hot) view_box(u, r, 6, sel ? v->colors.soft : v->colors.control, 0);
            view_focus_ring(u, VIEW_TAB, i, r, 6);
            wchar_t icon[2] = {v->tabs[i].icon[0], 0};
            RECT ir = {r.left + pts(v, 12), r.top, r.left + pts(v, 32), r.bottom};
            view_font(u, FONT_ICON);
            view_wide_label(u, icon, ir, sel ? v->colors.accent : v->colors.dim, DT_CENTER);
            view_font(u, sel ? FONT_BOLD : FONT_BODY);
            RECT tr = {r.left + pts(v, 42), r.top, r.right - pts(v, 6), r.bottom};
            view_label(u, v->tabs[i].title, tr, v->colors.text, DT_LEFT);
        }
        y = r.bottom + pts(v, 2);
    }
}

static void walk_page(ui *u)
{
    view *v = u->v;
    RECT z = zone_rect(v, ZONE_PAGE);
    int margin = pts(v, 28), wide = pts(v, 680), w = z.right - z.left - 2 * margin;
    u->zone = ZONE_PAGE;
    u->x = z.left + margin + (w > wide ? (w - wide) / 2 : 0);
    u->w = w > wide ? wide : w;
    u->y = pts(v, 22);
    u->card = u->rows = 0;
    u->in_card = false;
    v->spec.page(u, v->spec.data);
    if (!u->paint) v->page_h = u->y + pts(v, 24);
}

static void walk_footer(ui *u)
{
    view *v = u->v;
    RECT z = zone_rect(v, ZONE_FOOTER);
    u->zone = ZONE_FOOTER;
    if (u->paint) {
        view_fill(u, z, v->colors.window);
        RECT line = {z.left, z.top, z.right, z.top + (pts(v, 1) > 0 ? pts(v, 1) : 1)};
        view_fill_soft(u, line, v->colors.line);
    }
    u->x = z.left + pts(v, 28);
    u->w = z.right - pts(v, 28);        /* the right edge that buttons are placed from */
    u->y = z.top;
    v->spec.footer(u, v->spec.data);
}

/* A message near the bottom of the page, over whatever is there. */
static void walk_toast(ui *u)
{
    view *v = u->v;
    RECT z = zone_rect(v, ZONE_PAGE);
    wchar_t w[256];
    SIZE size;
    view_font(u, FONT_BODY);
    view_wide(v->toast, w, 256);
    GetTextExtentPoint32W(u->dc, w, lstrlenW(w), &size);
    int wide = size.cx + 2 * pts(v, 18), room = z.right - z.left - 2 * pts(v, 20);
    if (wide > room) wide = room;
    int x = (z.left + z.right - wide) / 2, bottom = z.bottom - pts(v, 16);
    RECT r = {x, bottom - pts(v, 38), x + wide, bottom};
    u->zone = ZONE_FOOTER;              /* it doesn't scroll */
    view_box(u, r, 19, v->colors.text, 0);
    InflateRect(&r, -pts(v, 14), 0);
    view_label(u, v->toast, r, v->colors.window, DT_CENTER);
    view_add_part(u, 0, PART_TEXT, v->toast, r);
}

static void walk(view *v, HDC dc, GpGraphics *g, bool paint)
{
    ui u = {.v = v, .paint = paint, .dc = dc, .g = g};
    SetBkMode(dc, TRANSPARENT);
    if (!paint) {
        v->nparts = 0;
        v->ncards = 0;
        drop_strings(v);
    }
    if (paint) view_fill(&u, (RECT){0, 0, v->w, v->h}, v->colors.window);
    RECT z = zone_rect(v, ZONE_PAGE);
    if (paint) {
        /* parts take u.top off their positions, and skip what is out of sight */
        IntersectClipRect(dc, z.left, z.top, z.right, z.bottom);
        GdipSetClipRectI(g, z.left, z.top, z.right - z.left, z.bottom - z.top, CombineModeReplace);
        u.top = v->scroll;
        u.bottom = v->scroll + z.bottom - z.top;
    }
    walk_page(&u);
    if (paint) {
        SelectClipRgn(dc, NULL);
        GdipResetClip(g);
        u.top = 0;
        u.bottom = v->h;
        int m = max_scroll(v), room = z.bottom - z.top;
        if (m > 0) {
            int len = (int)((double)room * room / v->page_h), bar = pts(v, BAR_W), gap = pts(v, 3);
            if (len < pts(v, 32)) len = pts(v, 32);
            int at = z.top + (int)((double)(room - len) * v->scroll / m);
            v->thumb = (RECT){z.right - bar - gap, at + gap, z.right - gap, at + len - gap};
            view_box(&u, v->thumb, 3, v->bar_drag || v->bar_hot ? v->colors.off : v->colors.control_edge, 0);
        } else {
            SetRectEmpty(&v->thumb);
        }
    }
    if (v->spec.sidebar) walk_sidebar(&u);
    if (v->spec.footer && !v->footless) walk_footer(&u);
    if (v->toast[0]) walk_toast(&u);
}

static canvas *measuring(void)
{
    static canvas c;
    if (!c.dc) canvas_open(&c, 1, 1);
    return &c;
}

/* The entries are real edit controls; they follow their boxes. */
static void place_entries(view *v)
{
    RECT z = zone_rect(v, ZONE_PAGE);
    for (int i = 0; i < v->nentries; i++) v->entries[i].seen = false;
    for (int k = 0; k < v->nparts; k++) {
        const part *p = &v->parts[k];
        if (p->role != PART_ENTRY) continue;
        entry *e = NULL;
        for (int i = 0; i < v->nentries; i++)
            if (v->entries[i].id == p->id) e = &v->entries[i];
        if (!e) {
            if (v->nentries == MAX_ENTRIES) continue;
            e = &v->entries[v->nentries++];
            *e = (entry){.id = p->id};
            view_entry_make(v, e);
        }
        e->seen = true;
        if (GetFocus() != e->wnd) view_entry_set(e, p->value ? p->value : "");
        RECT r = part_in_window(v, p);
        int left = pts(v, 10) + (p->id == v->spec.search_id ? pts(v, 22) : 0), h = pts(v, 20);
        int y = r.top + (r.bottom - r.top - h) / 2;
        bool show = p->zone != ZONE_PAGE || (y >= z.top && y + h <= z.bottom);
        SetWindowPos(e->wnd, NULL, r.left + left, y, r.right - r.left - left - pts(v, 8), h,
                     SWP_NOZORDER | SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    }
    for (int i = 0; i < v->nentries; i++)
        if (!v->entries[i].seen) ShowWindow(v->entries[i].wnd, SW_HIDE);
}

static void lay_out(view *v)
{
    canvas *c = measuring();
    if (!c->dc) return;
    walk(v, c->dc, c->g, false);
    if (v->scroll > max_scroll(v)) v->scroll = max_scroll(v);
    if (v->wnd) place_entries(v);
}

/* Tells a screen reader when the part with the focus has a new state or value. */
static void say_change(view *v)
{
    int i = view_focused(v);
    if (i < 0) return;
    const part *p = &v->parts[i];
    unsigned now = p->on ? 7 : 3;
    for (const char *s = p->value ? p->value : ""; *s; s++) now = now * 31 + (unsigned char)*s;
    if (now == v->said) return;
    v->said = now;
    NotifyWinEvent(p->value ? EVENT_OBJECT_VALUECHANGE : EVENT_OBJECT_STATECHANGE, v->wnd, OBJID_CLIENT, i + 1);
}

void view_refresh(view *v)
{
    /* a page may ask for this while it acts; one layout follows them all */
    if (!v->wnd || v->laying_out) return;
    v->laying_out = true;
    lay_out(v);
    v->laying_out = false;
    say_change(v);
    InvalidateRect(v->wnd, NULL, FALSE);
}

static void on_paint(view *v)
{
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(v->wnd, &ps);
    if (v->paper.w != v->w || v->paper.h != v->h) {
        canvas_close(&v->paper);
        canvas_open(&v->paper, v->w, v->h);
    }
    if (v->paper.dc) {
        walk(v, v->paper.dc, v->paper.g, true);
        GdiFlush();
        BitBlt(dc, 0, 0, v->w, v->h, v->paper.dc, 0, 0, SRCCOPY);
    }
    EndPaint(v->wnd, &ps);
}

/* ------------------------------------------------------------------ focus and use */

static bool can_focus(const part *p) { return p->id && !p->disabled; }

int view_focused(const view *v)
{
    for (int i = 0; i < v->nparts; i++)
        if (can_focus(&v->parts[i]) && v->parts[i].id == v->focus_id && v->parts[i].index == v->focus_index) return i;
    return -1;
}

/* Scrolls just far enough to show it. */
static void bring_into_view(view *v, const part *p)
{
    if (p->zone != ZONE_PAGE) return;
    RECT z = zone_rect(v, ZONE_PAGE);
    int room = z.bottom - z.top, pad = pts(v, 24), old = v->scroll;
    if (p->r.top - pad < v->scroll) v->scroll = p->r.top - pad;
    if (p->r.bottom + pad > v->scroll + room) v->scroll = p->r.bottom + pad - room;
    if (v->scroll > max_scroll(v)) v->scroll = max_scroll(v);
    if (v->scroll < 0) v->scroll = 0;
    if (v->scroll != old) place_entries(v);
}

void view_focus_part(view *v, int i)
{
    if (i < 0 || i >= v->nparts || !can_focus(&v->parts[i])) return;
    const part *p = &v->parts[i];
    v->focus_id = p->id;
    v->focus_index = p->index;
    bring_into_view(v, p);
    HWND to = v->wnd;
    for (int k = 0; k < v->nentries; k++)
        if (p->role == PART_ENTRY && v->entries[k].id == p->id) to = v->entries[k].wnd;
    if (GetFocus() != to) SetFocus(to);
    if (to != v->wnd) SendMessageW(to, EM_SETSEL, 0, -1);
    else NotifyWinEvent(EVENT_OBJECT_FOCUS, v->wnd, OBJID_CLIENT, i + 1);
    InvalidateRect(v->wnd, NULL, FALSE);
}

void view_focus(view *v, int id)
{
    for (int i = 0; i < v->nparts; i++)
        if (v->parts[i].id == id) {
            view_focus_part(v, i);
            return;
        }
}

void view_move_focus(view *v, int step)
{
    if (!v->nparts) return;
    int from = view_focused(v), i = from < 0 ? (step > 0 ? -1 : v->nparts) : from;
    for (int k = 0; k < v->nparts; k++) {
        i = (i + step + v->nparts) % v->nparts;
        const part *p = &v->parts[i];
        /* tabs and segments are one stop: arrows move between them */
        if (!can_focus(p) || ((p->role == PART_TAB || p->role == PART_SEGMENT) && !p->on)) continue;
        break;
    }
    v->keyboard = true;
    view_focus_part(v, i);
}

static void act(view *v, int id, double value)
{
    if (v->spec.act) v->spec.act(v, id, value, v->spec.data);
}

static void choose(view *v, const part *p)
{
    HMENU m = CreatePopupMenu();
    int n = 0, sel = p->selected, id = p->id;
    for (const char *o = p->options; o && *o; o += strlen(o) + 1) {
        wchar_t w[128];
        AppendMenuW(m, MF_STRING, (UINT_PTR)++n, view_wide(o, w, 128));
    }
    if (sel >= 0) CheckMenuRadioItem(m, 1, (UINT)n, (UINT)sel + 1, MF_BYCOMMAND);
    RECT r = part_in_window(v, p);
    MapWindowPoints(v->wnd, NULL, (POINT *)&r, 2);
    TPMPARAMS keep_off = {.cbSize = sizeof keep_off, .rcExclude = r};
    int picked = (int)TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTALIGN | TPM_TOPALIGN | TPM_VERTICAL, r.right, r.bottom,
                                       v->wnd, &keep_off);
    DestroyMenu(m);
    if (picked && picked - 1 != sel) act(v, id, picked - 1);
}

void view_use(view *v, int i)
{
    if (i < 0 || i >= v->nparts) return;
    part p = v->parts[i];           /* acting lays out anew, which frees the original */
    if (!p.id || p.disabled) return;
    switch (p.role) {
    case PART_BUTTON: act(v, p.id, 0); break;
    case PART_SWITCH: case PART_CHECK: act(v, p.id, !p.on); break;
    case PART_TAB: case PART_SEGMENT:
        if (!p.on) act(v, p.id, p.index);
        break;
    case PART_CHOICE: choose(v, &p); break;
    case PART_ENTRY: view_focus_part(v, i); break;
    default: break;
    }
}

/* ------------------------------------------------------------------ sliders */

static double slider_value(const part *p, double at)
{
    at = at < 0 ? 0 : at > 1 ? 1 : at;
    double v = p->logarithmic ? p->lo * pow(p->hi / p->lo, at) : p->lo + (p->hi - p->lo) * at;
    v = round(v / p->step) * p->step;
    return v < p->lo ? p->lo : v > p->hi ? p->hi : v;
}

static void slide_to(view *v, int x)
{
    for (int i = 0; i < v->nparts; i++) {
        part p = v->parts[i];
        if (p.id != v->drag_id) continue;
        int inset = pts(v, SLIDER_THUMB / 2.0);
        double to = slider_value(&p, (double)(x - p.r.left - inset) / (p.r.right - p.r.left - 2 * inset));
        if (to != p.v) act(v, p.id, to);
        return;
    }
}

static bool slider_key(view *v, const part *p, WPARAM key)
{
    double to = p->v, page = (p->hi - p->lo) / 10;
    /* from the value as it is, in whole steps */
    switch (key) {
    case VK_LEFT: case VK_DOWN: to -= p->step; break;
    case VK_RIGHT: case VK_UP: to += p->step; break;
    case VK_PRIOR: to += page; break;
    case VK_NEXT: to -= page; break;
    case VK_HOME: to = p->lo; break;
    case VK_END: to = p->hi; break;
    default: return false;
    }
    to = round(to / p->step) * p->step;
    to = to < p->lo ? p->lo : to > p->hi ? p->hi : to;
    if (to != p->v) act(v, p->id, to);
    return true;
}

/* ------------------------------------------------------------------ mouse and keys */

static int part_at(const view *v, POINT at)
{
    RECT z = zone_rect(v, ZONE_PAGE);
    for (int i = v->nparts - 1; i >= 0; i--) {
        const part *p = &v->parts[i];
        if (!can_focus(p)) continue;
        RECT r = part_in_window(v, p);
        if (PtInRect(&r, at) && (p->zone != ZONE_PAGE || PtInRect(&z, at))) return i;
    }
    return -1;
}

static void scroll_to(view *v, int to)
{
    int m = max_scroll(v);
    to = to < 0 ? 0 : to > m ? m : to;
    if (to == v->scroll) return;
    v->scroll = to;
    place_entries(v);
    InvalidateRect(v->wnd, NULL, FALSE);
}

void view_scroll_top(view *v)
{
    v->scroll = 0;
    if (v->wnd) place_entries(v);
}

static void on_move(view *v, POINT at)
{
    if (v->drag_id) {
        slide_to(v, at.x);
        return;
    }
    if (v->bar_drag) {
        RECT z = zone_rect(v, ZONE_PAGE);
        int room = z.bottom - z.top - (v->thumb.bottom - v->thumb.top);
        if (room > 0) scroll_to(v, v->bar_from + (int)((double)(at.y - v->bar_y) * max_scroll(v) / room));
        return;
    }
    int i = part_at(v, at);
    int id = i < 0 ? 0 : v->parts[i].id, index = i < 0 ? 0 : v->parts[i].index;
    RECT bar = v->thumb;
    InflateRect(&bar, pts(v, 4), 0);
    bool on_bar = !IsRectEmpty(&v->thumb) && PtInRect(&bar, at);
    if (id == v->hot_id && index == v->hot_index && on_bar == v->bar_hot) return;
    v->hot_id = id;
    v->hot_index = index;
    v->bar_hot = on_bar;
    TRACKMOUSEEVENT t = {sizeof t, TME_LEAVE, v->wnd, 0};
    TrackMouseEvent(&t);
    InvalidateRect(v->wnd, NULL, FALSE);
}

static void on_press(view *v, POINT at)
{
    int i = part_at(v, at);
    v->keyboard = false;
    if (GetFocus() != v->wnd) SetFocus(v->wnd);
    if (v->bar_hot) {
        v->bar_drag = true;
        v->bar_y = at.y;
        v->bar_from = v->scroll;
        SetCapture(v->wnd);
        return;
    }
    v->press_id = i < 0 ? 0 : v->parts[i].id;
    v->press_index = i < 0 ? 0 : v->parts[i].index;
    if (i < 0) return;
    v->focus_id = v->press_id;
    v->focus_index = v->press_index;
    SetCapture(v->wnd);
    if (v->parts[i].role == PART_SLIDER) {
        v->drag_id = v->press_id;
        slide_to(v, at.x);
    }
    InvalidateRect(v->wnd, NULL, FALSE);
}

static void on_release(view *v, POINT at)
{
    int id = v->press_id, index = v->press_index;
    bool used = id && !v->drag_id && !v->bar_drag;
    v->press_id = 0;
    v->drag_id = 0;
    v->bar_drag = false;
    if (GetCapture() == v->wnd) ReleaseCapture();
    InvalidateRect(v->wnd, NULL, FALSE);
    int i = part_at(v, at);
    if (used && i >= 0 && v->parts[i].id == id && v->parts[i].index == index) view_use(v, i);
}

/* Arrows between the tabs of the sidebar, or the segments of one control. */
static bool step_among(view *v, const part *p, int by)
{
    int count = 0;
    for (int i = 0; i < v->nparts; i++) count += v->parts[i].id == p->id;
    int to = p->index + by;
    if (to < 0 || to >= count) return true;
    int id = p->id;
    v->focus_index = to;
    act(v, id, to);
    return true;
}

bool view_key(view *v, WPARAM key)
{
    bool ctrl = GetKeyState(VK_CONTROL) < 0, shift = GetKeyState(VK_SHIFT) < 0;
    RECT z = zone_rect(v, ZONE_PAGE);
    int room = z.bottom - z.top, i = view_focused(v);
    if (key == VK_TAB && !ctrl) {
        view_move_focus(v, shift ? -1 : 1);
        return true;
    }
    if (ctrl && key == 'F' && v->spec.search_id) {
        view_focus(v, v->spec.search_id);
        return true;
    }
    if (ctrl && key == 'W') {
        PostMessageW(v->wnd, WM_CLOSE, 0, 0);
        return true;
    }
    if (GetFocus() != v->wnd) return false;     /* the rest belongs to the entry with the focus */
    if (i >= 0) {
        part p = v->parts[i];
        if (key == VK_SPACE || key == VK_RETURN) {
            view_use(v, i);
            return true;
        }
        v->keyboard = true;
        if (p.role == PART_SLIDER && slider_key(v, &p, key)) return true;
        if (p.role == PART_TAB && (key == VK_UP || key == VK_DOWN)) return step_among(v, &p, key == VK_UP ? -1 : 1);
        if (p.role == PART_SEGMENT && (key == VK_LEFT || key == VK_RIGHT))
            return step_among(v, &p, key == VK_LEFT ? -1 : 1);
        if (p.role == PART_CHOICE && key == VK_DOWN) {
            view_use(v, i);
            return true;
        }
    }
    switch (key) {
    case VK_UP: scroll_to(v, v->scroll - pts(v, 48)); return true;
    case VK_DOWN: scroll_to(v, v->scroll + pts(v, 48)); return true;
    case VK_PRIOR: scroll_to(v, v->scroll - room * 9 / 10); return true;
    case VK_NEXT: scroll_to(v, v->scroll + room * 9 / 10); return true;
    case VK_HOME: scroll_to(v, 0); return true;
    case VK_END: scroll_to(v, max_scroll(v)); return true;
    }
    return false;
}

/* ------------------------------------------------------------------ the window */

static void size_for(const view *v, double scale, int *w, int *h)
{
    RECT r = {0, 0, (LONG)lround(v->spec.width * scale), (LONG)lround(v->spec.height * scale)};
    AdjustWindowRectExForDpi(&r, v->style, FALSE, 0, (UINT)lround(scale * 96));
    *w = r.right - r.left;
    *h = r.bottom - r.top;
}

static void on_closed(view *v)
{
    for (int i = 0; i < v->nentries; i++) v->entries[i].wnd = NULL;
    v->nentries = 0;
    access_forget(v);
    canvas_close(&v->paper);
    v->wnd = NULL;
    if (v->spec.closed) v->spec.closed(v, v->spec.data);
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    view *v = (view *)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_NCCREATE) {
        v = ((CREATESTRUCTW *)l)->lpCreateParams;
        v->wnd = h;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)v);
    }
    if (!v) return DefWindowProcW(h, m, w, l);
    POINT at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_PAINT: on_paint(v); return 0;
    case WM_ERASEBKGND: return 1;
    case WM_SIZE:
        if (w == SIZE_MINIMIZED) return 0;
        v->w = LOWORD(l);
        v->h = HIWORD(l);
        view_refresh(v);
        return 0;
    case WM_GETMINMAXINFO: {
        MINMAXINFO *mm = (MINMAXINFO *)l;
        RECT r = {0, 0, pts(v, 620), pts(v, 420)};
        AdjustWindowRectExForDpi(&r, v->style, FALSE, 0, (UINT)lround(v->scale * 96));
        if (v->spec.resizable) mm->ptMinTrackSize = (POINT){r.right - r.left, r.bottom - r.top};
        return 0;
    }
    case WM_DPICHANGED: {
        const RECT *r = (const RECT *)l;
        v->scale = LOWORD(w) / 96.0;
        drop_fonts(v);
        view_entry_fonts(v);
        SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
        view_refresh(v);
        return 0;
    }
    case WM_MOUSEMOVE: on_move(v, at); return 0;
    case WM_MOUSELEAVE:
        v->hot_id = 0;
        v->bar_hot = false;
        InvalidateRect(h, NULL, FALSE);
        return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: on_press(v, at); return 0;
    case WM_LBUTTONUP: on_release(v, at); return 0;
    case WM_CAPTURECHANGED:
        v->press_id = v->drag_id = 0;
        v->bar_drag = false;
        return 0;
    case WM_MOUSEWHEEL:
        v->wheel += GET_WHEEL_DELTA_WPARAM(w) * WHEEL_STEP * v->scale / WHEEL_DELTA;
        scroll_to(v, v->scroll - (int)v->wheel);
        v->wheel -= (int)v->wheel;
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(l) == HTCLIENT && (HWND)w == h) {
            SetCursor(LoadCursorW(NULL, (LPCWSTR)IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_KEYDOWN:
        if (view_key(v, w)) return 0;
        break;
    case WM_SETFOCUS: case WM_KILLFOCUS: InvalidateRect(h, NULL, FALSE); return 0;
    case WM_ACTIVATE:
        act(v, VIEW_ACTIVE, LOWORD(w) != WA_INACTIVE);
        break;
    case WM_COMMAND: view_entry_changed(v, HIWORD(w), (HWND)l); return 0;
    case WM_CTLCOLOREDIT: {
        /* the box around it is painted; blend that colour for the control */
        uint32_t back = v->entry_back;
        SetTextColor((HDC)w, view_colorref(v->colors.text));
        SetBkColor((HDC)w, view_colorref(back));
        if (!v->entry_brush) v->entry_brush = CreateSolidBrush(view_colorref(back));
        return (LRESULT)v->entry_brush;
    }
    case WM_TIMER:
        if (w == TIMER_TOAST) {
            KillTimer(h, TIMER_TOAST);
            v->toast[0] = 0;
            view_refresh(v);
        }
        return 0;
    case VIEW_WM_USE: view_use(v, (int)w); return 0;
    case WM_GETOBJECT:
        if ((LONG)l == OBJID_CLIENT) return access_object(v, h, w);
        break;
    case WM_DESTROY: on_closed(v); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

view *view_new(const view_spec *spec)
{
    view *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    v->spec = *spec;
    v->scale = 1;
    v->style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN |
               (spec->resizable ? WS_THICKFRAME | WS_MAXIMIZEBOX : 0);
    for (int i = 0; i < (int)(sizeof views / sizeof views[0]); i++)
        if (!views[i]) {
            views[i] = v;
            break;
        }
    return v;
}

void view_free(view *v)
{
    if (!v) return;
    if (v->wnd) DestroyWindow(v->wnd);
    for (int i = 0; i < (int)(sizeof views / sizeof views[0]); i++)
        if (views[i] == v) views[i] = NULL;
    drop_fonts(v);
    drop_strings(v);
    if (v->entry_brush) DeleteObject(v->entry_brush);
    canvas_close(&v->paper);
    free(v->parts);
    free(v);
}

HWND view_window(const view *v) { return v ? v->wnd : NULL; }
bool view_active(const view *v) { return v && v->wnd && GetForegroundWindow() == v->wnd; }
const char *view_title(const view *v) { return v->spec.title; }

static void make_window(view *v)
{
    static const wchar_t CLASS[] = L"i3-mouse window";
    HINSTANCE inst = GetModuleHandleW(NULL);
    WNDCLASSEXW wc = {.cbSize = sizeof wc, .style = CS_DBLCLKS, .lpfnWndProc = proc, .hInstance = inst, .lpszClassName = CLASS,
                      .hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)),
                      .hIconSm = LoadImageW(inst, MAKEINTRESOURCEW(1), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                            GetSystemMetrics(SM_CYSMICON), 0)};
    RegisterClassExW(&wc);          /* fails when it is there already, which is fine */

    /* the middle of the display with the pointer, no larger than its work area */
    POINT at;
    GetCursorPos(&at);
    HMONITOR mon = MonitorFromPoint(at, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi = {.cbSize = sizeof mi};
    GetMonitorInfoW(mon, &mi);
    UINT dx = 96, dy = 96;
    view_monitor_dpi(mon, &dx, &dy);
    v->scale = dx / 96.0;
    int w, h, room_w = mi.rcWork.right - mi.rcWork.left, room_h = mi.rcWork.bottom - mi.rcWork.top;
    size_for(v, v->scale, &w, &h);
    if (w > room_w) w = room_w;
    if (h > room_h) h = room_h;
    wchar_t title[128];
    drop_fonts(v);
    take_theme(v);
    CreateWindowExW(0, CLASS, view_wide(v->spec.title, title, 128), v->style, mi.rcWork.left + (room_w - w) / 2,
                    mi.rcWork.top + (room_h - h) / 2, w, h, NULL, NULL, inst, v);
    take_theme(v);
}

void view_show(view *v)
{
    if (!v->wnd) make_window(v);
    if (!v->wnd) return;
    if (IsIconic(v->wnd)) ShowWindow(v->wnd, SW_RESTORE);
    ShowWindow(v->wnd, SW_SHOW);
    view_refresh(v);
    SetForegroundWindow(v->wnd);
}

void view_tabs(view *v, const view_tab *tabs, int n, int selected)
{
    v->ntabs = n < MAX_TABS ? n : MAX_TABS;
    memcpy(v->tabs, tabs, sizeof *tabs * (size_t)v->ntabs);
    v->selected = selected;
}

void view_footer(view *v, bool shown) { v->footless = !shown; }

void view_toast(view *v, const char *text)
{
    snprintf(v->toast, sizeof v->toast, "%s", text);
    if (!v->wnd) return;
    SetTimer(v->wnd, TIMER_TOAST, TOAST_MS, NULL);
    view_refresh(v);
}

void view_theme_changed(void)
{
    for (int i = 0; i < (int)(sizeof views / sizeof views[0]); i++)
        if (views[i]) {
            take_theme(views[i]);
            view_refresh(views[i]);
        }
}

int view_parts(const view *v, const part **parts)
{
    *parts = v->parts;
    return v->nparts;
}

bool view_part_rect(const view *v, int i, RECT *screen)
{
    if (i < 0 || i >= v->nparts || !v->wnd) return false;
    RECT z = zone_rect(v, v->parts[i].zone), r = part_in_window(v, &v->parts[i]);
    bool seen = IntersectRect(screen, &r, &z);
    if (!seen) *screen = r;
    MapWindowPoints(v->wnd, NULL, (POINT *)screen, 2);
    return seen;
}

bool view_render(view *v, double scale, bool dark, const char *path)
{
    canvas c;
    v->rendering = true;
    v->scale = scale;
    v->dark = dark;
    v->colors = dark ? DARK : LIGHT;
    v->w = (int)lround(v->spec.width * scale);
    v->h = (int)lround(v->spec.height * scale);
    drop_fonts(v);
    if (!canvas_open(&c, v->w, v->h)) return false;
    lay_out(v);
    walk(v, c.dc, c.g, true);
    GdiFlush();
    /* GDI text clears the alpha of the pixels it touches; the window is opaque */
    for (int i = 0; i < c.w * c.h; i++) c.bits[i] |= 0xff000000u;
    wchar_t w[MAX_PATH * 2];
    bool ok = canvas_save_png(&c, view_wide(path, w, MAX_PATH * 2));
    canvas_close(&c);
    drop_fonts(v);
    return ok;
}
