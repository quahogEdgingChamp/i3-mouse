/* i3-style configuration: settings, modes and key bindings. */
#ifndef I3M_CONFIG_H
#define I3M_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "keys.h"

#define MAX_MODES    16
#define MAX_BINDS    320
#define MAX_CMDS     4
#define MAX_MODTAPS  8
#define MAX_EXCLUDES 32
#define MODE_DEFAULT 0

typedef enum {
    CMD_NONE,
    CMD_MODE,    /* arg: mode index */
    CMD_MOVE,    /* arg: dir; held */
    CMD_SCROLL,  /* arg: dir; held */
    CMD_SPEED,   /* arg: SPEED_*; held */
    CMD_CLICK,   /* arg: BTN_* */
    CMD_DRAG,    /* arg: BTN_* (toggles a held button) */
    CMD_CENTER,  /* warp to the centre of the current screen */
    CMD_SCREEN,  /* arg: +1 next / -1 previous */
    CMD_GRID,    /* arg: GRID_* */
    CMD_HINT,    /* arg: HINT_* */
    CMD_RELOAD,
    CMD_HELP,    /* show or hide the cheat sheet */
    CMD_NOP,
} cmd_type;

enum { DIR_LEFT, DIR_RIGHT, DIR_UP, DIR_DOWN };
enum { BTN_LEFT, BTN_RIGHT, BTN_MIDDLE };
enum { SPEED_SLOW, SPEED_FAST };
enum { GRID_LEFT, GRID_RIGHT, GRID_UP, GRID_DOWN, GRID_UNDO, GRID_RESET };
enum { HINT_UNDO };

typedef struct { cmd_type type; int arg; } command;

typedef struct {
    int      mode;
    keyid    key;
    unsigned mods;
    int      ncmds;
    command  cmds[MAX_CMDS];
} binding;

typedef struct {
    char    modes[MAX_MODES][32];
    bool    mode_defined[MAX_MODES];
    int     nmodes;
    binding binds[MAX_BINDS];
    int     nbinds;
    struct { keyid mod, as; } modtaps[MAX_MODTAPS];
    int     nmodtaps;

    /* pointer motion, in screen points (logical pixels) */
    double   speed, max_speed, acceleration, step;
    double   fast_multiplier, slow_multiplier;
    unsigned fast_modifier, slow_modifier;
    /* scrolling, in points */
    double   scroll_speed, scroll_max_speed, scroll_acceleration, scroll_step;
    bool     scroll_invert;
    /* unbound chords holding any of these modifiers reach the focused app */
    unsigned passthrough;

    char   hint_chars[64];
    double hint_spacing, hint_font_size;
    int    hint_then;        /* mode entered after a hint is picked */
    bool   hint_click;       /* click where the hint jumped to */
    double idle_timeout;     /* seconds without a key before a mode ends; 0 = never */
    double indicator_size;

    /* apps that keep every key while focused (bundle ids on macOS) */
    char   exclude_apps[MAX_EXCLUDES][128];
    int    nexclude_apps;

    uint32_t color_indicator, color_indicator_drag, color_hint_bg, color_hint_fg,
             color_hint_typed, color_grid;   /* 0xRRGGBBAA */
} config;

/* Parse `text` into `out`. On failure returns false and writes a message
 * (with the line number) into err. `out` is only meaningful on success. */
bool config_parse(const char *text, config *out, char *err, int errlen);

int  config_mode_index(const config *c, const char *name);  /* -1 if unknown */
const binding *config_lookup(const config *c, int mode, keyid key, unsigned mods);

/* A config file's bytes as UTF-8 text, malloc'd: drops a byte order mark, and
 * converts UTF-16, which PowerShell 5 writes for `>` and Notepad can save.
 * NULL when out of memory. */
char *config_decode(const char *data, size_t len);

/* ---- editing config text, for a settings window ----
 * `key` names a top-level directive, plus the first argument for "color" and
 * "set": "speed", "color grid", "set $toggle", "exclude_app". Lines inside mode
 * blocks are never touched. */

/* Copies the value of the first top-level `key` line into out (quotes removed).
 * Returns false when there is none. */
bool  config_get(const char *text, const char *key, char *out, int outlen);

/* Returns a malloc'd copy of text in which the top-level `key` lines hold
 * `values`, one per line, keeping comments, alignment and all other lines.
 * Existing lines are reused in order and surplus ones removed; missing ones go
 * after the last existing one, or before the first mode block when there is
 * none. nvalues 0 removes the key. NULL when out of memory. */
char *config_edit(const char *text, const char *key, const char *const *values, int nvalues);

/* The built-in default configuration (config/default.conf, embedded at build time). */
extern const char *config_default_text(void);

#endif
