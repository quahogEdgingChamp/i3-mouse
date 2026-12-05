/* Writes settings into the config file. Changes are collected for a moment (a
 * slider sends dozens), checked by parsing, written atomically, and then the
 * engine reloads. External edits to the file are picked up too. The C twin of
 * ConfigStore in src/macos/ui/Model.swift. */
#ifndef I3M_UI_STORE_H
#define I3M_UI_STORE_H

#include <stdbool.h>
#include <stddef.h>

/* The file Settings writes: the one in use, $I3MOUSE_CONFIG, or
 * $XDG_CONFIG_HOME/i3-mouse/config (~/.config/i3-mouse/config). */
const char *store_path(void);
bool  store_file_exists(void);

/* The config as text: the file, or the built-in default when there is none.
 * NULL when the file exists but can't be read or is not UTF-8, so it is
 * never rewritten blindly. g_free the result. */
char *store_read_text(void);

/* The value of a top-level line ("speed", "set $toggle", "color grid"), from
 * the file or the built-in config. False when there is none. */
bool  store_get(const char *key, char *out, int outlen);

/* Queues new values for `key` (one line each; none removes it) and writes
 * them 350 ms after the last change, or at once when `now`. */
void  store_set(const char *key, const char *const *values, int nvalues, bool now);
bool  store_has_pending(void);

/* Writes every pending change now. False when nothing could be written: the
 * file is not UTF-8, the result would not parse, or the write failed (the
 * model's write_error says which). */
bool  store_flush(void);

/* Makes sure a config file exists to edit by hand: a copy of the built-in one. */
void  store_ensure_file(void);

/* Back to the built-in settings; the old file is kept next to it as config.bak.
 * False when it was refused (the model's write_error says why). */
bool  store_reset_to_defaults(void);

/* Reloads the engine when the file changes behind our back: watches the folder
 * (editors that save by replacing the file) and the file (those that write in
 * place). Safe to call again; it follows a new path. */
void  store_watch(void);

/* A number as the config writes it: "300", "0.2". */
void  store_format_number(double d, char *out, size_t len);

#endif
