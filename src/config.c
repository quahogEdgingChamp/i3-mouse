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
    } else if (!strcmp(name, "help")) {
        *out = (command){CMD_HELP, 0};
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

static bool parse_bool(parser *p, const char *name, const char *val)
{
    static const char *const YES[] = {"yes", "true", "on", "1"}, *const NO[] = {"no", "false", "off", "0"};
    for (int i = 0; i < 4; i++) {
        if (!strcasecmp(val, YES[i])) return true;
        if (!strcasecmp(val, NO[i])) return false;
    }
    fail(p, "%s: expected yes or no", name);
    return false;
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
        {"idle_timeout", offsetof(config, idle_timeout)},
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
        c->scroll_invert = parse_bool(p, name, val);
    } else if (!strcmp(name, "hint_click")) {
        c->hint_click = parse_bool(p, name, val);
    } else if (!strcmp(name, "exclude_app")) {
        val = unquote(val);
        if (c->nexclude_apps >= MAX_EXCLUDES) { fail(p, "too many exclude_app lines"); return; }
        if (strlen(val) >= sizeof c->exclude_apps[0]) { fail(p, "exclude_app: name too long"); return; }
        strcpy(c->exclude_apps[c->nexclude_apps++], val);
    } else if (!strcmp(name, "hint_chars")) {
        val = unquote(val);
        /* typed keys arrive lower-case, so "ASDF" must mean "asdf" */
        for (char *q = val; *q; q++) *q = (char)tolower((unsigned char)*q);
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
        size_t nlen = strlen(var), vlen = strlen(value);
        if (nlen >= sizeof p->vars[0].name) { fail(p, "set: variable name too long: %s", var); return; }
        if (vlen >= sizeof p->vars[0].value) { fail(p, "set %s: value too long", var); return; }
        for (int i = 0; i < p->nvars; i++)
            if (!strcmp(p->vars[i].name, var)) {
                memcpy(p->vars[i].value, value, vlen + 1);
                return;
            }
        memcpy(p->vars[p->nvars].name, var, nlen + 1);
        memcpy(p->vars[p->nvars].value, value, vlen + 1);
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

/* ---------------------------------------------------------------- editing */

typedef struct {
    const char *text;      /* whole line, without the newline */
    size_t      len;
    bool        top;       /* outside every mode block, and not a mode/} line */
} cline;

static int split_key(const char *key, char words[2][64])
{
    int n = 0;
    const char *s = key;
    while (n < 2) {
        while (isspace((unsigned char)*s)) s++;
        if (!*s) break;
        size_t l = 0;
        while (s[l] && !isspace((unsigned char)s[l])) l++;
        if (l >= 64) return 0;
        memcpy(words[n], s, l);
        words[n][l] = 0;
        n++;
        s += l;
    }
    return n;
}

/* First word of a line, as [*ws, *we). */
static void first_word(const char *t, size_t len, size_t *ws, size_t *we)
{
    size_t i = 0;
    while (i < len && isspace((unsigned char)t[i])) i++;
    *ws = i;
    while (i < len && !isspace((unsigned char)t[i])) i++;
    *we = i;
}

/* Where the comment starts (same rule as strip_comment), or len. */
static size_t comment_at(const char *t, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if (t[i] != '#') continue;
        bool after_ws = i == 0 || isspace((unsigned char)t[i - 1]);
        bool before_ws = i + 1 >= len || isspace((unsigned char)t[i + 1]);
        if (after_ws && before_ws) return i;
    }
    return len;
}

/* Does this top-level line hold `key`? Sets the value span [*vs, *ve) and *ke,
 * the end of the key words. */
static bool line_matches(const cline *l, char words[2][64], int nw, size_t *ke, size_t *vs, size_t *ve)
{
    if (!l->top) return false;
    const char *t = l->text;
    size_t cend = comment_at(t, l->len);
    size_t pos = 0;
    for (int w = 0; w < nw; w++) {
        size_t ws, we;
        first_word(t + pos, cend - pos, &ws, &we);
        ws += pos;
        we += pos;
        if (we - ws != strlen(words[w]) || strncmp(t + ws, words[w], we - ws)) return false;
        pos = we;
    }
    *ke = pos;
    size_t i = pos;
    while (i < cend && isspace((unsigned char)t[i])) i++;
    size_t e = cend;
    while (e > i && isspace((unsigned char)t[e - 1])) e--;
    *vs = i;
    *ve = e;
    return true;
}

static cline *split_lines(const char *text, int *count)
{
    int n = 1;
    for (const char *s = text; *s; s++) n += *s == '\n';
    cline *ls = calloc((size_t)n, sizeof *ls);
    if (!ls) return NULL;
    int k = 0, depth = 0;
    const char *s = text;
    for (;;) {
        const char *nl = strchr(s, '\n');
        size_t len = nl ? (size_t)(nl - s) : strlen(s);
        if (!nl && !len) break;                 /* no empty line after a final newline */
        size_t ws, we;
        first_word(s, len, &ws, &we);
        bool is_mode = we - ws == 4 && !strncmp(s + ws, "mode", 4);
        bool is_close = we - ws == 1 && s[ws] == '}';
        ls[k] = (cline){s, len, depth == 0 && !is_mode && !is_close};
        if (is_mode) {
            size_t c = comment_at(s, len), e = c;
            while (e > ws && isspace((unsigned char)s[e - 1])) e--;
            if (e > ws && s[e - 1] == '{') depth = 1;
        } else if (is_close) {
            depth = 0;
        }
        k++;
        if (!nl) break;
        s = nl + 1;
    }
    *count = k;
    return ls;
}

bool config_get(const char *text, const char *key, char *out, int outlen)
{
    char words[2][64];
    int nw = split_key(key, words);
    if (!nw || outlen <= 0) return false;
    int n;
    cline *ls = split_lines(text, &n);
    if (!ls) return false;
    bool found = false;
    for (int i = 0; i < n && !found; i++) {
        size_t ke, vs, ve;
        if (!line_matches(&ls[i], words, nw, &ke, &vs, &ve)) continue;
        const char *v = ls[i].text + vs;
        size_t vl = ve - vs;
        if (vl >= 2 && ((v[0] == '"' && v[vl - 1] == '"') || (v[0] == '\'' && v[vl - 1] == '\''))) { v++; vl -= 2; }
        if (vl >= (size_t)outlen) vl = (size_t)outlen - 1;
        memcpy(out, v, vl);
        out[vl] = 0;
        found = true;
    }
    free(ls);
    return found;
}

typedef struct { char *buf; size_t len, cap; bool oom; } sbuf;

static void put(sbuf *b, const char *s, size_t n)
{
    if (b->oom) return;
    if (b->len + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap : 256;
        while (b->len + n + 1 > cap) cap *= 2;
        char *nb = realloc(b->buf, cap);
        if (!nb) { b->oom = true; return; }
        b->buf = nb;
        b->cap = cap;
    }
    memcpy(b->buf + b->len, s, n);
    b->len += n;
    b->buf[b->len] = 0;
}

static void puts_(sbuf *b, const char *s) { put(b, s, strlen(s)); }

static void spaces(sbuf *b, size_t n)
{
    while (n--) put(b, " ", 1);
}

static size_t put_utf8(char *out, uint32_t c)
{
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xc0 | c >> 6); out[1] = (char)(0x80 | (c & 0x3f)); return 2; }
    if (c < 0x10000) {
        out[0] = (char)(0xe0 | c >> 12);
        out[1] = (char)(0x80 | (c >> 6 & 0x3f));
        out[2] = (char)(0x80 | (c & 0x3f));
        return 3;
    }
    out[0] = (char)(0xf0 | c >> 18);
    out[1] = (char)(0x80 | (c >> 12 & 0x3f));
    out[2] = (char)(0x80 | (c >> 6 & 0x3f));
    out[3] = (char)(0x80 | (c & 0x3f));
    return 4;
}

char *config_decode(const char *data, size_t len)
{
    const unsigned char *d = (const unsigned char *)data;
    bool le = len >= 2 && d[0] == 0xff && d[1] == 0xfe, be = len >= 2 && d[0] == 0xfe && d[1] == 0xff;
    if (!le && !be) {
        size_t skip = len >= 3 && d[0] == 0xef && d[1] == 0xbb && d[2] == 0xbf ? 3 : 0;
        char *out = malloc(len - skip + 1);
        if (!out) return NULL;
        memcpy(out, data + skip, len - skip);
        out[len - skip] = 0;
        return out;
    }
    char *out = malloc(len / 2 * 3 + 1);       /* a UTF-16 unit is at most three bytes of UTF-8 */
    if (!out) return NULL;
    size_t n = 0;
    for (size_t i = 2; i + 1 < len; i += 2) {
        uint32_t c = le ? d[i] | (uint32_t)d[i + 1] << 8 : d[i + 1] | (uint32_t)d[i] << 8;
        if (c >= 0xd800 && c < 0xdc00 && i + 3 < len) {
            uint32_t lo = le ? d[i + 2] | (uint32_t)d[i + 3] << 8 : d[i + 3] | (uint32_t)d[i + 2] << 8;
            if (lo >= 0xdc00 && lo < 0xe000) {
                c = 0x10000 + ((c - 0xd800) << 10) + (lo - 0xdc00);
                i += 2;
            }
        }
        if (c >= 0xd800 && c < 0xe000) c = 0xfffd;   /* half a pair */
        n += put_utf8(out + n, c);
    }
    out[n] = 0;
    return out;
}

/* The line `l` with its value replaced, keeping a following comment in its column. */
static void put_replaced(sbuf *b, const cline *l, size_t ke, size_t vs, size_t ve, const char *value)
{
    size_t cend = comment_at(l->text, l->len);
    put(b, l->text, vs);
    if (vs == ke) put(b, " ", 1);             /* "speed" with no value had no gap */
    puts_(b, value);
    if (cend < l->len) {                       /* keep the comment where it was */
        size_t old_gap = cend - ve, oldv = ve - vs, newv = strlen(value);
        size_t gap = old_gap + oldv > newv ? old_gap + oldv - newv : 1;
        spaces(b, gap < 1 ? 1 : gap);
        put(b, l->text + cend, l->len - cend);
    } else if (l->len && l->text[l->len - 1] == '\r') {
        put(b, "\r", 1);                       /* a file with Windows line ends keeps them */
    }
}

char *config_edit(const char *text, const char *key, const char *const *values, int nvalues)
{
    char words[2][64];
    int nw = split_key(key, words);
    if (!nw || nvalues < 0) return NULL;
    int n;
    cline *ls = split_lines(text, &n);
    if (!ls) return NULL;

    int last = -1, first_mode = -1, matches = 0;
    for (int i = 0; i < n; i++) {
        size_t ke, vs, ve;
        if (line_matches(&ls[i], words, nw, &ke, &vs, &ve)) { last = i; matches++; }
        if (first_mode < 0 && !ls[i].top) {
            size_t ws, we;
            first_word(ls[i].text, ls[i].len, &ws, &we);
            if (we - ws == 4 && !strncmp(ls[i].text + ws, "mode", 4)) first_mode = i;
        }
    }

    sbuf b = {0};
    int used = 0;
    const char *first_nl = strchr(text, '\n');
    const char *eol = first_nl && first_nl > text && first_nl[-1] == '\r' ? "\r\n" : "\n";
    /* a new line copies the indentation and spacing of the last existing one */
    char indent[64] = "", gap[64] = " ";
    if (last >= 0) {
        size_t ke, vs, ve, ws, we;
        line_matches(&ls[last], words, nw, &ke, &vs, &ve);
        first_word(ls[last].text, ls[last].len, &ws, &we);
        if (ws < sizeof indent) { memcpy(indent, ls[last].text, ws); indent[ws] = 0; }
        if (vs > ke && vs - ke < sizeof gap) { memcpy(gap, ls[last].text + ke, vs - ke); gap[vs - ke] = 0; }
    }

    for (int i = 0; i <= n; i++) {
        bool insert_here = (last >= 0 && i == last + 1) ||
                           (last < 0 && first_mode >= 0 && i == first_mode) ||
                           (last < 0 && first_mode < 0 && i == n);
        if (insert_here) {
            if (i == n && b.len && b.buf[b.len - 1] != '\n') puts_(&b, eol);
            for (; used < nvalues; used++) {
                puts_(&b, indent);
                for (int w = 0; w < nw; w++) {
                    if (w) put(&b, " ", 1);
                    puts_(&b, words[w]);
                }
                puts_(&b, gap);
                puts_(&b, values[used]);
                puts_(&b, eol);
            }
        }
        if (i == n) break;
        size_t ke, vs, ve;
        if (line_matches(&ls[i], words, nw, &ke, &vs, &ve)) {
            if (used >= nvalues) continue;     /* surplus line: drop it */
            put_replaced(&b, &ls[i], ke, vs, ve, values[used++]);
        } else {
            put(&b, ls[i].text, ls[i].len);
        }
        bool had_newline = ls[i].text[ls[i].len] == '\n';
        if (had_newline) put(&b, "\n", 1);
    }
    (void)matches;
    free(ls);
    if (b.oom) { free(b.buf); return NULL; }
    if (!b.buf) return calloc(1, 1);
    return b.buf;
}
