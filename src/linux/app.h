/* The contract between the Linux backend (x11.c) and the user interface
 * (ui/, GTK 4 and libadwaita): what the backend offers the windows and the tray
 * icon, and what the UI implements. The Linux twin of src/macos/app.h.
 *
 * Everything runs on the main thread, on the default GLib main context: the
 * backend adds its X connection, its ~120 Hz ticks, its signals and its D-Bus
 * watches there as GSources, and the UI runs the loop (ui_run). Every app_*
 * function is safe to call before the backend has started (as i3-mouse
 * --render-ui does); it then reports a neutral state. */
#ifndef I3M_LINUX_APP_H
#define I3M_LINUX_APP_H

#include <stdbool.h>

#include "../keys.h"

#define APP_ID "local.i3mouse"   /* D-Bus name, desktop file and icon name; the macOS bundle id */

/* ---- events: ENGINE_EVENT_* (engine.h) and these go to ui_event() ---- */
enum {
    APP_EVENT_STATUS = 100,      /* app_problem() changed */
    APP_EVENT_KEYBOARD_BUSY,     /* app_keyboard_busy() changed */
    APP_EVENT_PAUSED,            /* app_paused() changed */
    APP_EVENT_FRONT_APP,         /* app_front_app() or app_front_excluded() changed */
    APP_EVENT_CONFLICTS,         /* app_conflicts() changed */
    APP_EVENT_COMPOSITOR,        /* app_compositor() changed */
};

/* ---- implemented by the UI (ui/app.c, or ui_headless.c when built with UI=0) ---- */

/* Called before the backend starts. Registers the app on the session bus;
 * returns false when another copy already runs (it has been asked to show
 * itself, and this one should exit). */
bool ui_claim(void);
void ui_start(void);                  /* the backend runs: build the tray icon, open Welcome if needed */
int  ui_run(void);                    /* runs the main loop until ui_quit(); returns the exit status */
void ui_quit(void);                   /* writes pending settings, closes the windows, ends ui_run soon */
void ui_event(int event);

/* i3-mouse --mode NAME | --show WHAT | --pause | --resume | --quit: runs
 * `action` ("mode", "show", "pause", "resume", "quit") with `arg` (NULL for
 * none) in the copy that runs. Returns 0 when done, 1 when no copy runs. */
int  ui_remote(const char *action, const char *arg);

/* i3-mouse --show WHAT when no copy runs yet (the desktop file's Settings and
 * Help actions): this copy starts as usual and then shows WHAT, as the "show"
 * action does. Called before ui_claim. */
void ui_show_on_start(const char *what);

/* i3-mouse --render-ui DIR: every window, light and dark, as PNG files. Needs a
 * display (Xvfb will do) but not the backend. Returns the exit status. */
int  ui_render(const char *dir);

/* ---- implemented by the backend (x11.c) ---- */

/* "" while i3-mouse has the keyboard and pointer. Otherwise one sentence for
 * people, e.g. "This is a Wayland session. i3-mouse needs an X11 session.",
 * "Can't open the display :1.", "The X server has no XTEST extension.". */
const char *app_problem(void);

/* Another program holds the keyboard (a screen locker, a password prompt, a
 * game), so keys can't reach i3-mouse; the Linux face of macOS Secure Input.
 * Known only from a grab of ours that failed; clears once one succeeds. */
bool app_keyboard_busy(void);

/* A compositing manager runs, so the overlay is see-through. Without one it is
 * cut to shape, and the dimming around the grid is left out. */
bool app_compositor(void);

/* Activation chords of the default mode that another program already grabs
 * (an i3 bindsym, usually), written as the config writes them ("Super+m").
 * Fills up to max entries; returns how many there are. Such a chord only
 * works while a mode already holds the keyboard. */
int  app_conflicts(char (*out)[64], int max);

/* For the shortcut recorder: false when another program already grabs this
 * chord, so i3-mouse could not hear it. */
bool app_chord_free(keyid key, unsigned mods);

bool app_paused(void);
void app_set_paused(bool paused);     /* paused: every key goes to the apps */

/* The focused window's app: its WM_CLASS class ("firefox"), or "". */
const char *app_front_app(void);
/* It is listed with exclude_app, which on Linux names a WM_CLASS class or
 * instance, case ignored. */
bool app_front_excluded(void);
/* WM_CLASS classes of the windows open now, without duplicates or i3-mouse's
 * own, for choosing apps to exclude. Returns how many were written. */
int  app_open_apps(char (*out)[128], int max);

void app_enter_mode(const char *name);   /* "default" leaves every mode */

/* Key capture for the shortcut recorder and the key viewer: while fn is set,
 * every key event goes to fn instead of the engine; any mode is left first.
 * swallow true: the keyboard is grabbed, so the keys (even chords i3 binds)
 * reach no other app. swallow false: keys are only watched and still reach
 * the apps. mods holds the MOD_* bits held at the time; native is the X
 * keycode. */
typedef void (*app_key_fn)(keyid key, unsigned mods, bool down, int native);
void app_capture_keys(app_key_fn fn, bool swallow);

/* The cheat sheet: every key of the current mode, in a corner of the display
 * with the pointer, above all windows and never taking focus. It follows mode
 * and config changes while shown. */
void app_cheat_sheet(bool show);
bool app_cheat_sheet_visible(void);

double app_scale(void);               /* device pixels per point: Xft.dpi / 96, at least 1 */
const char *app_log_path(void);       /* where stderr goes when not started from a terminal, or "" */
int  app_doctor(void);                /* i3-mouse --doctor: what the backend sees, on stdout */
const char *app_version(void);
void app_quit(void);                  /* leaves modes, releases buttons, ends the app */

#endif
