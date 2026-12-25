/* Keys, chords and bindings as people read them on Linux and Windows. The twin
 * of src/macos/ui/Keys.swift: the same wording and grouping, but modifiers are
 * words ("Super+Shift+M") because PC keyboards print words, not glyphs. The
 * Windows app builds this file too, where Super reads "Win". */
#include "describe.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#define SUPER "Win"
#else
#define SUPER "Super"
#endif

/* The label printed on each key. */
static const char *const LABELS[KEY_COUNT] = {
    [KEY_A] = "A", [KEY_B] = "B", [KEY_C] = "C", [KEY_D] = "D", [KEY_E] = "E", [KEY_F] = "F", [KEY_G] = "G",
    [KEY_H] = "H", [KEY_I] = "I", [KEY_J] = "J", [KEY_K] = "K", [KEY_L] = "L", [KEY_M] = "M", [KEY_N] = "N",
    [KEY_O] = "O", [KEY_P] = "P", [KEY_Q] = "Q", [KEY_R] = "R", [KEY_S] = "S", [KEY_T] = "T", [KEY_U] = "U",
    [KEY_V] = "V", [KEY_W] = "W", [KEY_X] = "X", [KEY_Y] = "Y", [KEY_Z] = "Z",
    [KEY_0] = "0", [KEY_1] = "1", [KEY_2] = "2", [KEY_3] = "3", [KEY_4] = "4",
    [KEY_5] = "5", [KEY_6] = "6", [KEY_7] = "7", [KEY_8] = "8", [KEY_9] = "9",
    [KEY_MINUS] = "-", [KEY_EQUAL] = "=", [KEY_LBRACKET] = "[", [KEY_RBRACKET] = "]", [KEY_BACKSLASH] = "\\",
    [KEY_SEMICOLON] = ";", [KEY_APOSTROPHE] = "'", [KEY_GRAVE] = "`",
    [KEY_COMMA] = ",", [KEY_PERIOD] = ".", [KEY_SLASH] = "/",
    [KEY_SPACE] = "Space", [KEY_RETURN] = "Enter", [KEY_TAB] = "Tab", [KEY_BACKSPACE] = "Backspace",
    [KEY_ESCAPE] = "Esc", [KEY_DELETE] = "Delete",
    [KEY_LEFT] = "←", [KEY_RIGHT] = "→", [KEY_UP] = "↑", [KEY_DOWN] = "↓",
    [KEY_HOME] = "Home", [KEY_END] = "End", [KEY_PAGEUP] = "PgUp", [KEY_PAGEDOWN] = "PgDn",
    [KEY_F1] = "F1", [KEY_F2] = "F2", [KEY_F3] = "F3", [KEY_F4] = "F4", [KEY_F5] = "F5", [KEY_F6] = "F6",
    [KEY_F7] = "F7", [KEY_F8] = "F8", [KEY_F9] = "F9", [KEY_F10] = "F10", [KEY_F11] = "F11", [KEY_F12] = "F12",
    [KEY_LSHIFT] = "Left Shift", [KEY_RSHIFT] = "Right Shift",
    [KEY_LCTRL] = "Left Ctrl", [KEY_RCTRL] = "Right Ctrl",
    [KEY_LALT] = "Left Alt", [KEY_RALT] = "Right Alt",
    [KEY_LSUPER] = "Left " SUPER, [KEY_RSUPER] = "Right " SUPER,
    [KEY_CAPSLOCK] = "Caps Lock",
};

const char *describe_key(keyid k)
{
    return k > KEY_NONE && k < KEY_COUNT && LABELS[k] ? LABELS[k] : "?";
}

/* What Shift+key types on a US board, for the keys people bind that way. */
static const char *shifted_symbol(keyid k)
{
    switch (k) {
    case KEY_SLASH:     return "?";
    case KEY_1:         return "!";
    case KEY_SEMICOLON: return ":";
    case KEY_EQUAL:     return "+";
    case KEY_MINUS:     return "_";
    default:            return NULL;
    }
}

static const struct { unsigned bit; const char *word; } MOD_ORDER[] = {
    {MOD_SUPER, SUPER}, {MOD_CTRL, "Ctrl"}, {MOD_ALT, "Alt"}, {MOD_SHIFT, "Shift"},
};
#define NMODS ((int)(sizeof MOD_ORDER / sizeof MOD_ORDER[0]))

int describe_chord_parts(keyid k, unsigned mods, char out[][32], int max)
{
    const char *shifted = (mods & MOD_SHIFT) ? shifted_symbol(k) : NULL;
    if (shifted) mods &= ~(unsigned)MOD_SHIFT;   /* "Shift+/" reads better as "?" */
    int n = 0;
    for (int i = 0; i < NMODS && n < max; i++)
        if (mods & MOD_ORDER[i].bit) snprintf(out[n++], 32, "%s", MOD_ORDER[i].word);
    if (n < max) snprintf(out[n++], 32, "%s", shifted ? shifted : describe_key(k));
    return n;
}

void describe_chord(keyid k, unsigned mods, char *out, size_t len)
{
    char parts[DESCRIBE_MAX_PARTS][32];
    int n = describe_chord_parts(k, mods, parts, DESCRIBE_MAX_PARTS);
    size_t used = 0;
    if (len == 0) return;
    out[0] = '\0';
    for (int i = 0; i < n && used + 1 < len; i++) {
        int w = snprintf(out + used, len - used, "%s%s", i ? "+" : "", parts[i]);
        used += w < 0 ? 0 : (size_t)w;
    }
}

void describe_config_chord(keyid k, unsigned mods, char *out, size_t len)
{
    snprintf(out, len, "%s%s%s%s%s", mods & MOD_SUPER ? "Super+" : "", mods & MOD_CTRL ? "Ctrl+" : "",
             mods & MOD_ALT ? "Alt+" : "", mods & MOD_SHIFT ? "Shift+" : "", key_name(k));
}

const char *describe_modifier(unsigned bits)
{
    for (int i = 0; i < NMODS; i++)
        if (bits == MOD_ORDER[i].bit) return MOD_ORDER[i].word;
    return "None";
}

void describe_mode_title(const char *mode, char *out, size_t len)
{
    static const struct { const char *name, *title; } TITLES[] = {
        {"default", "Typing"}, {"normal", "Mouse mode"}, {"hint", "Hint mode"},
        {"grid", "Grid mode"}, {"scroll", "Scroll mode"},
    };
    if (len == 0) return;
    for (size_t i = 0; i < sizeof TITLES / sizeof TITLES[0]; i++)
        if (!strcmp(mode, TITLES[i].name)) {
            snprintf(out, len, "%s", TITLES[i].title);
            return;
        }
    snprintf(out, len, "%s", mode);
    out[0] = (char)toupper((unsigned char)out[0]);
}

const char *describe_mode_name(const config *c, int index)
{
    return index >= 0 && index < c->nmodes ? c->modes[index] : "?";
}

/* ---- rows ---- */

static const char *const GROUPS[] = {"Hints", "Move", "Click", "Scroll", "Grid", "Modes", "Other"};
#define NGROUPS ((int)(sizeof GROUPS / sizeof GROUPS[0]))

static const char *const DIRS[] = {"left", "right", "up", "down"};
static const char *const BUTTONS[] = {"Left", "Right", "Middle"};
static const char *const GRID_STEPS[] = {"Keep the left half", "Keep the right half", "Keep the top half",
                                         "Keep the bottom half", "Undo the last step", "Start over"};

/* Index with a fallback, so a bad argument cannot read past a table. */
static const char *pick(const char *const *table, int count, int i, const char *fallback)
{
    return i >= 0 && i < count ? table[i] : fallback;
}
#define PICK(table, i, fallback) pick(table, (int)(sizeof(table) / sizeof((table)[0])), i, fallback)

/* What one command does in words; returns the group its row is filed under. */
static const char *describe_command(const config *c, command cmd, char *out, size_t len)
{
    switch (cmd.type) {
    case CMD_MODE: {
        const char *name = describe_mode_name(c, cmd.arg);
        if (!strcmp(name, "default"))
            snprintf(out, len, "Back to typing");
        else
            describe_mode_title(name, out, len);
        return "Modes";
    }
    case CMD_MOVE:   snprintf(out, len, "Move %s", PICK(DIRS, cmd.arg, "")); return "Move";
    case CMD_SCROLL: snprintf(out, len, "Scroll %s", PICK(DIRS, cmd.arg, "")); return "Scroll";
    case CMD_SPEED:
        snprintf(out, len, "%s", cmd.arg == SPEED_FAST ? "Faster while held" : "Slower while held");
        return "Move";
    case CMD_CLICK:  snprintf(out, len, "%s click", PICK(BUTTONS, cmd.arg, "Left")); return "Click";
    case CMD_DRAG: {
        char button[16];
        snprintf(button, sizeof button, "%s", PICK(BUTTONS, cmd.arg, "Left"));
        button[0] = (char)tolower((unsigned char)button[0]);
        snprintf(out, len, "Hold %s button (drag)", button);
        return "Click";
    }
    case CMD_CENTER: snprintf(out, len, "Centre of the screen"); return "Move";
    case CMD_SCREEN: snprintf(out, len, "%s", cmd.arg > 0 ? "Next display" : "Previous display"); return "Move";
    case CMD_GRID:   snprintf(out, len, "%s", PICK(GRID_STEPS, cmd.arg, "Grid")); return "Grid";
    case CMD_HINT:   snprintf(out, len, "Delete a typed letter"); return "Hints";
    case CMD_RELOAD: snprintf(out, len, "Reload the config"); return "Other";
    case CMD_HELP:   snprintf(out, len, "Show these keys"); return "Other";
    case CMD_NOP:    snprintf(out, len, "Nothing"); return "Other";
    default:         out[0] = '\0'; return "Other";
    }
}

/* The words for a whole binding, "Left click, then back to typing": commands
 * after the first start with a lower-case letter. The group is the first one's. */
static const char *describe_binding(const config *c, const binding *b, char *out, size_t len)
{
    const char *group = "Other";
    size_t used = 0;
    out[0] = '\0';
    for (int i = 0; i < b->ncmds && used + 1 < len; i++) {
        char part[96];
        const char *g = describe_command(c, b->cmds[i], part, sizeof part);
        if (i == 0)
            group = g;
        else
            part[0] = (char)tolower((unsigned char)part[0]);
        int w = snprintf(out + used, len - used, "%s%s", i ? ", then " : "", part);
        used += w < 0 ? 0 : (size_t)w;
    }
    return group;
}

static int group_rank(const char *group)
{
    for (int i = 0; i < NGROUPS; i++)
        if (!strcmp(group, GROUPS[i])) return i;
    return NGROUPS;
}

/* Stable insertion sort by group, so the config order survives inside a group. */
static void sort_by_group(describe_row *rows, int n)
{
    for (int i = 1; i < n; i++) {
        describe_row held = rows[i];
        int rank = group_rank(held.group), j = i;
        while (j > 0 && group_rank(rows[j - 1].group) > rank) {
            rows[j] = rows[j - 1];
            j--;
        }
        rows[j] = held;
    }
}

int describe_rows(const config *c, int mode, describe_row *out, int max)
{
    int n = 0;
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        if (b->mode != mode || b->ncmds <= 0) continue;
        char action[sizeof out[0].action];
        const char *group = describe_binding(c, b, action, sizeof action);

        describe_row *row = NULL;
        for (int r = 0; r < n && !row; r++)
            if (!strcmp(out[r].group, group) && !strcmp(out[r].action, action)) row = &out[r];
        if (!row) {
            if (n == max) continue;
            row = &out[n++];
            memset(row, 0, sizeof *row);
            snprintf(row->action, sizeof row->action, "%s", action);
            row->group = group;
        }
        if (row->nkeys < DESCRIBE_MAX_KEYS)
            describe_chord(b->key, b->mods, row->keys[row->nkeys++], sizeof row->keys[0]);
        else
            row->nmore++;
    }
    sort_by_group(out, n);
    return n;
}

bool describe_activation(const config *c, const char *mode, keyid *key, unsigned *mods)
{
    int target = config_mode_index(c, mode);
    if (target < 0) return false;
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        if (b->mode == MODE_DEFAULT && b->ncmds > 0 && b->cmds[0].type == CMD_MODE && b->cmds[0].arg == target) {
            *key = b->key;
            *mods = b->mods;
            return true;
        }
    }
    return false;
}
