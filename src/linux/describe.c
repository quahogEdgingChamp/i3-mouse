/* STUB, replaced by the describe/draw piece: just enough to link. */
#include "describe.h"

#include <stdio.h>
#include <string.h>

const char *describe_key(keyid k) { const char *n = key_name(k); return n ? n : "?"; }

void describe_chord(keyid k, unsigned mods, char *out, size_t len)
{
    describe_config_chord(k, mods, out, len);
}

int describe_chord_parts(keyid k, unsigned mods, char out[][32], int max)
{
    if (max < 1) return 0;
    snprintf(out[0], 32, "%s", describe_key(k));
    (void)mods;
    return 1;
}

void describe_config_chord(keyid k, unsigned mods, char *out, size_t len)
{
    snprintf(out, len, "%s%s%s%s%s", mods & MOD_SUPER ? "Super+" : "", mods & MOD_CTRL ? "Ctrl+" : "",
             mods & MOD_ALT ? "Alt+" : "", mods & MOD_SHIFT ? "Shift+" : "", describe_key(k));
}

const char *describe_modifier(unsigned bits)
{
    switch (bits) {
    case MOD_SHIFT: return "Shift";
    case MOD_CTRL: return "Ctrl";
    case MOD_ALT: return "Alt";
    case MOD_SUPER: return "Super";
    default: return "None";
    }
}

void describe_mode_title(const char *mode, char *out, size_t len) { snprintf(out, len, "%s", mode); }

const char *describe_mode_name(const config *c, int index)
{
    return index >= 0 && index < c->nmodes ? c->modes[index] : "?";
}

int describe_rows(const config *c, int mode, describe_row *out, int max)
{
    int n = 0;
    for (int i = 0; i < c->nbinds && n < max; i++) {
        if (c->binds[i].mode != mode) continue;
        memset(&out[n], 0, sizeof out[n]);
        describe_chord(c->binds[i].key, c->binds[i].mods, out[n].keys[0], sizeof out[n].keys[0]);
        out[n].nkeys = 1;
        snprintf(out[n].action, sizeof out[n].action, "command %d", c->binds[i].cmds[0].type);
        out[n].group = "Other";
        n++;
    }
    return n;
}

bool describe_activation(const config *c, const char *mode, keyid *key, unsigned *mods)
{
    int target = config_mode_index(c, mode);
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
