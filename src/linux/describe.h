/* Keys, chords and bindings as people read them on Linux: "Super+M", "Space",
 * "Move left". The cheat sheet overlay, Help and Settings all use these, so a
 * key reads the same everywhere. The Linux twin of src/macos/ui/Keys.swift:
 * modifiers are words (Super, Ctrl, Alt, Shift), not Apple's glyphs. */
#ifndef I3M_DESCRIBE_H
#define I3M_DESCRIBE_H

#include <stdbool.h>
#include <stddef.h>

#include "../config.h"

#define DESCRIBE_MAX_KEYS  4
#define DESCRIBE_MAX_PARTS 5

/* One line of a cheat sheet: every chord that does the same thing, and what it does. */
typedef struct {
    char        keys[DESCRIBE_MAX_KEYS][32];  /* display chords, e.g. "H", "←", "Shift+O" */
    int         nkeys;                        /* how many keys[] hold */
    int         nmore;                        /* chords for this action left out of keys[] */
    char        action[128];                  /* "Move left", "Left click, then back to typing" */
    const char *group;                        /* "Hints", "Move", "Click", "Scroll", "Grid", "Modes" or "Other" */
} describe_row;

/* The label on a key: "M", "5", "Space", "Enter", "Esc", "Tab", "Backspace",
 * "Delete", "←", "Home", "PgUp", "F5", "Caps Lock", and for modifiers by side
 * "Left Shift", "Right Ctrl", "Right Alt", "Left Super". Never NULL. */
const char *describe_key(keyid k);

/* A chord for display: "Super+Shift+M", "Ctrl+Alt+Esc". Modifiers in the order
 * Super, Ctrl, Alt, Shift, without sides. Shift with slash, 1, semicolon,
 * equal or minus reads as the shifted symbol ("?", "!", ":", "+", "_"). */
void describe_chord(keyid k, unsigned mods, char *out, size_t len);

/* The same chord as separate keycaps: {"Super", "Shift", "M"}. Returns how many. */
int  describe_chord_parts(keyid k, unsigned mods, char out[][32], int max);

/* As the config file writes it: "Super+Shift+m". */
void describe_config_chord(keyid k, unsigned mods, char *out, size_t len);

/* "None", "Shift", "Ctrl", "Alt" or "Super" for one MOD_* bit (or 0). */
const char *describe_modifier(unsigned bits);

/* Friendly mode names: "Typing" for default, "Mouse mode" for normal, "Hint
 * mode", "Grid mode", "Scroll mode"; other names with a capital first letter. */
void describe_mode_title(const char *mode, char *out, size_t len);

/* The name of mode `index` in c ("normal"), or "?" when out of range. */
const char *describe_mode_name(const config *c, int index);

/* The bindings of mode `mode`: chords that do the same merged into one row,
 * rows in the order Hints, Move, Click, Scroll, Grid, Modes, Other, and in
 * config order within a group. Chained commands read "Left click, then back
 * to typing". Returns how many rows were written (at most max). */
int  describe_rows(const config *c, int mode, describe_row *out, int max);

/* The chord of the default mode that enters `mode` (its first command is
 * `mode <name>`). False when there is none. */
bool describe_activation(const config *c, const char *mode, keyid *key, unsigned *mods);

#endif
