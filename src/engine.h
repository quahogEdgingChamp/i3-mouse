/* The portable part of i3-mouse: modes, bindings, motion, hints and grid. */
#ifndef I3M_ENGINE_H
#define I3M_ENGINE_H

#include <stdbool.h>

#include "config.h"

/* Loads the config (path NULL: the usual places, then the built-in default).
 * Returns false and fills err when the config does not parse; the engine then
 * runs on the built-in default and engine_last_error() says why. */
bool        engine_init(const char *config_path, bool verbose, char *err, int errlen);
/* Reads the config again (looking for a newly created file too, unless a path
 * was given). Keeps the old config on error. */
bool        engine_reload(void);
const char *engine_last_error(void);        /* "" when the config loaded fine */
void        engine_use_config(const config *c);
const config *engine_config(void);
void        engine_enter_mode(int mode);
int         engine_mode(void);
const char *engine_mode_name(void);
const char *engine_config_path(void);       /* "" when the built-in default is used */
void        engine_shutdown(void);          /* releases held buttons, hides overlay */
/* A key event; true when it must be swallowed. */
bool        engine_key(keyid key, unsigned mods, bool down, bool repeat);
void        engine_tick(double now);

/* Things a user interface may want to know about, reported to the listener. */
enum { ENGINE_EVENT_MODE, ENGINE_EVENT_HELP, ENGINE_EVENT_CONFIG };
void        engine_set_listener(void (*fn)(int event));

/* Releases keys the engine still thinks are held although the OS says they are
 * up: a key-up lost to Secure Input, the lock screen or sleep. */
void        engine_sync_keys(bool (*is_down)(keyid key));

/* Finds the config file to use: $I3MOUSE_CONFIG, $XDG_CONFIG_HOME/i3-mouse/config,
 * ~/.config/i3-mouse/config. Returns false when none exists. */
bool engine_find_config(char *out, int outlen);

#endif
