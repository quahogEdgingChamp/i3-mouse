/* The Windows user interface: how its parts reach each other. The twin of
 * src/linux/ui/ui.h, model.h, store.h and updater.h, on Win32 instead of GTK.
 * Everything here runs on the main thread. */
#ifndef I3M_WINDOWS_UI_H
#define I3M_WINDOWS_UI_H

#include "../app.h"
#include "view.h"

typedef enum { UI_WINDOW_SETTINGS, UI_WINDOW_HELP, UI_WINDOW_WELCOME, UI_WINDOW_COUNT } ui_window_kind;

/* The panes of the Settings window, in sidebar order. */
typedef enum {
    PANE_GENERAL, PANE_MOVEMENT, PANE_SCROLLING, PANE_HINTS, PANE_APPEARANCE,
    PANE_KEYS, PANE_APPS, PANE_ADVANCED, PANE_ABOUT, PANE_COUNT
} settings_pane;

/* ---- app.c ---- */
HWND ui_window(void);                           /* the hidden window: timers, the tray, commands */
void ui_show(ui_window_kind kind);              /* opens it, or brings it forward */
void ui_show_settings(settings_pane pane);
void ui_show_help(const char *topic);           /* "customizing", ... */
void ui_activate(void);                         /* what opening the app shows: Settings, or Welcome */
bool ui_quitting(void);
void ui_toggle_cheat_sheet(void);
/* The model changed: every open window and the tray show it soon. */
void ui_changed(void);
/* Runs fn once, ms from now; a second call with the same fn starts the wait anew. */
void ui_later(void (*fn)(void), unsigned ms);
void ui_cancel(void (*fn)(void));
/* Opens a file, folder or web page in its own program, without making us wait. */
void ui_open(const char *what, const char *arguments);
void ui_copy(HWND owner, const char *text);     /* to the clipboard */
void ui_log(const char *fmt, ...);              /* a line in the log */
char *ui_format(const char *fmt, ...);          /* malloc'd */

/* ---- the windows; each function makes its view, without showing it ---- */
view *settings_view(settings_pane pane);
void  settings_select(view *v, settings_pane pane);
view *help_view(const char *topic);
void  help_select(view *v, const char *topic);
int   help_topics(void);
const char *help_topic_name(int i);
view *welcome_view(void);
void  windows_forget_capture(view *v);          /* the window closes: stop recording for it */

/* ---- tray.c ---- */
void tray_start(void);
void tray_update(void);                         /* follow the model */
void tray_stop(void);
bool tray_message(UINT m, WPARAM w, LPARAM l);  /* of ui_window(); true when it was the tray's */

/* ---- model.c: the state every window shows ---- */

/* One setting of the config file that Settings edits. */
typedef enum {
    /* numbers */
    SETTING_SPEED, SETTING_MAX_SPEED, SETTING_ACCELERATION, SETTING_STEP, SETTING_FAST_MULTIPLIER,
    SETTING_SLOW_MULTIPLIER, SETTING_SCROLL_SPEED, SETTING_SCROLL_MAX_SPEED, SETTING_SCROLL_ACCELERATION,
    SETTING_SCROLL_STEP, SETTING_HINT_SPACING, SETTING_HINT_FONT_SIZE, SETTING_IDLE_TIMEOUT, SETTING_INDICATOR_SIZE,
    /* yes or no */
    SETTING_SCROLL_INVERT, SETTING_HINT_CLICK,
    /* one MOD_* bit, or 0 */
    SETTING_FAST_MODIFIER, SETTING_SLOW_MODIFIER,
    /* text; hint_then is a mode's name */
    SETTING_HINT_CHARS, SETTING_HINT_THEN,
    /* colours, 0xRRGGBBAA */
    SETTING_COLOR_INDICATOR, SETTING_COLOR_INDICATOR_DRAG, SETTING_COLOR_HINT_BG, SETTING_COLOR_HINT_FG,
    SETTING_COLOR_HINT_TYPED, SETTING_COLOR_GRID,
    SETTING_COUNT
} model_setting;

void model_refresh(void);                       /* reads everything again from the backend, then ui_changed */
/* The config as Settings shows it: the running one, plus changes on their way to the file. */
const config *model_config(void);

double      model_number(model_setting s);
bool        model_flag(model_setting s);
unsigned    model_modifier(model_setting s);
const char *model_text(model_setting s);
uint32_t    model_color(model_setting s);
/* Each shows at once and is written to the file shortly after. */
void model_set_number(model_setting s, double v);
void model_set_flag(model_setting s, bool v);
void model_set_modifier(model_setting s, unsigned bit);
void model_set_text(model_setting s, const char *v);
void model_set_color(model_setting s, uint32_t rgba);
void model_set_exclude_apps(char (*apps)[128], int n);
void model_restore(const model_setting *settings, int n);       /* to the built-in values */
const char *model_modifier_name(unsigned bits);                 /* "Shift", "Alt+Shift", "None" */

bool model_has_mode(const char *name);
/* The chord of the default mode that starts `mode`, for people ("Win+M"); false when there is none. */
bool model_activation(const char *mode, char *out, size_t len);
/* Whether the config defines `set $toggle` / `set $hints`, so a recorded chord can go there. */
bool model_can_edit_shortcut(const char *variable);
void model_set_shortcut(const char *variable, keyid key, unsigned mods);
/* Why this chord can't start `mode` ("normal" or "hint"), or NULL when it can. */
const char *model_shortcut_problem(const char *mode, keyid key, unsigned mods);

typedef enum { MODEL_READY, MODEL_PAUSED, MODEL_ATTENTION, MODEL_PROBLEM } model_status_kind;
model_status_kind model_status(const char **text, const char **detail);   /* detail may be NULL */
const char *model_status_line(void);            /* for the tray: "ready", "paused", "mouse mode" */
const char *model_write_error(void);            /* why the last change was refused, "" when fine */
void model_set_write_error(const char *message);

/* Preferences of the app itself, in app.ini next to the config. */
typedef struct {
    bool          show_tray, cheat_sheet_on_enter, onboarded, check_updates;
    settings_pane pane;
    int64_t       last_update_check;            /* Unix seconds; 0: never */
} model_prefs;
const model_prefs *model_preferences(void);
void model_save_preferences(const model_prefs *p);

bool model_open_at_login(void);
/* Someone turned the login entry off in Windows' own settings; only they can turn it on again. */
bool model_login_blocked(void);
void model_set_open_at_login(bool on);
const char *model_pane_name(settings_pane pane);
settings_pane model_pane_from_name(const char *name);            /* PANE_COUNT when unknown */
char *model_diagnostics(void);                  /* free it */

/* Key capture for the shortcut recorder and the key viewer, for one view at a time. */
typedef enum { CAPTURE_NONE, CAPTURE_RECORDING, CAPTURE_VIEWING } capture_purpose;
typedef struct { char label[64]; bool down; int native; } capture_event;
#define CAPTURE_EVENTS 6
typedef void (*capture_done)(keyid key, unsigned mods, void *data);
void model_record(view *owner, int what, capture_done done, void *data);
void model_view_keys(view *owner);
void model_capture_stop(void);
capture_purpose model_capture(void);
bool model_recording(const view *owner, int what);     /* this view records, for this row */
view *model_capture_owner(void);
int  model_capture_events(const capture_event **out);  /* newest first */

/* ---- store.c: the config file ---- */
const char *store_path(void);                   /* the one in use, or where the first change makes one */
bool store_exists(void);
bool store_get(const char *key, char *out, int len);
void store_set(const char *key, const char *const *values, int n, bool now);
bool store_has_pending(void);
bool store_flush(void);
void store_ensure_file(void);                   /* a copy of the built-in one, to edit by hand */
bool store_reset(void);                         /* the built-in settings; the old file becomes config.bak */
void store_watch(void);
void store_file_changed(void);                  /* the watch noticed something */
#define UI_WM_FILE (WM_APP + 3)                 /* it says so with this message to ui_window() */
void store_format_number(double d, char *out, size_t len);

/* ---- updater.c ---- */
typedef enum {
    UPDATER_IDLE, UPDATER_CHECKING, UPDATER_CURRENT, UPDATER_AVAILABLE, UPDATER_DOWNLOADING, UPDATER_INSTALLING,
    UPDATER_CHECK_FAILED, UPDATER_FAILED
} updater_state;
void updater_start(void);
void updater_check(void);
void updater_install(void);
void updater_update_now(void);                  /* i3-mouse --update: check, then install if newer */
updater_state updater_now(void);
bool updater_busy(void);
const char *updater_version(void);              /* the newer version, "" when none is known */
const char *updater_status_line(void);
#define UI_WM_UPDATER (WM_APP + 4)              /* its thread has an answer */
void updater_answer(void *answer);

/* ---- install.c ---- */
bool install_done(void);                        /* this copy runs from the Programs folder */
/* Copies this program there, with its entries, and starts that copy. NULL when done, or why not. */
const char *install_now(bool start);
const char *install_program(void);              /* full path of the running program */
/* The version in a program's resources, "0.4.0", or "". */
void install_version_of(const wchar_t *path, char *out, size_t len);
/* This copy starts while an older one runs: asks whether to take its place. True
 * when it has: the older one is gone, and *go_on says whether this copy should
 * run now (otherwise the installed one was renewed and started). */
bool install_replaces(bool *go_on);
void install_refresh(void);                     /* after an update: Windows' list of apps shows the new version */
/* Starts `program` (NULL: this one), as administrator if asked, and quits this
 * copy; the new one waits until it is gone. False when it was not started, for
 * one because the user said no. */
bool install_restart(const char *program, bool admin);

#endif
