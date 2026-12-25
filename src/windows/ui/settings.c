/* The Settings window: a sidebar of panes, each a page that reads the model and
 * writes through it. The twin of src/linux/ui/settings*.c, with the same panes,
 * ranges and words where the systems are alike. */
#include "ui.h"

#include <commctrl.h>
#include <commdlg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../linux/describe.h"

/* What was used: a setting is SET + its model_setting; the rest by name. */
enum {
    PAUSE = 1, TOGGLE_CHORD, HINT_CHORD, IDLE, HINT_THEN, LOGIN, TRAY, SHEET, INSTALL, ELEVATE, DISMISS, RESTORE,
    OPACITY, MODES, OPEN_CONFIG, SHOW_CONFIG, RELOAD, CUSTOMIZING, APP_NAME, VIEWER, COPY_REPORT, OPEN_LOG, RESET,
    HELP, WELCOME, CHECK, UPDATE, AUTO_CHECK,
    SET = 100, REMOVE = 200, ADD = 300,
};

static view *me;
static settings_pane pane;
static char refusal[2][200];            /* why the last recorded chord was refused, per shortcut */
static char mode_shown[32] = "normal";  /* in the Keys pane */
static app_open open_now[24];
static int nopen;
static char app_message[160];

static const view_tab TABS[PANE_COUNT] = {
    [PANE_GENERAL] = {L"\xE713", "General"}, [PANE_MOVEMENT] = {L"\xE962", "Movement"},
    [PANE_SCROLLING] = {L"\xE8CB", "Scrolling"}, [PANE_HINTS] = {L"\xE8D2", "Hints"},
    [PANE_APPEARANCE] = {L"\xE771", "Appearance"}, [PANE_KEYS] = {L"\xE765", "Keys"},
    [PANE_APPS] = {L"\xE71D", "Apps"}, [PANE_ADVANCED] = {L"\xE90F", "Advanced"}, [PANE_ABOUT] = {L"\xE946", "About"},
};

/* ------------------------------------------------------------------ parts of several panes */

static void number(ui *u, model_setting s, const char *title, const char *sub, double lo, double hi, double step,
                   const char *unit, bool logarithmic)
{
    ui_slider(u, SET + (int)s, title, sub, model_number(s), lo, hi, step, unit, logarithmic);
}

static void flag(ui *u, model_setting s, const char *title, const char *sub)
{
    ui_switch(u, SET + (int)s, title, sub, model_flag(s));
}

static const unsigned MODIFIERS[] = {MOD_SHIFT, MOD_CTRL, MOD_ALT, MOD_SUPER, 0};

static void modifier(ui *u, model_setting s, const char *title)
{
    const char *names[6];
    int n = 0, selected = -1;
    for (; n < 5; n++) {
        names[n] = model_modifier_name(MODIFIERS[n]);
        if (model_modifier(s) == MODIFIERS[n]) selected = n;
    }
    static char several[32];            /* the file may name two at once */
    if (selected < 0) {
        snprintf(several, sizeof several, "%s", model_modifier_name(model_modifier(s)));
        names[selected = n++] = several;
    }
    /* model_modifier_name lends out four places; keep the five names apart */
    static const char *const WORDS[] = {"Shift", "Ctrl", "Alt", "Win", "None"};
    for (int i = 0; i < 5; i++) names[i] = WORDS[i];
    ui_choice(u, SET + (int)s, title, NULL, names, n, selected);
}

static void color(ui *u, model_setting s, const char *title) { ui_color(u, SET + (int)s, title, model_color(s)); }

static void errors(ui *u)
{
    char text[800];
    if (model_write_error()[0]) {
        ui_callout(u, true, "That change was not saved", model_write_error());
        ui_buttons(u, &(ui_button){DISMISS, "Dismiss", false, false}, 1);
    }
    if (app_config_error()[0] && pane != PANE_ABOUT) {
        snprintf(text, sizeof text, "%s\ni3-mouse keeps the settings that last loaded until it is fixed.",
                 app_config_error());
        ui_callout(u, true, "Your config file has an error", text);
    }
}

/* ------------------------------------------------------------------ General */

static void chord_row(ui *u, int id, const char *title, const char *variable, const char *mode)
{
    char chord[64];
    bool editable = model_can_edit_shortcut(variable);
    const char *no = refusal[id - TOGGLE_CHORD];
    if (!model_activation(mode, chord, sizeof chord)) snprintf(chord, sizeof chord, "NotÂ set");
    ui_chord(u, editable ? id : 0, title, no[0] ? no : editable ? NULL : "Set in your config file", chord,
             model_recording(me, id));
}

/* Seconds without a key before a mode ends: the usual choices, and the config's
 * own value when it is none of them. */
static int idle_choices(double *secs)
{
    static const double USUAL[] = {0, 10, 30, 60, 300};
    double now = model_number(SETTING_IDLE_TIMEOUT);
    int n = 0;
    bool have = false;
    for (int i = 0; i < 5; i++) {
        if (!have && now < USUAL[i]) secs[n++] = now;
        have |= now <= USUAL[i];
        secs[n++] = USUAL[i];
    }
    if (!have) secs[n++] = now;
    return n;
}

static void idle_row(ui *u)
{
    double secs[6];
    char text[6][32];
    const char *names[6];
    int n = idle_choices(secs), selected = -1;
    for (int i = 0; i < n; i++) {
        double s = secs[i];
        if (s == 0) snprintf(text[i], sizeof text[i], "Never");
        else if (s == 60) snprintf(text[i], sizeof text[i], "After 1 minute");
        else if (s >= 120 && fmod(s, 60) == 0) snprintf(text[i], sizeof text[i], "After %g minutes", s / 60);
        else snprintf(text[i], sizeof text[i], "After %g seconds", s);
        names[i] = text[i];
        if (s == model_number(SETTING_IDLE_TIMEOUT)) selected = i;
    }
    ui_choice(u, IDLE, "Leave mouse mode when idle", NULL, names, n, selected);
}

static const char *const THEN_MODES[] = {"normal", "default"};

static void then_row(ui *u)
{
    const char *now = model_text(SETTING_HINT_THEN);
    const char *names[3] = {"Stay in mouse mode", "Back to typing", NULL};
    char title[48], other[64];
    int n = 2, selected = !strcmp(now, "normal") ? 0 : !strcmp(now, "default") ? 1 : 2;
    if (selected == 2) {
        describe_mode_title(now, title, sizeof title);
        snprintf(other, sizeof other, "Go to %s", title);
        names[n++] = other;
    }
    ui_choice(u, HINT_THEN, "After choosing a hint", NULL, names, n, selected);
}

static void general(ui *u)
{
    const char *text, *detail;
    model_status_kind kind = model_status(&text, &detail);
    static const uint32_t DOT[] = {[MODEL_READY] = 0x3fb371ff, [MODEL_PAUSED] = 0x8a949cff,
                                   [MODEL_ATTENTION] = 0xe3a84aff, [MODEL_PROBLEM] = 0xe05a50ff};
    ui_heading(u, "Status");
    ui_card(u);
    ui_status(u, DOT[kind], text, detail);
    if (app_blocked_by()[0])
        ui_row_button(u, ELEVATE, "Use i3-mouse there too", "Restarts it with administrator rights, until you quit it.",
                      "Restart as administrator");
    ui_switch(u, PAUSE, "Pause i3-mouse", "While paused, every key goes to the apps.", app_paused());
    ui_card_end(u);

    ui_heading(u, "Shortcuts");
    ui_card(u);
    chord_row(u, TOGGLE_CHORD, "Mouse mode", "$toggle", "normal");
    chord_row(u, HINT_CHORD, "Hint mode", "$hints", "hint");
    ui_card_end(u);

    ui_heading(u, "Behaviour");
    ui_card(u);
    then_row(u);
    flag(u, SETTING_HINT_CLICK, "Click where the hint lands", NULL);
    idle_row(u);
    ui_card_end(u);

    const model_prefs *p = model_preferences();
    ui_heading(u, "App");
    ui_card(u);
    if (!install_done())
        ui_row_button(u, INSTALL, "Install i3-mouse",
                      "This copy runs from where you saved it. Installing puts it in your Programs folder and the Start "
                      "menu, and the i3-mouse command in new terminals. No administrator rights needed.",
                      "Install");
    ui_switch(u, LOGIN, "Open at login",
              model_login_blocked() ? "It is turned off in Windows' Settings › Apps › Startup, where only you can turn "
                                      "it on again."
                                    : NULL,
              model_open_at_login());
    ui_switch(u, TRAY, "Show tray icon", "When hidden, open i3-mouse again from the Start menu to get here.", p->show_tray);
    ui_switch(u, SHEET, "Show keys when a mode starts", "The keys of the mode appear in a corner of the screen.",
              p->cheat_sheet_on_enter);
    ui_card_end(u);
}

/* ------------------------------------------------------------------ Movement, Scrolling, Hints, Appearance */

static void movement(ui *u)
{
    ui_card(u);
    number(u, SETTING_SPEED, "Speed",
           model_number(SETTING_SPEED) > model_number(SETTING_MAX_SPEED) ? "Above the top speed, so the top speed applies."
                                                                         : "How fast the pointer starts moving.",
           50, 1500, 10, " pt/s", true);
    number(u, SETTING_MAX_SPEED, "Top speed", "The fastest it gets while a key is held.", 200, 6000, 50, " pt/s", true);
    number(u, SETTING_ACCELERATION, "Acceleration", "How quickly it gets from speed to top speed.", 0, 10000, 100, " pt/s²",
           false);
    number(u, SETTING_STEP, "Tap step", "A quick tap always moves at least this far.", 1, 100, 1, " pt", false);
    ui_card_end(u);

    ui_heading(u, "Speed keys");
    ui_card(u);
    modifier(u, SETTING_FAST_MODIFIER, "Hold for faster");
    number(u, SETTING_FAST_MULTIPLIER, "Faster by", NULL, 1, 10, 0.5, "×", false);
    modifier(u, SETTING_SLOW_MODIFIER, "Hold for slower");
    number(u, SETTING_SLOW_MULTIPLIER, "Slower by", NULL, 0.05, 1, 0.05, "×", false);
    ui_card_end(u);
    ui_note(u, "Hold one of these with the move keys. On a Corne with home-row mods, F is Shift and D is Alt.");
}

static void scrolling(ui *u)
{
    ui_card(u);
    number(u, SETTING_SCROLL_SPEED, "Speed", "How fast the page moves when a scroll key goes down.", 100, 4000, 50, " pt/s",
           true);
    number(u, SETTING_SCROLL_MAX_SPEED, "Top speed", NULL, 500, 10000, 100, " pt/s", true);
    number(u, SETTING_SCROLL_ACCELERATION, "Acceleration", NULL, 0, 20000, 100, " pt/s²", false);
    number(u, SETTING_SCROLL_STEP, "Tap step", "A quick tap always scrolls at least this far.", 5, 200, 5, " pt", false);
    ui_card_end(u);
    ui_card(u);
    flag(u, SETTING_SCROLL_INVERT, "Reverse direction",
         "Swaps the scroll directions: the key that scrolled down now scrolls up.");
    ui_card_end(u);
    ui_note(u, "40 points are one notch of a mouse wheel. How far a notch goes is set in Windows' Settings › Bluetooth "
               "&amp; devices › Mouse.");
}

/* Labels in a row, centred on cx, cy, their first letter typed. */
static void draw_hints(GpGraphics *g, double cx, double cy, char labels[][8], int n, const config *c, double gap,
                       double scale)
{
    double total = (n - 1) * gap;
    for (int i = 0; i < n; i++) total += draw_hint_width(g, labels[i], c, scale);
    double x = cx - total / 2;
    for (int i = 0; i < n; i++) {
        double w = draw_hint_width(g, labels[i], c, scale);
        draw_hint(g, x + w / 2, cy, labels[i], 1, c, scale);
        x += w + gap;
    }
}

static void backdrop(GpGraphics *g, double x, double y, double w, double h, double scale, ARGB from, ARGB to)
{
    PointF a = {(REAL)x, (REAL)y}, b = {(REAL)(x + w), (REAL)(y + h)};
    GpLineGradient *lg = NULL;
    GpPath *p = NULL;
    REAL d = (REAL)(18 * scale), r = (REAL)(x + w), m = (REAL)(y + h);
    GdipCreateLineBrush(&a, &b, from, to, WrapModeTileFlipXY, &lg);
    GdipCreatePath(FillModeAlternate, &p);
    GdipAddPathArc(p, a.X, a.Y, d, d, 180, 90);
    GdipAddPathArc(p, r - d, a.Y, d, d, 270, 90);
    GdipAddPathArc(p, r - d, m - d, d, d, 0, 90);
    GdipAddPathArc(p, a.X, m - d, d, d, 90, 90);
    GdipClosePathFigure(p);
    GdipFillPath(g, (GpBrush *)lg, p);
    GdipDeletePath(p);
    GdipDeleteBrush((GpBrush *)lg);
}

/* The first hint character with each of the next three. */
static void paint_hint_preview(GpGraphics *g, double x, double y, double w, double h, double scale)
{
    const config *c = model_config();
    char labels[3][8];
    size_t n = strlen(c->hint_chars);
    for (size_t i = 0; i < 3; i++)
        snprintf(labels[i], sizeof labels[i], "%c%c", n ? c->hint_chars[0] : 'a', i + 1 < n ? c->hint_chars[i + 1] : 's');
    backdrop(g, x, y, w, h, scale, 0xff8f9499, 0xff70757a);
    draw_hints(g, x + w / 2, y + h / 2, labels, 3, c, fmax(10, c->hint_spacing * 0.5) * scale, scale);
}

static void hints(ui *u)
{
    ui_card(u);
    ui_entry(u, SET + SETTING_HINT_CHARS, "Characters",
             "The letters hints are made of. Put the easiest keys first; each may appear once.",
             model_text(SETTING_HINT_CHARS), 262);
    number(u, SETTING_HINT_SPACING, "Spacing", "Distance between hints. It grows so labels stay two letters.", 30, 200, 5,
           " pt", false);
    number(u, SETTING_HINT_FONT_SIZE, "Label size", NULL, 9, 28, 1, " pt", false);
    ui_card_end(u);
    ui_heading(u, "Preview");
    ui_custom(u, 74, "Preview of hint labels", paint_hint_preview);
}

/* The arrow pointer, its tip at x,y, white with a dark edge. */
static void paint_pointer(GpGraphics *g, double x, double y, double s)
{
    static const double ARROW[][2] = {{0, 0}, {0, 17}, {4.2, 13}, {7, 19.2}, {9.6, 18}, {6.9, 12}, {12, 12}};
    PointF pt[7];
    GpSolidFill *white = NULL;
    GpPen *edge = NULL;
    for (int i = 0; i < 7; i++) pt[i] = (PointF){(REAL)(x + ARROW[i][0] * s), (REAL)(y + ARROW[i][1] * s)};
    GdipCreateSolidFill(0xffffffff, &white);
    GdipCreatePen1(0xb3000000, (REAL)s, UnitPixel, &edge);
    GdipFillPolygon(g, (GpBrush *)white, pt, 7, FillModeAlternate);
    GdipDrawPolygon(g, edge, pt, 7);
    GdipDeletePen(edge);
    GdipDeleteBrush((GpBrush *)white);
}

static void paint_look(GpGraphics *g, double x, double y, double w, double h, double scale)
{
    static config c;                    /* large: not on the stack */
    char labels[3][8] = {"as", "ad", "af"};
    double stage = w / 4, cy = y + h / 2;
    c = *model_config();
    if (c.hint_font_size > 15) c.hint_font_size = 15;
    backdrop(g, x, y, w, h, scale, 0xff293d6b, 0xffb3705f);
    double at[4];
    for (int i = 0; i < 4; i++) at[i] = x + stage * (i + 0.5);
    draw_ring(g, at[0], cy, c.indicator_size, c.color_indicator, false, scale);
    paint_pointer(g, at[0], cy, scale);
    draw_ring(g, at[1], cy, c.indicator_size, c.color_indicator_drag, true, scale);
    paint_pointer(g, at[1], cy, scale);
    draw_hints(g, at[2], cy, labels, 3, &c, 5 * scale, scale);
    double gw = round(76 * scale), gh = round(54 * scale);
    GpMatrix *was = NULL;
    GdipCreateMatrix(&was);
    GdipGetWorldTransform(g, was);
    GdipTranslateWorldTransform(g, (REAL)round(at[3] - gw / 2), (REAL)round(cy - gh / 2), MatrixOrderPrepend);
    draw_grid(g, gw, gh, (prect){0, 0, gw, gh}, c.color_grid, false, scale);
    GdipSetWorldTransform(g, was);
    GdipDeleteMatrix(was);
}

static void appearance(ui *u)
{
    ui_custom(u, 124, "Preview of the pointer ring, the ring while dragging, hint labels and the grid", paint_look);
    ui_heading(u, "Pointer ring");
    ui_card(u);
    color(u, SETTING_COLOR_INDICATOR, "Ring");
    color(u, SETTING_COLOR_INDICATOR_DRAG, "Ring while dragging");
    number(u, SETTING_INDICATOR_SIZE, "Ring size", NULL, 10, 60, 1, " pt", false);
    ui_card_end(u);
    ui_heading(u, "Hint labels");
    ui_card(u);
    color(u, SETTING_COLOR_HINT_BG, "Hint background");
    ui_slider(u, OPACITY, "Background opacity", NULL, round((model_color(SETTING_COLOR_HINT_BG) & 0xff) / 2.55), 0, 100, 1,
              " %", false);
    color(u, SETTING_COLOR_HINT_FG, "Hint text");
    color(u, SETTING_COLOR_HINT_TYPED, "Typed letters");
    ui_card_end(u);
    ui_heading(u, "Grid");
    ui_card(u);
    color(u, SETTING_COLOR_GRID, "Grid");
    ui_card_end(u);
}

/* Windows' own colour dialog, which knows nothing of transparency: the alpha stays. */
static void pick_color(model_setting s)
{
    static COLORREF custom[16];
    uint32_t c = model_color(s);
    CHOOSECOLORW cc = {.lStructSize = sizeof cc, .hwndOwner = view_window(me), .lpCustColors = custom,
                       .rgbResult = RGB(c >> 24 & 0xff, c >> 16 & 0xff, c >> 8 & 0xff), .Flags = CC_FULLOPEN | CC_RGBINIT};
    if (!ChooseColorW(&cc)) return;
    COLORREF n = cc.rgbResult;
    model_set_color(s, (uint32_t)GetRValue(n) << 24 | (uint32_t)GetGValue(n) << 16 | (uint32_t)GetBValue(n) << 8 | (c & 0xff));
}

/* ------------------------------------------------------------------ Keys */

/* The chords of a row as ui_chord reads them; a name with a space in it stays whole. */
static void join_keys(const describe_row *r, char *out, size_t len)
{
    size_t n = 0;
    out[0] = 0;
    for (int i = 0; i < r->nkeys && n + 40 < len; i++) {
        if (i) out[n++] = ' ';
        for (const char *s = r->keys[i]; *s && n + 3 < len; s++) {
            if (*s == ' ') {
                out[n++] = '\xc2';
                out[n++] = '\xa0';
            } else {
                out[n++] = *s;
            }
        }
        out[n] = 0;
    }
}

static void keys(ui *u)
{
    static describe_row rows[MAX_BINDS];
    const config *c = app_config();
    const char *names[MAX_MODES];
    static char titles[MAX_MODES][48];
    int mode = config_mode_index(c, mode_shown);
    if (mode < 0) mode = 0;
    for (int i = 0; i < c->nmodes; i++) {
        if (i) describe_mode_title(c->modes[i], titles[i], sizeof titles[i]);
        else snprintf(titles[i], sizeof titles[i], "Typing");
        names[i] = titles[i];
    }
    if (c->nmodes <= 5) {
        ui_segments(u, MODES, names, c->nmodes, mode);
    } else {
        ui_card(u);
        ui_choice(u, MODES, "Mode", NULL, names, c->nmodes, mode);
        ui_card_end(u);
    }
    int n = describe_rows(c, mode, rows, MAX_BINDS);
    const char *group = NULL;
    for (int i = 0; i < n; i++) {
        if (!group || strcmp(group, rows[i].group)) {
            if (group) ui_card_end(u);
            group = rows[i].group;
            ui_heading(u, group);
            ui_card(u);
        }
        char text[200], more[24];
        join_keys(&rows[i], text, sizeof text);
        snprintf(more, sizeof more, "and %d more", rows[i].nmore);
        ui_chord(u, 0, rows[i].action, rows[i].nmore ? more : NULL, text, false);
    }
    if (group) ui_card_end(u);
    if (!n) ui_note(u, "No keys are bound in this mode.");
    ui_heading(u, "Change them");
    ui_note(u, "Key bindings live in the config file, in i3 syntax. Help has the names of keys and commands.");
    ui_button b[] = {{OPEN_CONFIG, "Edit config file", false, false}, {SHOW_CONFIG, "Show in folder", false, false},
                     {RELOAD, "Reload", false, false}, {CUSTOMIZING, "Customizing in Help", false, false}};
    ui_buttons(u, b, 4);
}

/* ------------------------------------------------------------------ Apps */

static bool listed(const char *exe)
{
    const config *c = model_config();
    for (int i = 0; i < c->nexclude_apps; i++)
        if (!_stricmp(c->exclude_apps[i], exe)) return true;
    return false;
}

static void apps(ui *u)
{
    const config *c = model_config();
    bool full = c->nexclude_apps >= MAX_EXCLUDES;
    ui_text(u, "While one of these apps is in front, every key goes to it, even the mouse mode shortcut. Useful for games "
               "and remote desktops.");
    ui_card(u);
    for (int i = 0; i < c->nexclude_apps; i++) ui_row_button(u, REMOVE + i, c->exclude_apps[i], NULL, "Remove");
    if (!c->nexclude_apps) ui_line(u, "No apps yet", "Add one from the lists below.");
    ui_card_end(u);
    if (full) {
        ui_note(u, "The list is full. Remove an app to add another.");
        return;
    }
    ui_heading(u, "Open now");
    ui_card(u);
    int shown = 0;
    for (int i = 0; i < nopen; i++) {
        if (listed(open_now[i].exe)) continue;
        ui_row_button(u, ADD + i, open_now[i].exe, open_now[i].title, "Add");
        shown++;
    }
    if (!shown) ui_line(u, nopen ? "Every open app is in the list already" : "No other windows are open", NULL);
    ui_card_end(u);
    ui_heading(u, "By file name");
    ui_card(u);
    ui_entry(u, APP_NAME, "Program", app_message[0] ? app_message : "For an app that is not open. Press Enter to add it.", "",
             230);
    ui_card_end(u);
    ui_note(u, "Apps are known by their program file, such as <tt>mstsc.exe</tt> for Remote Desktop. Task Manager shows it "
               "under Details.");
}

static void add_app(const char *exe)
{
    static char list[MAX_EXCLUDES][128];
    const config *c = model_config();
    int n = c->nexclude_apps;
    if (n >= MAX_EXCLUDES || listed(exe)) return;
    memcpy(list, c->exclude_apps, sizeof list);
    snprintf(list[n], sizeof list[n], "%s", exe);
    model_set_exclude_apps(list, n + 1);
}

static void remove_app(int i)
{
    static char list[MAX_EXCLUDES][128];
    const config *c = model_config();
    int n = c->nexclude_apps;
    if (i < 0 || i >= n) return;
    memcpy(list, c->exclude_apps, sizeof list);
    memmove(list[i], list[i + 1], sizeof list[0] * (size_t)(n - i - 1));
    model_set_exclude_apps(list, n - 1);
}

/* A typed name: a path keeps only its file name. Empty is no request. */
static void add_typed(void)
{
    char text[256], *s = text;
    view_entry_text(me, APP_NAME, text, sizeof text);
    while (*s == ' ' || *s == '"') s++;
    for (char *p = s; *p; p++)
        if (*p == '\\' || *p == '/') s = p + 1;
    size_t n = strlen(s);
    while (n && (s[n - 1] == ' ' || s[n - 1] == '"')) s[--n] = 0;
    app_message[0] = 0;
    if (!n) return;
    if (n >= 128 || strpbrk(s, "\"<>|?*:")) snprintf(app_message, sizeof app_message, "That is not a file name.");
    else if (listed(s)) snprintf(app_message, sizeof app_message, "It is in the list already.");
    else add_app(s);
    ui_changed();
}

/* ------------------------------------------------------------------ Advanced */

static void advanced(ui *u)
{
    char text[1200];
    ui_heading(u, "Config file");
    ui_card(u);
    if (app_config_path()[0]) {
        ui_line(u, store_path(), "The settings and every key binding, in i3 syntax.");
    } else {
        snprintf(text, sizeof text, "The first change here creates %s.", store_path());
        ui_line(u, "Built-in (no file yet)", text);
    }
    ui_button files[] = {{OPEN_CONFIG, "Open", false, false}, {SHOW_CONFIG, "Show in folder", false, false},
                         {RELOAD, "Reload", false, false}};
    ui_buttons(u, files, 3);
    ui_card_end(u);

    bool viewing = model_capture() == CAPTURE_VIEWING;
    ui_heading(u, "Key viewer");
    ui_card(u);
    ui_switch(u, VIEWER, "Show keys as you press them",
              "To find out what your keyboard sends: modifiers, home-row mods and layers. i3-mouse itself is off while this "
              "is on.",
              viewing);
    if (viewing) {
        const capture_event *e;
        int n = model_capture_events(&e);
        if (!n) ui_line(u, "Press a key…", NULL);
        for (int i = 0; i < n; i++) {
            snprintf(text, sizeof text, "%s, scan code %s%02X", e[i].down ? "down" : "up", e[i].native & 0x100 ? "E0 " : "",
                     (unsigned)e[i].native & 0xff);
            ui_line(u, e[i].label, text);
        }
    }
    ui_card_end(u);
    ui_note(u, "Hold J on a home-row-mods keyboard: Right Shift means holding J, K and L moves the pointer.");

    ui_heading(u, "Diagnostics");
    ui_card(u);
    if (app_log_path()[0]) snprintf(text, sizeof text, "The log is <tt>%s</tt>.", app_log_path());
    else snprintf(text, sizeof text, "i3-mouse was started with -v, so it writes its log to the terminal.");
    ui_note(u, text);
    ui_button report[] = {{COPY_REPORT, "Copy diagnostics", false, false},
                          {OPEN_LOG, "Open log", false, app_log_path()[0] == 0}};
    ui_buttons(u, report, 2);
    ui_card_end(u);

    ui_card(u);
    ui_row_button(u, RESET, "Reset all settings", "Key bindings too. Your current file is kept next to it as config.bak.",
                  "Reset…");
    ui_card_end(u);
}

static void ask_reset(void)
{
    static const TASKDIALOG_BUTTON YES = {100, L"Reset"};
    TASKDIALOGCONFIG d = {.cbSize = sizeof d, .hwndParent = view_window(me), .dwCommonButtons = TDCBF_CANCEL_BUTTON,
                          .dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_POSITION_RELATIVE_TO_WINDOW,
                          .pszWindowTitle = L"i3-mouse", .pszMainInstruction = L"Reset all settings?",
                          .pszContent = L"i3-mouse goes back to its built-in settings, including the key bindings. Your "
                                        L"current file is kept next to it as config.bak.",
                          .cButtons = 1, .pButtons = &YES, .nDefaultButton = IDCANCEL};
    int picked = 0;
    if (FAILED(TaskDialogIndirect(&d, &picked, NULL, NULL)) || picked != 100) return;
    if (store_reset()) view_toast(me, "Back to the built-in settings; the old file is config.bak");
}

/* ------------------------------------------------------------------ About */

static void paint_logo(GpGraphics *g, double x, double y, double w, double h, double scale)
{
    (void)scale;
    draw_app_icon(g, x + (w - h) / 2, y, h, 60);
}

static void about(ui *u)
{
    char text[64];
    updater_state s = updater_now();
    ui_gap(u, 14);
    ui_custom(u, 96, NULL, paint_logo);
    ui_centered(u, "i3-mouse", 2, false);
    snprintf(text, sizeof text, "Version %s", app_version());
    ui_centered(u, text, 1, true);
    ui_gap(u, 4);
    ui_centered(u, "Keyboard control of the pointer, the i3 way.", 1, false);
    ui_gap(u, 10);
    ui_button more[] = {{HELP, "Help", false, false}, {WELCOME, "Welcome window", false, false}};
    ui_buttons_centered(u, more, 2);
    ui_gap(u, 12);
    ui_centered(u, updater_status_line(), 1, true);
    ui_gap(u, 4);
    bool offer = updater_version()[0] && (s == UPDATER_AVAILABLE || s == UPDATER_FAILED);
    snprintf(text, sizeof text, "Update to %s", updater_version());
    ui_button up[] = {{CHECK, "Check for updates", false, updater_busy()}, {UPDATE, text, true, false}};
    ui_buttons_centered(u, up, offer ? 2 : 1);
    ui_check(u, AUTO_CHECK, "Check for updates automatically", model_preferences()->check_updates, true);
    ui_gap(u, 14);
    ui_centered(u, "Ideas from warpd, keynav and Vimium.", 0, true);
    ui_centered(u, "Free software under the MIT license.", 0, true);
}

/* ------------------------------------------------------------------ the window */

static const struct { void (*page)(ui *u); model_setting restore[9]; int n; } PANES[PANE_COUNT] = {
    [PANE_GENERAL] = {general, {SETTING_HINT_THEN, SETTING_HINT_CLICK, SETTING_IDLE_TIMEOUT}, 3},
    [PANE_MOVEMENT] = {movement, {SETTING_SPEED, SETTING_MAX_SPEED, SETTING_ACCELERATION, SETTING_STEP,
                                  SETTING_FAST_MODIFIER, SETTING_FAST_MULTIPLIER, SETTING_SLOW_MODIFIER,
                                  SETTING_SLOW_MULTIPLIER}, 8},
    [PANE_SCROLLING] = {scrolling, {SETTING_SCROLL_SPEED, SETTING_SCROLL_MAX_SPEED, SETTING_SCROLL_ACCELERATION,
                                    SETTING_SCROLL_STEP, SETTING_SCROLL_INVERT}, 5},
    [PANE_HINTS] = {hints, {SETTING_HINT_CHARS, SETTING_HINT_SPACING, SETTING_HINT_FONT_SIZE}, 3},
    [PANE_APPEARANCE] = {appearance, {SETTING_COLOR_INDICATOR, SETTING_COLOR_INDICATOR_DRAG, SETTING_COLOR_HINT_BG,
                                      SETTING_COLOR_HINT_FG, SETTING_COLOR_HINT_TYPED, SETTING_COLOR_GRID,
                                      SETTING_INDICATOR_SIZE}, 7},
    [PANE_KEYS] = {keys, {0}, 0}, [PANE_APPS] = {apps, {0}, 0}, [PANE_ADVANCED] = {advanced, {0}, 0},
    [PANE_ABOUT] = {about, {0}, 0},
};

static void page(ui *u, void *data)
{
    (void)data;
    if (pane != PANE_ABOUT) ui_title(u, NULL, TABS[pane].title);
    errors(u);
    PANES[pane].page(u);
}

static void footer(ui *u, void *data)
{
    (void)data;
    ui_footer_button(u, RESTORE, "Restore defaults", false);
}

static void recorded(keyid key, unsigned mods, void *data)
{
    int id = (int)(INT_PTR)data;
    bool hint = id == HINT_CHORD;
    const char *no = model_shortcut_problem(hint ? "hint" : "normal", key, mods);
    snprintf(refusal[id - TOGGLE_CHORD], sizeof refusal[0], "%s", no ? no : "");
    if (!no) model_set_shortcut(hint ? "$hints" : "$toggle", key, mods);
    ui_changed();
}

static void record(int id)
{
    bool was = model_recording(me, id);
    model_capture_stop();
    refusal[0][0] = refusal[1][0] = 0;
    if (!was) model_record(me, id, recorded, (void *)(INT_PTR)id);
}

static void set_preference(int id, bool on)
{
    model_prefs p = *model_preferences();
    if (id == TRAY) p.show_tray = on;
    if (id == SHEET) p.cheat_sheet_on_enter = on;
    if (id == AUTO_CHECK) p.check_updates = on;
    model_save_preferences(&p);
}

static void set_setting(model_setting s, double v)
{
    switch (s) {
    case SETTING_SCROLL_INVERT: case SETTING_HINT_CLICK: model_set_flag(s, v != 0); break;
    case SETTING_FAST_MODIFIER: case SETTING_SLOW_MODIFIER:
        if (v < 5) model_set_modifier(s, MODIFIERS[(int)v]);
        break;
    case SETTING_HINT_CHARS: {
        /* once done: half a word would be written, a repeated letter refused while typing */
        char text[128], clean[64];
        size_t n = 0;
        if (!v) break;
        view_entry_text(me, SET + SETTING_HINT_CHARS, text, sizeof text);
        for (const char *p = text; *p && n + 1 < sizeof clean; p++)
            if (*p != ' ') clean[n++] = *p >= 'A' && *p <= 'Z' ? (char)(*p + 32) : *p;
        clean[n] = 0;
        if (n) model_set_text(s, clean);
        ui_changed();
        break;
    }
    case SETTING_COLOR_INDICATOR: case SETTING_COLOR_INDICATOR_DRAG: case SETTING_COLOR_HINT_BG:
    case SETTING_COLOR_HINT_FG: case SETTING_COLOR_HINT_TYPED: case SETTING_COLOR_GRID: pick_color(s); break;
    default: model_set_number(s, v); break;
    }
}

static void show_in_folder(void)
{
    char argument[1100];
    store_ensure_file();
    snprintf(argument, sizeof argument, "/select,\"%s\"", store_path());
    ui_open("explorer.exe", argument);
}

static void act(view *v, int id, double value, void *data)
{
    (void)data;
    if (id >= ADD && id < ADD + nopen) { add_app(open_now[id - ADD].exe); return; }
    if (id >= REMOVE && id < REMOVE + MAX_EXCLUDES) { remove_app(id - REMOVE); return; }
    if (id >= SET && id < SET + SETTING_COUNT) { set_setting((model_setting)(id - SET), value); return; }
    switch (id) {
    case VIEW_TAB: settings_select(v, (settings_pane)(int)value); break;
    case VIEW_ACTIVE:
        if (!value) windows_forget_capture(v);
        else if (pane == PANE_APPS) nopen = app_open_apps(open_now, 24);
        ui_changed();
        break;
    case PAUSE: app_set_paused(value != 0); model_refresh(); break;
    case TOGGLE_CHORD: case HINT_CHORD: record(id); break;
    case IDLE: {
        double secs[6];
        if (value < idle_choices(secs)) model_set_number(SETTING_IDLE_TIMEOUT, secs[(int)value]);
        break;
    }
    case HINT_THEN: if (value < 2) model_set_text(SETTING_HINT_THEN, THEN_MODES[(int)value]); break;
    case LOGIN: model_set_open_at_login(value != 0); break;
    case TRAY: case SHEET: case AUTO_CHECK: set_preference(id, value != 0); break;
    case INSTALL: {
        const char *no = install_now(true);
        if (no) view_toast(v, no);
        break;
    }
    case ELEVATE: install_restart(NULL, true); break;
    case DISMISS: model_set_write_error(""); break;
    case RESTORE:
        model_restore(PANES[pane].restore, PANES[pane].n);
        view_toast(v, "Back to the built-in values");
        break;
    case OPACITY:
        model_set_color(SETTING_COLOR_HINT_BG, (model_color(SETTING_COLOR_HINT_BG) & ~0xffu) | (uint32_t)lround(value * 2.55));
        break;
    case MODES:
        if (value < app_config()->nmodes) snprintf(mode_shown, sizeof mode_shown, "%s", app_config()->modes[(int)value]);
        ui_changed();
        break;
    case OPEN_CONFIG: store_ensure_file(); ui_open(store_path(), NULL); break;
    case SHOW_CONFIG: show_in_folder(); break;
    case RELOAD:
        app_reload();
        model_refresh();
        view_toast(v, app_config_error()[0] ? "The config has an error" : "Config read again");
        break;
    case CUSTOMIZING: ui_show_help("customizing"); break;
    case APP_NAME: if (value) add_typed(); break;
    case VIEWER:
        if (value) model_view_keys(v);
        else model_capture_stop();
        break;
    case COPY_REPORT: {
        char *text = model_diagnostics();
        ui_copy(view_window(v), text);
        free(text);
        view_toast(v, "Diagnostics copied to the clipboard");
        break;
    }
    case OPEN_LOG: ui_open(app_log_path(), NULL); break;
    case RESET: ask_reset(); break;
    case HELP: ui_show(UI_WINDOW_HELP); break;
    case WELCOME: ui_show(UI_WINDOW_WELCOME); break;
    case CHECK: updater_check(); break;
    case UPDATE: updater_install(); break;
    }
}

static void closed(view *v, void *data)
{
    (void)data;
    windows_forget_capture(v);
    store_flush();
}

void settings_select(view *v, settings_pane to)
{
    if (to >= PANE_COUNT) return;
    if (to != pane) {
        model_capture_stop();
        view_scroll_top(v);
        app_message[0] = 0;
    }
    pane = to;
    if (pane == PANE_APPS) nopen = app_open_apps(open_now, 24);
    view_tabs(v, TABS, PANE_COUNT, (int)pane);
    view_footer(v, PANES[pane].n > 0);
    if (model_preferences()->pane != pane && view_window(v)) {
        model_prefs p = *model_preferences();
        p.pane = pane;
        model_save_preferences(&p);
    }
    view_refresh(v);
}

view *settings_view(settings_pane first)
{
    static const view_spec SPEC = {.title = "i3-mouse Settings", .width = 860, .height = 640, .resizable = true,
                                   .sidebar = "i3-mouse", .page = page, .footer = footer, .act = act, .closed = closed};
    if (!me) me = view_new(&SPEC);
    if (me) settings_select(me, first);
    return me;
}
