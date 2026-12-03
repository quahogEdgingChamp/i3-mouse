/* The contract between the macOS backend (macos.m, Objective-C) and the user
 * interface (the Swift files in ui/): what the backend offers the windows and the menu, and
 * the two functions the Swift side implements. Everything runs on the main
 * thread. */
#ifndef I3M_APP_H
#define I3M_APP_H

#include <stdbool.h>

#include "../keys.h"

/* ---- events: ENGINE_EVENT_* (engine.h) and these go to ui_event() ---- */
enum {
    APP_EVENT_PERMISSION = 100,  /* app_trusted() changed */
    APP_EVENT_SECURE_INPUT,      /* app_secure_input() changed */
    APP_EVENT_PAUSED,            /* app_paused() changed */
    APP_EVENT_REOPEN,            /* the app was opened again (Spotlight, Finder, a second launch) */
};

/* ---- implemented in Swift (ui/App.swift) ---- */
void ui_start(void);                  /* NSApp exists; build the menu bar item */
void ui_event(int event);
void ui_render(const char *dir);      /* i3-mouse --render-ui DIR: windows to PNG */
void ui_doctor(void);                 /* i3-mouse --doctor: diagnostics on stdout */

/* ---- implemented by the backend (macos.m) ---- */
bool app_trusted(void);               /* Accessibility granted and the key tap running */
void app_request_permission(void);    /* system prompt the first time, then the settings pane */
void app_open_permission_pane(void);

bool app_paused(void);
void app_set_paused(bool paused);     /* paused: every key goes to the apps */

bool        app_secure_input(void);   /* Secure Event Input hides the keyboard from us */
const char *app_secure_input_owner(void);  /* name of the app that holds it, or "" */

const char *app_front_app(void);      /* bundle id of the frontmost app, or "" */
bool        app_front_excluded(void); /* it is listed with exclude_app */

void app_enter_mode(const char *name);/* "default" leaves every mode */

/* Key capture for the shortcut recorder and the key viewer: while fn is set,
 * every key event goes to fn instead of the engine; swallow keeps them from
 * the apps. mods holds the MOD_* bits held at the time. */
typedef void (*app_key_fn)(keyid key, unsigned mods, bool down, int native);
void app_capture_keys(app_key_fn fn, bool swallow);

const char *app_version(void);
void        app_quit(void);

#endif
