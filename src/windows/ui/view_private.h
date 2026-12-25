/* What view.c (the window) and parts.c (the parts of a page) share. */
#ifndef I3M_UI_VIEW_PRIVATE_H
#define I3M_UI_VIEW_PRIVATE_H

#include "view.h"

#define MAX_TABS     12
#define MAX_ENTRIES  4
#define MAX_CARDS    48
#define SLIDER_THUMB 18         /* points across */
#define VIEW_WM_USE  (WM_APP + 6)   /* wParam: the part to use, for a screen reader */

enum { ZONE_SIDEBAR, ZONE_PAGE, ZONE_FOOTER };

typedef enum {
    FONT_BODY, FONT_BOLD, FONT_SMALL, FONT_SMALL_BOLD, FONT_HEADING, FONT_TITLE, FONT_KEYCAP, FONT_GROUP, FONT_MONO,
    FONT_SMALL_MONO, FONT_ICON, FONT_BIG_ICON, FONT_COUNT
} font_kind;

/* 0xRRGGBBAA. */
typedef struct {
    uint32_t window, sidebar, card, edge, line, text, dim, accent, on_accent, soft, control, control_hot, control_edge,
             off, code, warn, warn_soft, good, bad;
} palette;

typedef struct { int id; HWND wnd; bool seen, setting; } entry;

typedef struct string_block { struct string_block *next; size_t used, size; } string_block;

struct view {
    view_spec spec;
    HWND      wnd;
    DWORD     style;
    double    scale;
    int       w, h;                 /* the client area, pixels */
    bool      dark, rendering, laying_out, footless;
    palette   colors;
    HFONT     fonts[FONT_COUNT];
    canvas    paper;                /* what WM_PAINT copies to the window */

    view_tab  tabs[MAX_TABS];
    int       ntabs, selected;

    part     *parts;                /* of the last layout */
    int       nparts, cap;
    RECT      cards[MAX_CARDS];
    int       ncards;
    string_block *strings;
    int       page_h, scroll;
    RECT      thumb;

    entry     entries[MAX_ENTRIES];
    int       nentries;
    HBRUSH    entry_brush;
    uint32_t  entry_back;           /* behind the text of entries */

    int       hot_id, hot_index, press_id, press_index, focus_id, focus_index;
    int       drag_id;              /* the slider being dragged */
    bool      keyboard;             /* the focus shows once the keyboard moved it */
    bool      bar_hot, bar_drag;
    int       bar_y, bar_from;
    double    wheel;
    char      toast[256];
    void     *access;
    unsigned  said;                 /* the state of the part with the focus that a screen reader knows */
};

struct ui {
    view       *v;
    bool        paint;
    HDC         dc;
    GpGraphics *g;
    int         zone;
    int         x, w, y;            /* the column parts go into; y moves down */
    int         top, bottom;        /* the stretch of the page that is visible */
    int         card, rows;         /* cards so far; rows in this one */
    bool        in_card;
    int         card_x, card_w;     /* the column outside the card */
};

/* ---- view.c ---- */
void     view_font(ui *u, font_kind k);          /* selects it */
char    *view_room(view *v, size_t len);         /* len + 1 zero bytes that live until the next layout */
char    *view_keep(view *v, const char *s);      /* a copy in such a place; NULL stays NULL */
part    *view_add_part(ui *u, int id, part_role role, const char *name, RECT r);   /* NULL while painting */
void     view_move_focus(view *v, int step);
bool     view_key(view *v, WPARAM key);          /* true when it was used */

/* ---- parts.c ---- */
COLORREF view_colorref(uint32_t rgba);
void     view_monitor_dpi(HMONITOR m, UINT *x, UINT *y);
bool     view_is_hot(const ui *u, int id, int index);
void     view_fill(ui *u, RECT r, uint32_t rgba);         /* opaque */
void     view_fill_soft(ui *u, RECT r, uint32_t rgba);    /* with its alpha */
void     view_box(ui *u, RECT r, double radius, uint32_t fill, uint32_t edge);
void     view_focus_ring(ui *u, int id, int index, RECT r, double radius);
/* One line in the font selected, centred up and down; align is a DT_ flag. */
void     view_label(ui *u, const char *s, RECT r, uint32_t color, UINT align);
void     view_wide_label(ui *u, const wchar_t *s, RECT r, uint32_t color, UINT align);
void     view_entry_box(ui *u, int id, const char *name, const char *text, RECT r, bool search);
void     view_entry_make(view *v, entry *e);
void     view_entry_set(entry *e, const char *text);
void     view_entry_fonts(view *v);
void     view_entry_changed(view *v, int code, HWND wnd);

#endif
