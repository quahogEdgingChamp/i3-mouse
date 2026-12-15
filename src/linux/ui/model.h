/* The state every window shows, and the one way settings are changed: by
 * editing the config file (through store.h), checking it parses, and
 * reloading. The config file stays the single source of truth, readable and
 * diffable. The C twin of src/macos/ui/Model.swift (AppModel, SettingsValues)
 * and Capture.swift (KeyCapture).
 *
 * Windows read model() and keep themselves up to date with a listener
 * (model_listen_widget); every change, live or from the config, notifies. */
#ifndef I3M_UI_MODEL_H
#define I3M_UI_MODEL_H

#include <stddef.h>
#include <stdint.h>

#include "../../config.h"
#include "ui.h"

#define MODEL_MAX_CONFLICTS  8
#define MODEL_MAX_KEY_EVENTS 12

/* Every value the Settings window edits, read from the running config. */
typedef struct {
    double   speed, max_speed, acceleration, step;
    double   fast_multiplier, slow_multiplier;
    unsigned fast_modifier, slow_modifier;          /* one MOD_* bit, or 0 */
    double   scroll_speed, scroll_max_speed, scroll_acceleration, scroll_step;
    bool     scroll_invert;
    char     hint_chars[64];
    double   hint_spacing, hint_font_size;
    char     hint_then[32];                         /* a mode name: "normal", "default" */
    bool     hint_click;
    double   idle_timeout, indicator_size;
    uint32_t color_indicator, color_indicator_drag, color_hint_bg, color_hint_fg,
             color_hint_typed, color_grid;          /* 0xRRGGBBAA */
    char     exclude_apps[MAX_EXCLUDES][128];
    int      nexclude_apps;
} settings_values;

/* One setting of settings_values with its config key, for the setters below
 * and the bound rows of widgets.h. */
typedef enum {
    /* numbers */
    SETTING_SPEED, SETTING_MAX_SPEED, SETTING_ACCELERATION, SETTING_STEP,
    SETTING_FAST_MULTIPLIER, SETTING_SLOW_MULTIPLIER,
    SETTING_SCROLL_SPEED, SETTING_SCROLL_MAX_SPEED, SETTING_SCROLL_ACCELERATION, SETTING_SCROLL_STEP,
    SETTING_HINT_SPACING, SETTING_HINT_FONT_SIZE, SETTING_IDLE_TIMEOUT, SETTING_INDICATOR_SIZE,
    /* yes or no */
    SETTING_SCROLL_INVERT, SETTING_HINT_CLICK,
    /* modifiers: Shift, Ctrl, Alt, Super or none */
    SETTING_FAST_MODIFIER, SETTING_SLOW_MODIFIER,
    /* text */
    SETTING_HINT_CHARS, SETTING_HINT_THEN,
    /* colours */
    SETTING_COLOR_INDICATOR, SETTING_COLOR_INDICATOR_DRAG, SETTING_COLOR_HINT_BG, SETTING_COLOR_HINT_FG,
    SETTING_COLOR_HINT_TYPED, SETTING_COLOR_GRID,
    SETTING_COUNT
} model_setting;

typedef enum { SETTING_NUMBER, SETTING_FLAG, SETTING_MODIFIER, SETTING_TEXT, SETTING_COLOR } setting_kind;

/* Preferences of the app itself, not part of the config file: app.ini. */
typedef struct {
    bool          show_tray;              /* default on */
    bool          cheat_sheet_on_enter;   /* show the keys when a mode starts */
    bool          onboarded;              /* the Welcome window was closed once */
    settings_pane settings_pane;          /* the pane Settings opens on */
    bool          check_updates;          /* look for a newer version daily; default on */
    int64_t       last_update_check;      /* when a check last got an answer, Unix seconds; 0: never */
} model_prefs;

typedef struct {
    /* live state, from the engine and the backend */
    char  mode[32];                       /* "default" while typing */
    char  problem[256];                   /* app_problem(): "" when i3-mouse can work */
    bool  keyboard_busy, paused, compositor;
    char  front_app[128];
    bool  front_excluded;
    char  conflicts[MODEL_MAX_CONFLICTS][64];        /* as the config writes them: "Super+m" */
    char  conflict_labels[MODEL_MAX_CONFLICTS][64];  /* for people: "Super+M" */
    int   nconflicts;
    bool  tray_available;                 /* a StatusNotifierWatcher took the tray icon */

    /* the config */
    settings_values values;
    char  config_path[4096];              /* the file in use, "" for the built-in config */
    char  config_error[512];              /* why the file did not load, "" when fine */
    char  write_error[512];               /* why the last change was refused, "" when fine */
    unsigned revision;                    /* bumps on every refresh */

    model_prefs prefs;
} app_model;

/* The one model. Read it any time; change it only with the functions below. */
const app_model *model(void);

/* Reads everything again from the engine and the backend, then notifies.
 * Values being written keep what the user just chose. */
void model_refresh(void);

/* ---- listeners ---- */

typedef void (*model_listener)(gpointer data);
guint model_listen(model_listener fn, gpointer data);       /* returns an id for model_unlisten */
void  model_unlisten(guint id);
/* Listens for as long as `widget` lives. */
void  model_listen_widget(GtkWidget *widget, model_listener fn, gpointer data);
/* Tells every listener that the model changed. */
void  model_changed(void);

/* ---- settings: each shows at once and is written to the config shortly after ---- */

setting_kind model_setting_kind(model_setting s);
const char  *model_setting_key(model_setting s);            /* "speed", "color grid" */
const settings_values *model_defaults(void);                 /* the built-in config's values */

double      model_number(model_setting s);
void        model_set_number(model_setting s, double v);
bool        model_flag(model_setting s);
void        model_set_flag(model_setting s, bool v);
unsigned    model_modifier(model_setting s);
void        model_set_modifier(model_setting s, unsigned bits);
const char *model_text(model_setting s);
void        model_set_text(model_setting s, const char *v);
uint32_t    model_color(model_setting s);
void        model_set_color(model_setting s, uint32_t rgba);
void        model_set_exclude_apps(const char *const *apps, int n);
/* Modifier bits for people, also several of them as the config allows:
 * "Shift", "Alt+Shift", "None". */
const char *model_modifier_name(unsigned bits);
/* Writes the built-in value of each setting in the list. */
void        model_restore(const model_setting *settings, int n);

/* ---- modes and shortcuts ---- */

bool model_has_mode(const char *name);
/* The chord of the default mode that starts `mode`; false when there is none. */
bool model_activation(const char *mode, keyid *key, unsigned *mods);
/* Whether the config defines `set $toggle` / `set $hints` (variable "$toggle"),
 * so a recorded chord can be written there. */
bool model_can_edit_shortcut(const char *variable);
void model_set_shortcut(const char *variable, keyid key, unsigned mods);
/* Another program grabs the chord that starts mouse mode. */
bool model_activation_taken(void);
/* Why `key`+`mods` can't be the chord that starts `mode` ("normal" or "hint"),
 * or NULL when it can. A mode shortcut fires everywhere, so it must not type
 * text, take a shortcut every app has, start the other mode, or be grabbed by
 * another program. The message lives until the next call. */
const char *model_shortcut_problem(const char *mode, keyid key, unsigned mods);
/* The i3 config line that makes i3 start `mode` with its chord: "bindsym
 * Mod4+m exec --no-startup-id i3-mouse --mode normal". The built-in chord when
 * the config has none. g_free it. */
char *model_i3_binding(const char *mode);

/* ---- status ---- */

typedef enum { MODEL_READY, MODEL_PAUSED, MODEL_ATTENTION, MODEL_PROBLEM } model_status_kind;
/* For a status row: "Ready", "Paused", "Another program holds the keyboard" or the problem. */
model_status_kind model_status(const char **text);
/* For the tray: "ready", "paused", "mouse mode", "off in this app", ... */
const char *model_status_line(void);
/* Setup is needed: never onboarded, a problem, or the mouse mode chord is taken.
 * Opening the app then shows Welcome instead of Settings. */
bool model_setup_needed(void);

bool model_paused(void);
void model_set_paused(bool paused);
void model_set_write_error(const char *message);             /* "" clears it */
void model_set_tray_available(bool available);

/* ---- preferences of the app (app.ini) ---- */

bool model_show_tray(void);
void model_set_show_tray(bool on);
bool model_cheat_sheet_on_enter(void);
void model_set_cheat_sheet_on_enter(bool on);
void model_set_settings_pane(settings_pane pane);
void model_set_onboarded(bool done);
void model_set_check_updates(bool on);
void model_set_last_update_check(int64_t when);
const char   *model_pane_name(settings_pane pane);           /* "general", ..., "about" */
settings_pane model_pane_from_name(const char *name);        /* PANE_COUNT when unknown */

/* ---- open at login: ~/.config/autostart/local.i3mouse.desktop ---- */

bool model_open_at_login(void);
void model_set_open_at_login(bool on);                       /* failures go to write_error */
/* i3 does not start autostart entries by itself, and nothing that would
 * (dex, xdg-autostart) is evident in its config: Settings then shows
 * model_exec_line() to add to the i3 config. */
bool model_autostart_needs_exec(void);
const char *model_exec_line(void);                           /* "exec --no-startup-id i3-mouse" */

/* ---- files and diagnostics ---- */

/* Called when a file could not be opened, with the widget that asked and a
 * line for people: "Couldn't open the log". Not called once `from` is gone. */
typedef void (*model_open_failed)(GtkWidget *from, const char *message);
/* `from` is the widget that asks (its window is the parent), or NULL. */
void  model_open_config(GtkWidget *from, model_open_failed failed);    /* created from the built-in one if needed */
void  model_reveal_config(GtkWidget *from, model_open_failed failed);  /* its folder in the file manager */
void  model_open_log(GtkWidget *from, model_open_failed failed);
char *model_diagnostics(void);                               /* for "Copy diagnostics"; g_free it */
void  model_copy_diagnostics(void);                          /* to the clipboard */

/* ---- key capture, for the shortcut recorder and the key viewer ----
 * Stops by itself when `owner` is destroyed or its window closes; viewing also when
 * that window stops being active. */

typedef enum { CAPTURE_NONE, CAPTURE_RECORDING, CAPTURE_VIEWING } capture_purpose;

typedef struct {
    keyid    key;
    unsigned mods;
    bool     down;
    int      native;
    char     label[64];      /* "Super+M", "Left Shift", "keycode 135" */
} capture_event;

typedef void (*capture_done)(keyid key, unsigned mods, gpointer data);

/* Records one chord: the first non-modifier key pressed, with the keyboard
 * grabbed so it reaches no other app. Esc alone cancels (done is not called). */
void model_capture_record(GtkWidget *owner, capture_done done, gpointer data);
/* Shows every key as it is pressed, without keeping it from the apps. */
void model_capture_view(GtkWidget *owner);
void model_capture_stop(void);
capture_purpose model_capture_purpose(void);
/* The widget that started the capture running now, or NULL. */
GtkWidget *model_capture_owner(void);
/* The recent events while viewing, newest first; returns how many (at most 12). */
int  model_capture_events(const capture_event **events);

#endif
