/* i3-style configuration: settings, modes and key bindings. */
#ifndef I3M_CONFIG_H
#define I3M_CONFIG_H

#include <stdbool.h>
#include <stdint.h>

#include "keys.h"

#define MAX_MODES    16
#define MAX_BINDS    320
#define MAX_CMDS     4
#define MAX_MODTAPS  8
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
    double indicator_size;

    uint32_t color_indicator, color_indicator_drag, color_hint_bg, color_hint_fg,
             color_hint_typed, color_grid;   /* 0xRRGGBBAA */
} config;

/* Parse `text` into `out`. On failure returns false and writes a message
 * (with the line number) into err. `out` is only meaningful on success. */
bool config_parse(const char *text, config *out, char *err, int errlen);

int  config_mode_index(const config *c, const char *name);  /* -1 if unknown */
const binding *config_lookup(const config *c, int mode, keyid key, unsigned mods);

/* The built-in default configuration (config/default.conf, embedded at build time). */
extern const char *config_default_text(void);

#endif
