/* The contract between the Windows backend (win.c) and the user interface
 * (ui/): what the backend offers the windows and the tray icon, and what the UI
 * implements. The Windows twin of src/linux/app.h.
 *
 * Two threads. The engine, the keyboard hook and the overlay live on a thread
 * of their own that does nothing slow, because Windows waits for the hook on
 * every key of every program and drops a hook that answers late. The UI runs
 * on the main thread. Every app_* function is for the UI thread: it runs its
 * work on the engine's thread and waits for it. Events and captured keys come
 * back as messages, so ui_event and app_key_fn run on the UI thread too. All
 * of them are safe to call before the backend has started (as --render-ui
 * does); they then report a neutral state. */
#ifndef I3M_WINDOWS_APP_H
#define I3M_WINDOWS_APP_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../config.h"
#include "../keys.h"

#define APP_ID "local.i3mouse"   /* window class, mutex and AppUserModelID; the macOS bundle id */

/* ---- events: ENGINE_EVENT_* (engine.h) and these go to ui_event() ---- */
enum {
    APP_EVENT_STATUS = 100,      /* app_problem() changed */
    APP_EVENT_BLOCKED,           /* app_blocked_by() changed */
    APP_EVENT_PAUSED,            /* app_paused() changed */
    APP_EVENT_FRONT_APP,         /* app_front_app() or app_front_excluded() changed */
    APP_EVENT_DISPLAYS,          /* displays or their scale changed */
};

/* ---- implemented by the UI (ui/app.c) ---- */

/* Called before the backend starts. False when another copy already runs (it has
 * been asked to show itself, and this one should exit). */
bool ui_claim(void);
void ui_start(void);                  /* the backend runs: add the tray icon, open Welcome if needed */
int  ui_run(void);                    /* the main thread's message loop until ui_quit(); the exit status */
void ui_quit(void);                   /* writes pending settings, closes the windows, ends ui_run */
void ui_event(int event);

/* i3-mouse --mode NAME | --show WHAT | --pause | --resume | --quit | --update:
 * runs `action` with `arg` (NULL for none) in the copy that runs. Returns 0
 * when done, 1 when no copy runs, 2 when that copy can't be reached (it runs as
 * administrator and this one doesn't). */
int  ui_remote(const char *action, const char *arg);
void ui_show_on_start(const char *what);   /* --show WHAT when no copy runs yet */

int  ui_render(const char *dir);      /* --render-ui DIR: every window as PNG files; exit status */
int  ui_install(void);                /* --install: into the user's Programs folder, with a Start menu entry */
void ui_wait_for(const char *pid);    /* --after PID: a restart; waits until the copy before is gone */
int  ui_uninstall(void);              /* --uninstall: removes what --install made; the config stays */

/* ---- implemented by the backend ---- */

/* First thing in main: a program without a console of its own still answers in
 * the terminal it was started from. */
void app_console(void);
extern bool app_log_to_terminal;      /* -v: log to that terminal, not to the log file */

/* "" while i3-mouse works; otherwise one sentence for people. */
const char *app_problem(void);

/* A program that runs as administrator is in front, so Windows keeps the
 * keyboard from i3-mouse (UIPI): the Windows face of macOS Secure Input. Its
 * name ("Taskmgr.exe"), or "". */
const char *app_blocked_by(void);
bool app_is_admin(void);              /* this copy runs as administrator, so nothing blocks it */

bool app_paused(void);
void app_set_paused(bool paused);     /* paused: every key goes to the apps */

/* The program in front, by its file name ("firefox.exe"), or "". */
const char *app_front_app(void);
/* It is listed with exclude_app, which on Windows names a program file, with or
 * without .exe, case ignored. */
bool app_front_excluded(void);
/* File names of the programs with a window open now, without duplicates or
 * i3-mouse itself, and their window titles. Returns how many were written. */
typedef struct { char exe[128], title[128]; } app_open;
int  app_open_apps(app_open *out, int max);

/* The engine, as the UI thread may see it: a copy, renewed by app_sync. */
void app_sync(void);
const config *app_config(void);
const char *app_mode(void);
const char *app_config_path(void);    /* "" for the built-in config */
const char *app_config_error(void);
bool app_reload(void);

void app_enter_mode(const char *name);   /* "default" leaves every mode */

/* Key capture for the shortcut recorder and the key viewer: while fn is set,
 * every key event goes to fn instead of the engine; any mode is left first.
 * swallow true: the keys reach no other app, not even Win chords. swallow false:
 * they are only watched. mods holds the MOD_* bits held at the time; native is
 * the scan code, plus 0x100 for an extended key. */
typedef void (*app_key_fn)(keyid key, unsigned mods, bool down, int native);
void app_capture_keys(app_key_fn fn, bool swallow);

void app_cheat_sheet(bool show);      /* every key of the current mode, in a corner of the display */
bool app_cheat_sheet_visible(void);

const char *app_log_path(void);       /* where stderr goes when not started from a terminal, or "" */
int  app_displays(char *out, size_t len);   /* one line per display, for diagnostics; how many */
void app_windows_version(char *out, size_t len);   /* "Windows 11 25H2 (build 26200.1)" */
int  app_doctor(void);                /* i3-mouse --doctor: what the backend sees, on stdout */
const char *app_version(void);
void app_quit(void);                  /* leaves modes, releases buttons, ends the app */

/* Messages the backend posts to the UI's window (ui/app.c registers it). */
void app_ui_window(void *hwnd);
#define APP_WM_EVENT (0x0400 + 1)     /* WM_USER + 1: wParam the event */
#define APP_WM_KEY   (0x0400 + 2)     /* a captured key: hand wParam and lParam to app_captured_key */
void app_captured_key(uintptr_t w, intptr_t l);

#endif
