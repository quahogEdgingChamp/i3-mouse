#include "config.h"

#include <ctype.h>
#include <stddef.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define MAX_VARS 32
#define LINE_MAX_LEN 1024

typedef struct {
    config *c;
    int     line;
    int     cur_mode;
    char   *err;
    int     errlen;
    bool    failed;
    struct { char name[32]; char value[128]; } vars[MAX_VARS];
    int     nvars;
    char    hint_then[32];
} parser;

static void fail(parser *p, const char *fmt, ...)
{
    if (p->failed) return;
    p->failed = true;
    int n = snprintf(p->err, (size_t)p->errlen, "line %d: ", p->line);
    if (n < 0 || n >= p->errlen) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(p->err + n, (size_t)(p->errlen - n), fmt, ap);
    va_end(ap);
}

static char *trim(char *s)
{
    while (isspace((unsigned char)*s)) s++;
    char *e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) *--e = 0;
    return s;
}

static char *unquote(char *s)
{
    size_t n = strlen(s);
    if (n >= 2 && ((s[0] == '"' && s[n - 1] == '"') || (s[0] == '\'' && s[n - 1] == '\''))) {
        s[n - 1] = 0;
        return s + 1;
    }
    return s;
}

/* Splits off the next whitespace-separated word; returns NULL at end. */
static char *word(char **s)
{
    char *p = *s;
    while (isspace((unsigned char)*p)) p++;
    if (!*p) return NULL;
    char *start = p;
    if (*p == '"') {
        p++;
        while (*p && *p != '"') p++;
        if (*p) p++;
    } else {
        while (*p && !isspace((unsigned char)*p)) p++;
    }
    if (*p) *p++ = 0;
    *s = p;
    return start;
}

/* "#" starts a comment when it begins the line or follows whitespace and is
 * itself followed by whitespace or the end ("#4cc3bc" is a colour, not a comment). */
static void strip_comment(char *s)
{
    for (char *p = s; *p; p++) {
        if (*p != '#') continue;
        bool after_ws = p == s || isspace((unsigned char)p[-1]);
        bool before_ws = !p[1] || isspace((unsigned char)p[1]);
        if (after_ws && before_ws) { *p = 0; return; }
    }
}

static void substitute_vars(parser *p, char *line)
{
    char buf[LINE_MAX_LEN];
    for (int pass = 0; pass < 4 && strchr(line, '$'); pass++) {
        size_t o = 0;
        for (char *s = line; *s && o < sizeof buf - 1;) {
            int best = -1;
            size_t best_len = 0;
            if (*s == '$')
                for (int i = 0; i < p->nvars; i++) {
                    size_t n = strlen(p->vars[i].name);
                    if (n > best_len && !strncmp(s, p->vars[i].name, n)) { best = i; best_len = n; }
                }
            if (best >= 0) {
                for (const char *v = p->vars[best].value; *v && o < sizeof buf - 1;) buf[o++] = *v++;
                s += best_len;
            } else {
                buf[o++] = *s++;
            }
        }
        buf[o] = 0;
        strcpy(line, buf);
    }
}

int config_mode_index(const config *c, const char *name)
{
    for (int i = 0; i < c->nmodes; i++)
        if (!strcmp(c->modes[i], name)) return i;
    return -1;
}

static int mode_ref(parser *p, const char *name)
{
    if (!strcmp(name, "exit")) name = "default";
    int i = config_mode_index(p->c, name);
    if (i >= 0) return i;
    if (p->c->nmodes >= MAX_MODES) { fail(p, "too many modes"); return 0; }
    if (strlen(name) >= sizeof p->c->modes[0]) { fail(p, "mode name too long: %s", name); return 0; }
    i = p->c->nmodes++;
    strcpy(p->c->modes[i], name);
    return i;
}

static int pick(parser *p, const char *what, const char *val, const char *const *names, int n)
{
    if (val)
        for (int i = 0; i < n; i++)
            if (!strcasecmp(val, names[i])) return i;
    fail(p, "%s: expected one of", what);
    for (int i = 0; i < n; i++) {
        size_t l = strlen(p->err);
        snprintf(p->err + l, (size_t)p->errlen - l, " %s", names[i]);
    }
    return 0;
}

static const char *const DIRS[]    = {"left", "right", "up", "down"};
static const char *const BUTTONS[] = {"left", "right", "middle"};
static const char *const SPEEDS[]  = {"slow", "fast"};
static const char *const GRIDS[]   = {"left", "right", "up", "down", "undo", "reset"};

static bool parse_command(parser *p, char *text, command *out)
{
    char *s = text;
    char *name = word(&s);
    char *arg = word(&s);
    if (!name) { fail(p, "empty command"); return false; }

    if (!strcmp(name, "mode")) {
        if (!arg) { fail(p, "mode: missing mode name"); return false; }
        *out = (command){CMD_MODE, mode_ref(p, unquote(arg))};
    } else if (!strcmp(name, "exit")) {
        *out = (command){CMD_MODE, MODE_DEFAULT};
    } else if (!strcmp(name, "move")) {
        *out = (command){CMD_MOVE, pick(p, "move", arg, DIRS, 4)};
    } else if (!strcmp(name, "scroll")) {
        *out = (command){CMD_SCROLL, pick(p, "scroll", arg, DIRS, 4)};
    } else if (!strcmp(name, "speed")) {
        *out = (command){CMD_SPEED, pick(p, "speed", arg, SPEEDS, 2)};
    } else if (!strcmp(name, "click")) {
        *out = (command){CMD_CLICK, arg ? pick(p, "click", arg, BUTTONS, 3) : BTN_LEFT};
    } else if (!strcmp(name, "drag")) {
        if (arg && !strcmp(arg, "toggle")) arg = word(&s);
        *out = (command){CMD_DRAG, arg ? pick(p, "drag", arg, BUTTONS, 3) : BTN_LEFT};
    } else if (!strcmp(name, "center") || !strcmp(name, "centre")) {
        *out = (command){CMD_CENTER, 0};
    } else if (!strcmp(name, "screen")) {
        static const char *const W[] = {"next", "prev"};
        *out = (command){CMD_SCREEN, pick(p, "screen", arg, W, 2) == 0 ? 1 : -1};
    } else if (!strcmp(name, "grid")) {
        *out = (command){CMD_GRID, pick(p, "grid", arg, GRIDS, 6)};
    } else if (!strcmp(name, "hint")) {
        static const char *const H[] = {"undo"};
        *out = (command){CMD_HINT, pick(p, "hint", arg, H, 1)};
    } else if (!strcmp(name, "reload")) {
        *out = (command){CMD_RELOAD, 0};
    } else if (!strcmp(name, "nop")) {
        *out = (command){CMD_NOP, 0};
    } else {
        fail(p, "unknown command: %s", name);
        return false;
    }
    return !p->failed;
}

static bool parse_combo(parser *p, char *combo, keyid *key, unsigned *mods)
{
    *key = KEY_NONE;
    *mods = 0;
    char *save = NULL;
    for (char *part = strtok_r(combo, "+", &save); part; part = strtok_r(NULL, "+", &save)) {
        unsigned m = mod_from_name(part);
        if (m) { *mods |= m; continue; }
        keyid k = key_from_name(part);
        if (k == KEY_NONE && part[0] == '$') { fail(p, "undefined variable: %s", part); return false; }
        if (k == KEY_NONE) { fail(p, "unknown key: %s", part); return false; }
        if (*key != KEY_NONE) { fail(p, "more than one key in a binding"); return false; }
        *key = k;
    }
    if (*key == KEY_NONE) { fail(p, "binding has no key"); return false; }
    return true;
}

static void parse_bindsym(parser *p, char *rest)
{
    char *combo = word(&rest);
    if (!combo) { fail(p, "bindsym: missing key"); return; }
    config *c = p->c;
    if (c->nbinds >= MAX_BINDS) { fail(p, "too many bindings"); return; }
    binding b = {.mode = p->cur_mode};
    if (!parse_combo(p, combo, &b.key, &b.mods)) return;

    char *save = NULL;
    for (char *cmd = strtok_r(rest, ",;", &save); cmd; cmd = strtok_r(NULL, ",;", &save)) {
        cmd = trim(cmd);
        if (!*cmd) continue;
        if (b.ncmds >= MAX_CMDS) { fail(p, "too many chained commands"); return; }
        if (!parse_command(p, cmd, &b.cmds[b.ncmds++])) return;
    }
    if (!b.ncmds) { fail(p, "bindsym %s: missing command", combo); return; }

    /* a later binding for the same chord replaces the earlier one, as in i3 */
    for (int i = 0; i < c->nbinds; i++)
        if (c->binds[i].mode == b.mode && c->binds[i].key == b.key && c->binds[i].mods == b.mods) {
            c->binds[i] = b;
            return;
        }
    c->binds[c->nbinds++] = b;
}

static bool parse_color(const char *s, uint32_t *out)
{
    if (*s != '#') return false;
    s++;
    size_t n = strlen(s);
    if (n != 6 && n != 8) return false;
    for (size_t i = 0; i < n; i++)
        if (!isxdigit((unsigned char)s[i])) return false;
    uint32_t v = (uint32_t)strtoul(s, NULL, 16);
    *out = n == 6 ? (v << 8) | 0xff : v;
    return true;
}

static unsigned parse_mods(parser *p, char *list)
{
    unsigned m = 0;
    if (!strcasecmp(list, "none")) return 0;
    char *save = NULL;
    for (char *part = strtok_r(list, "+,", &save); part; part = strtok_r(NULL, "+,", &save)) {
        unsigned bit = mod_from_name(part);
        if (!bit) { fail(p, "not a modifier: %s", part); return 0; }
        m |= bit;
    }
    return m;
}

static void parse_setting(parser *p, char *name, char *rest)
{
    config *c = p->c;
    static const struct { const char *name; size_t off; } NUMS[] = {
        {"speed", offsetof(config, speed)},
        {"max_speed", offsetof(config, max_speed)},
        {"acceleration", offsetof(config, acceleration)},
        {"step", offsetof(config, step)},
        {"fast_multiplier", offsetof(config, fast_multiplier)},
        {"slow_multiplier", offsetof(config, slow_multiplier)},
        {"scroll_speed", offsetof(config, scroll_speed)},
        {"scroll_max_speed", offsetof(config, scroll_max_speed)},
        {"scroll_acceleration", offsetof(config, scroll_acceleration)},
        {"scroll_step", offsetof(config, scroll_step)},
        {"hint_spacing", offsetof(config, hint_spacing)},
        {"hint_font_size", offsetof(config, hint_font_size)},
        {"indicator_size", offsetof(config, indicator_size)},
    };
    static const struct { const char *name; size_t off; } COLORS[] = {
        {"indicator", offsetof(config, color_indicator)},
        {"indicator_drag", offsetof(config, color_indicator_drag)},
        {"hint_bg", offsetof(config, color_hint_bg)},
        {"hint_fg", offsetof(config, color_hint_fg)},
        {"hint_typed", offsetof(config, color_hint_typed)},
        {"grid", offsetof(config, color_grid)},
    };

    char *val = trim(rest);
    if (!*val) { fail(p, "%s: missing value", name); return; }

    for (size_t i = 0; i < sizeof NUMS / sizeof NUMS[0]; i++) {
        if (strcmp(name, NUMS[i].name)) continue;
        char *end;
        double d = strtod(val, &end);
        if (end == val || *trim(end) || d < 0) { fail(p, "%s: expected a non-negative number", name); return; }
        *(double *)((char *)c + NUMS[i].off) = d;
        return;
    }
    if (!strcmp(name, "color")) {
        char *which = word(&val);
        char *hex = word(&val);
        for (size_t i = 0; which && hex && i < sizeof COLORS / sizeof COLORS[0]; i++)
            if (!strcmp(which, COLORS[i].name)) {
                if (!parse_color(hex, (uint32_t *)((char *)c + COLORS[i].off)))
                    fail(p, "color %s: expected #rrggbb or #rrggbbaa", which);
                return;
            }
        fail(p, "color: unknown element %s", which ? which : "(none)");
    } else if (!strcmp(name, "fast_modifier")) {
        c->fast_modifier = parse_mods(p, val);
    } else if (!strcmp(name, "slow_modifier")) {
        c->slow_modifier = parse_mods(p, val);
    } else if (!strcmp(name, "passthrough")) {
        c->passthrough = parse_mods(p, val);
    } else if (!strcmp(name, "scroll_invert")) {
        c->scroll_invert = !strcasecmp(val, "yes") || !strcasecmp(val, "true") || !strcmp(val, "1");
    } else if (!strcmp(name, "hint_chars")) {
        val = unquote(val);
        size_t n = strlen(val);
        if (n < 2 || n >= sizeof c->hint_chars) { fail(p, "hint_chars: need 2 to %zu characters", sizeof c->hint_chars - 1); return; }
        for (size_t i = 0; i < n; i++) {
            if (key_from_char(val[i]) == KEY_NONE || val[i] == ' ') { fail(p, "hint_chars: '%c' is not a key", val[i]); return; }
            if (strchr(val + i + 1, val[i])) { fail(p, "hint_chars: '%c' appears twice", val[i]); return; }
        }
        strcpy(c->hint_chars, val);
    } else if (!strcmp(name, "hint_then")) {
        snprintf(p->hint_then, sizeof p->hint_then, "%s", unquote(val));
    } else if (!strcmp(name, "modtap")) {
        char *m = word(&val), *as = word(&val);
        keyid mk = m ? key_from_name(m) : KEY_NONE, ak = as ? key_from_name(as) : KEY_NONE;
        if (!key_is_modifier(mk)) { fail(p, "modtap: first argument must be a sided modifier such as RShift"); return; }
        if (ak == KEY_NONE || key_is_modifier(ak)) { fail(p, "modtap: second argument must be a key"); return; }
        if (c->nmodtaps >= MAX_MODTAPS) { fail(p, "too many modtap lines"); return; }
        c->modtaps[c->nmodtaps].mod = mk;
        c->modtaps[c->nmodtaps].as = ak;
        c->nmodtaps++;
    } else {
        fail(p, "unknown directive: %s", name);
    }
}

static void parse_line(parser *p, char *line)
{
    strip_comment(line);
    line = trim(line);
    if (!*line) return;

    char *rest = line;
    char *name = word(&rest);

    if (!strcmp(name, "set")) {
        char *var = word(&rest);
        if (!var || var[0] != '$') { fail(p, "set: variable must start with $"); return; }
        if (p->nvars >= MAX_VARS) { fail(p, "too many variables"); return; }
        char value[LINE_MAX_LEN];
        snprintf(value, sizeof value, "%s", trim(rest));
        substitute_vars(p, value);
        for (int i = 0; i < p->nvars; i++)
            if (!strcmp(p->vars[i].name, var)) {
                snprintf(p->vars[i].value, sizeof p->vars[i].value, "%s", value);
                return;
            }
        snprintf(p->vars[p->nvars].name, sizeof p->vars[0].name, "%s", var);
        snprintf(p->vars[p->nvars].value, sizeof p->vars[0].value, "%s", value);
        p->nvars++;
        return;
    }

    substitute_vars(p, rest);

    if (!strcmp(name, "}")) {
        if (p->cur_mode == MODE_DEFAULT) fail(p, "unexpected }");
        p->cur_mode = MODE_DEFAULT;
    } else if (!strcmp(name, "mode")) {
        if (p->cur_mode != MODE_DEFAULT) { fail(p, "mode blocks cannot be nested"); return; }
        char *mname = word(&rest);
        char *brace = word(&rest);
        if (!mname || !brace || strcmp(brace, "{")) { fail(p, "expected: mode \"name\" {"); return; }
        mname = unquote(mname);
        if (!strcmp(mname, "default")) { fail(p, "the default mode is the top level, not a block"); return; }
        p->cur_mode = mode_ref(p, mname);
        p->c->mode_defined[p->cur_mode] = true;
    } else if (!strcmp(name, "bindsym")) {
        parse_bindsym(p, rest);
    } else {
        parse_setting(p, name, rest);
    }
}

static void set_defaults(config *c)
{
    memset(c, 0, sizeof *c);
    strcpy(c->modes[0], "default");
    c->mode_defined[0] = true;
    c->nmodes = 1;
    c->speed = 300;
    c->max_speed = 1800;
    c->acceleration = 2400;
    c->step = 12;
    c->fast_multiplier = 3;
    c->slow_multiplier = 0.2;
    c->fast_modifier = MOD_SHIFT;
    c->slow_modifier = MOD_ALT;
    c->scroll_speed = 800;
    c->scroll_max_speed = 4000;
    c->scroll_acceleration = 3000;
    c->scroll_step = 40;
    c->passthrough = MOD_SUPER;
    strcpy(c->hint_chars, "asdfghjklqwertyuiopzxcvbnm");
    c->hint_spacing = 70;
    c->hint_font_size = 13;
    c->indicator_size = 22;
    c->color_indicator = 0x4cc3bcff;
    c->color_indicator_drag = 0xe3a84aff;
    c->color_hint_bg = 0x15191deeu;
    c->color_hint_fg = 0xe6eaeeff;
    c->color_hint_typed = 0xe3a84aff;
    c->color_grid = 0x4cc3bcff;
}

bool config_parse(const char *text, config *out, char *err, int errlen)
{
    parser p = {.c = out, .err = err, .errlen = errlen};
    if (errlen > 0) err[0] = 0;
    set_defaults(out);

    const char *s = text;
    while (*s && !p.failed) {
        p.line++;
        const char *nl = strchr(s, '\n');
        size_t n = nl ? (size_t)(nl - s) : strlen(s);
        if (n >= LINE_MAX_LEN) { fail(&p, "line too long"); break; }
        char line[LINE_MAX_LEN];
        memcpy(line, s, n);
        line[n] = 0;
        parse_line(&p, line);
        s += n + (nl ? 1 : 0);
    }
    if (p.failed) return false;
    if (p.cur_mode != MODE_DEFAULT) { fail(&p, "missing } at end of mode \"%s\"", out->modes[p.cur_mode]); return false; }

    out->hint_then = config_mode_index(out, p.hint_then[0] ? p.hint_then : "default");
    if (out->hint_then < 0) { fail(&p, "hint_then: no mode named \"%s\"", p.hint_then); return false; }
    for (int i = 1; i < out->nmodes; i++)
        if (!out->mode_defined[i]) {
            fail(&p, "mode \"%s\" is used but never defined", out->modes[i]);
            return false;
        }
    return true;
}

const binding *config_lookup(const config *c, int mode, keyid key, unsigned mods)
{
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        if (b->mode == mode && b->key == key && b->mods == mods) return b;
    }
    return NULL;
}
