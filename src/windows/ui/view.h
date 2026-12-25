/* The windows of the Windows app are drawn, not made of standard controls: a
 * sidebar, a page that scrolls and a footer, in the look of the other two apps.
 *
 * A page is a function that names its parts from top to bottom. It is called
 * once to lay them out and again to paint them, and must name the same parts
 * both times; text comes from the model, so a change is a new layout, never an
 * edit of a widget. The parts it names are also what Tab moves through, what a
 * screen reader hears (access.c), and what --render-ui paints without a window.
 *
 * Sizes are in points here (1/96 inch); text is UTF-8. "markup" may hold <b>,
 * <tt>, &lt; &gt; &amp; and line breaks. */
#ifndef I3M_UI_VIEW_H
#define I3M_UI_VIEW_H

#include "../draw.h"

typedef struct view view;
typedef struct ui ui;          /* a walk through a page, given to its function */

typedef void (*page_fn)(ui *u, void *data);
/* Something was used: a button (value 0), a switch (its new state), a slider
 * (its new value), a choice (the index chosen), an entry (0 while typing, 1
 * when done: Enter, or the focus left it), a tab (id is VIEW_TAB, value its index). */
typedef void (*act_fn)(view *v, int id, double value, void *data);
#define VIEW_TAB (-1)
#define VIEW_ACTIVE (-2)       /* the window came to the front (value 1), or another one did (0) */

typedef struct {
    const wchar_t *icon;       /* a character of Segoe Fluent Icons / MDL2 Assets */
    const char    *title;
} view_tab;

typedef struct {
    const char *title;         /* of the window */
    int         width, height; /* the page and sidebar, without the frame */
    bool        resizable;
    const char *sidebar;       /* the heading above the tabs; NULL: no sidebar */
    int         search_id;     /* an entry under that heading; 0: none */
    page_fn     page, footer;  /* footer may be NULL */
    act_fn      act;
    void      (*closed)(view *v, void *data);
    void       *data;
} view_spec;

view *view_new(const view_spec *spec);           /* no window yet: view_show makes it */
void  view_free(view *v);
void  view_show(view *v);                        /* opens it, or brings it to the front */
HWND  view_window(const view *v);                /* NULL while it isn't open */
bool  view_active(const view *v);
void  view_tabs(view *v, const view_tab *tabs, int n, int selected);
void  view_refresh(view *v);                     /* what it shows changed */
void  view_scroll_top(view *v);
void  view_footer(view *v, bool shown);          /* it is, unless a page has nothing for it */
void  view_toast(view *v, const char *text);     /* a line over the page for a few seconds */
void  view_entry_text(view *v, int id, char *out, int len);
void  view_focus(view *v, int id);
/* Paints it into a PNG file at `scale` pixels per point, light or dark. */
bool  view_render(view *v, double scale, bool dark, const char *path);

wchar_t *view_wide(const char *s, wchar_t *buf, int len);   /* UTF-16 for Windows, cut to fit */

bool  view_dark_mode(void);                      /* apps are dark in Windows' settings */
void  view_theme_changed(void);                  /* that, or the contrast theme, changed */

/* ---- the parts of a page ---- */

void ui_gap(ui *u, double points);
void ui_title(ui *u, const wchar_t *icon, const char *text);      /* the page's name */
void ui_heading(ui *u, const char *text);                         /* above a group */
void ui_text(ui *u, const char *markup);
void ui_note(ui *u, const char *markup);                          /* small and dim */
void ui_centered(ui *u, const char *text, int size, bool dim);    /* size 0 small, 1 body, 2 title */
void ui_code(ui *u, const char *text);
void ui_callout(ui *u, bool warning, const char *title, const char *markup);   /* title may be NULL */
void ui_custom(ui *u, double height, const char *name, void (*paint)(GpGraphics *g, double x, double y, double w,
                                                                     double h, double scale));
/* Everything between these two sits on a card. Rows in it are set apart by lines. */
void ui_card(ui *u);
void ui_card_end(ui *u);

/* Rows: a title, an optional line under it (NULL: none), and a control. */
void ui_status(ui *u, uint32_t dot, const char *title, const char *sub);
void ui_line(ui *u, const char *title, const char *sub);
void ui_switch(ui *u, int id, const char *title, const char *sub, bool on);
void ui_slider(ui *u, int id, const char *title, const char *sub, double value, double lo, double hi, double step,
               const char *unit, bool logarithmic);
void ui_choice(ui *u, int id, const char *title, const char *sub, const char *const *options, int n, int selected);
void ui_color(ui *u, int id, const char *title, uint32_t rgba);
void ui_entry(ui *u, int id, const char *title, const char *sub, const char *text, double width);
void ui_row_button(ui *u, int id, const char *title, const char *sub, const char *label);
/* keys: "Win+M", or several with spaces between, "H J K L". id 0: not to be clicked. */
void ui_chord(ui *u, int id, const char *title, const char *sub, const char *keys, bool recording);
void ui_keys(ui *u, const char *keys, const char *markup);        /* keys in a column, then what they do */
void ui_step(ui *u, int number, const char *title, const char *keys, const char *markup);
void ui_ref(ui *u, const char *name, const char *markup);         /* name in monospace, what it means under it */
void ui_glyph_row(ui *u, draw_glyph_kind glyph, const char *title, const char *text);
void ui_group(ui *u, const char *text);                           /* small capitals inside a card */

typedef struct { int id; const char *label; bool primary, disabled; } ui_button;
void ui_buttons(ui *u, const ui_button *b, int n);
void ui_buttons_centered(ui *u, const ui_button *b, int n);
void ui_check(ui *u, int id, const char *label, bool on, bool centered);
void ui_segments(ui *u, int id, const char *const *labels, int n, int selected);

/* In a footer: buttons from the right, a check box from the left. */
void ui_footer_button(ui *u, int id, const char *label, bool primary);
void ui_footer_check(ui *u, int id, const char *label, bool on);

/* ---- for access.c ---- */

typedef enum {
    PART_TEXT, PART_HEADING, PART_IMAGE, PART_BUTTON, PART_SWITCH, PART_CHECK, PART_SLIDER, PART_CHOICE, PART_ENTRY,
    PART_TAB, PART_SEGMENT
} part_role;

typedef struct {
    int       id;              /* 0: only text */
    part_role role;
    int       zone;            /* the sidebar, the page or the footer */
    RECT      r;               /* pixels; in the page, from the top of the page */
    char     *name, *value;    /* value may be NULL */
    bool      on, disabled;
    int       index;           /* of a tab or segment */
    double    v, lo, hi, step; /* of a slider */
    bool      logarithmic;
    char     *options;         /* of a choice: strings one after another, then an empty one */
    int       selected;
} part;

int         view_parts(const view *v, const part **parts);
int         view_focused(const view *v);                  /* index into parts, or -1 */
bool        view_part_rect(const view *v, int i, RECT *screen);   /* false when scrolled out of view */
void        view_use(view *v, int i);                     /* as if clicked */
void        view_focus_part(view *v, int i);
const char *view_title(const view *v);
LRESULT     access_object(view *v, HWND w, WPARAM wp);    /* answers WM_GETOBJECT */
void        access_forget(view *v);                       /* the window is gone */

#endif
