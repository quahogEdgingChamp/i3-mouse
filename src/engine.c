#include "engine.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "platform.h"

#define MAX_SCREENS 16
#define MAX_HINTS   1024
#define GRID_DEPTH  32

#ifdef _WIN32
#define SEP "\\"
#else
#define SEP "/"
#endif

typedef struct {
    config   cfg;
    char     path[1024];
    bool     explicit_path;            /* -c FILE: never look elsewhere */
    char     error[256];               /* why the config did not load, or "" */
    bool     verbose;
    int      mode;

    bool     swallowed[KEY_COUNT];     /* key-down swallowed, so swallow its key-up too */
    command  held[KEY_COUNT][MAX_CMDS];/* held commands (move/scroll/speed) per key */
    int      nheld[KEY_COUNT];
    bool     modheld[KEY_COUNT];       /* sided modifier state */
    bool     alias_on[KEY_COUNT];      /* modifier currently standing in for a letter */
    unsigned mods;                     /* effective modifiers, latest event */

    double   last_tick;
    double   last_key;                 /* for idle_timeout */
    double   move_t0, scroll_t0;
    bool     moving, scrolling;
    double   x, y;                     /* where we last put the cursor */
    unsigned buttons;                  /* held buttons, 1 << BTN_* */

    double   click_t;
    int      click_btn, click_count;
    double   click_x, click_y;

    hint_t   hints[MAX_HINTS];
    int      nhints;
    char     typed[8];

    prect    grid[GRID_DEPTH];
    int      ngrid;

    overlay_t ov;
} engine;

static engine E;
static void (*listener)(int event);

void engine_set_listener(void (*fn)(int event)) { listener = fn; }
static void notify(int ev) { if (listener) listener(ev); }

static void logv(const char *fmt, const char *a)
{
    if (E.verbose) plat_log(fmt, a);
}

/* ---------------------------------------------------------------- config */

bool engine_find_config(char *out, int outlen)
{
    const char *env = getenv("I3MOUSE_CONFIG");
    if (env && *env) { snprintf(out, (size_t)outlen, "%s", env); return true; }
    char cand[2][1024];
    int n = 0;
    const char *xdg = getenv("XDG_CONFIG_HOME");
    if (xdg && *xdg) snprintf(cand[n++], sizeof cand[0], "%s" SEP "i3-mouse" SEP "config", xdg);
    const char *home = getenv("HOME");
#ifdef _WIN32
    if (!home) home = getenv("USERPROFILE");
#endif
    if (home) snprintf(cand[n++], sizeof cand[0], "%s" SEP ".config" SEP "i3-mouse" SEP "config", home);
    for (int i = 0; i < n; i++) {
        FILE *f = fopen(cand[i], "r");
        if (f) {
            fclose(f);
            snprintf(out, (size_t)outlen, "%s", cand[i]);
            return true;
        }
    }
    return false;
}

static char *read_file(const char *path, size_t *length)
{
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    size_t cap = 4096, len = 0;
    char *buf = malloc(cap);
    size_t n;
    while (buf && (n = fread(buf + len, 1, cap - len - 1, f)) > 0) {
        len += n;
        if (cap - len < 2) {
            char *nb = realloc(buf, cap *= 2);
            if (!nb) { free(buf); buf = NULL; }
            else buf = nb;
        }
    }
    fclose(f);
    if (buf) buf[len] = 0;
    *length = len;
    return buf;
}

static bool load(const char *path, config *out, char *err, int errlen)
{
    if (!path || !*path) return config_parse(config_default_text(), out, err, errlen);
    size_t len = 0;
    char *data = read_file(path, &len);
    if (!data) { snprintf(err, (size_t)errlen, "cannot read the file"); return false; }
    char *text = config_decode(data, len);
    free(data);
    if (!text) { snprintf(err, (size_t)errlen, "out of memory"); return false; }
    bool ok = config_parse(text, out, err, errlen);
    free(text);
    return ok;
}

static void resolve_path(void)
{
    if (!E.explicit_path && !engine_find_config(E.path, sizeof E.path)) E.path[0] = 0;
}

bool engine_init(const char *config_path, bool verbose, char *err, int errlen)
{
    memset(&E, 0, sizeof E);
    E.verbose = verbose;
    E.explicit_path = config_path != NULL;
    if (config_path) snprintf(E.path, sizeof E.path, "%s", config_path);
    resolve_path();
    static config c;
    if (load(E.path, &c, err, errlen)) {
        E.cfg = c;
        return true;
    }
    snprintf(E.error, sizeof E.error, "%s", err);
    char e2[64];
    load(NULL, &c, e2, sizeof e2);    /* the built-in default always parses */
    E.cfg = c;
    return false;
}

const char *engine_last_error(void) { return E.error; }

void engine_use_config(const config *c)
{
    bool verbose = E.verbose;
    memset(&E, 0, sizeof E);
    E.verbose = verbose;
    E.cfg = *c;
}

const char *engine_config_path(void) { return E.path; }
const config *engine_config(void) { return &E.cfg; }
int engine_mode(void) { return E.mode; }
const char *engine_mode_name(void) { return E.cfg.modes[E.mode]; }

/* ---------------------------------------------------------------- screens */

static int screens(prect *s)
{
    int n = plat_screens(s, MAX_SCREENS);
    if (n <= 0) { s[0] = (prect){0, 0, 1920, 1080}; n = 1; }
    return n;
}

static bool inside(prect r, double x, double y)
{
    return x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
}

static double clampd(double v, double lo, double hi) { return v < lo ? lo : v > hi ? hi : v; }

static int screen_at(const prect *s, int n, double x, double y)
{
    int best = 0;
    double bestd = INFINITY;
    for (int i = 0; i < n; i++) {
        if (inside(s[i], x, y)) return i;
        double dx = x - clampd(x, s[i].x, s[i].x + s[i].w - 1);
        double dy = y - clampd(y, s[i].y, s[i].y + s[i].h - 1);
        double d = dx * dx + dy * dy;
        if (d < bestd) { bestd = d; best = i; }
    }
    return best;
}

/* Keeps a point on some display; leaving one display through an edge that has
 * no neighbour stops at that edge. */
static void clamp_to_screens(double fromx, double fromy, double *x, double *y)
{
    prect s[MAX_SCREENS];
    int n = screens(s);
    for (int i = 0; i < n; i++)
        if (inside(s[i], *x, *y)) return;
    prect r = s[screen_at(s, n, fromx, fromy)];
    *x = clampd(*x, r.x, r.x + r.w - 1);
    *y = clampd(*y, r.y, r.y + r.h - 1);
}

/* ---------------------------------------------------------------- overlay */

static void show(void)
{
    E.ov.visible = E.mode != MODE_DEFAULT;
    E.ov.indicator = E.ov.visible;
    E.ov.dragging = E.buttons != 0;
    E.ov.cx = E.x;
    E.ov.cy = E.y;
    E.ov.hints = E.hints;
    E.ov.typed = E.typed;
    plat_overlay(&E.ov);
}

static void sync_cursor(void) { plat_cursor(&E.x, &E.y); }

static void warp(double x, double y)
{
    clamp_to_screens(E.x, E.y, &x, &y);
    E.x = x;
    E.y = y;
    plat_move(x, y, E.buttons, E.mods);
}

/* ---------------------------------------------------------------- hints */

/* The distance between hints on a display, in its coordinates. */
static double spacing_on(prect s, double points)
{
    return points * plat_scale(s.x + s.w / 2, s.y + s.h / 2);
}

static void hints_build(void)
{
    prect s[MAX_SCREENS];
    int n = screens(s);
    int nc = (int)strlen(E.cfg.hint_chars);
    double spacing = E.cfg.hint_spacing > 8 ? E.cfg.hint_spacing : 8;
    int cap = nc * nc;                     /* keep labels to two keystrokes */
    if (cap > MAX_HINTS) cap = MAX_HINTS;
    int total;
    for (;;) {
        total = 0;
        for (int i = 0; i < n; i++) {
            double gap = spacing_on(s[i], spacing);
            int cols = (int)fmax(1, floor(s[i].w / gap));
            int rows = (int)fmax(1, floor(s[i].h / gap));
            total += cols * rows;
        }
        if (total <= cap || total <= n) break;
        spacing *= 1.05;
    }
    int len = 1;
    for (int c = nc; c < total; c *= nc) len++;

    E.nhints = 0;
    for (int i = 0; i < n; i++) {
        double gap = spacing_on(s[i], spacing);
        int cols = (int)fmax(1, floor(s[i].w / gap));
        int rows = (int)fmax(1, floor(s[i].h / gap));
        double cw = s[i].w / cols, ch = s[i].h / rows;
        for (int r = 0; r < rows; r++)
            for (int c = 0; c < cols && E.nhints < MAX_HINTS; c++) {
                hint_t *h = &E.hints[E.nhints];
                h->x = s[i].x + cw * (c + 0.5);
                h->y = s[i].y + ch * (r + 0.5);
                int v = E.nhints++;
                for (int k = len - 1; k >= 0; k--) {
                    h->label[k] = E.cfg.hint_chars[v % nc];
                    v /= nc;
                }
                h->label[len] = 0;
            }
    }
    E.typed[0] = 0;
    E.ov.nhints = E.nhints;
}

static void enter_mode(int m);
static void click(int b);

static void hint_type(char ch)
{
    size_t t = strlen(E.typed);
    if (t + 1 >= sizeof E.typed) return;
    E.typed[t] = ch;
    E.typed[t + 1] = 0;
    int matches = 0;
    const hint_t *hit = NULL;
    for (int i = 0; i < E.nhints; i++)
        if (!strncmp(E.hints[i].label, E.typed, t + 1)) {
            matches++;
            if (!E.hints[i].label[t + 1]) hit = &E.hints[i];
        }
    if (hit) {
        double x = hit->x, y = hit->y;
        logv("hint %s\n", hit->label);
        warp(x, y);
        enter_mode(E.cfg.hint_then);
        if (E.cfg.hint_click) click(BTN_LEFT);
        return;
    }
    if (!matches) E.typed[0] = 0;   /* a key that leads nowhere starts over */
    show();
}

/* ---------------------------------------------------------------- grid */

static void grid_warp(void)
{
    prect r = E.grid[E.ngrid - 1];
    E.ov.grid = true;
    E.ov.grid_rect = r;
    warp(r.x + r.w / 2, r.y + r.h / 2);
}

static void grid_reset(void)
{
    prect s[MAX_SCREENS];
    int n = screens(s);
    E.grid[0] = s[screen_at(s, n, E.x, E.y)];
    E.ngrid = 1;
    grid_warp();
}

static void grid_op(int op)
{
    if (!E.ngrid) return;
    prect r = E.grid[E.ngrid - 1];
    switch (op) {
    case GRID_LEFT:  r.w /= 2; break;
    case GRID_RIGHT: r.w /= 2; r.x += r.w; break;
    case GRID_UP:    r.h /= 2; break;
    case GRID_DOWN:  r.h /= 2; r.y += r.h; break;
    case GRID_UNDO:  if (E.ngrid > 1) E.ngrid--; grid_warp(); return;
    case GRID_RESET: grid_reset(); return;
    }
    if (r.w < 2 || r.h < 2) return;
    if (E.ngrid < GRID_DEPTH) E.grid[E.ngrid++] = r;
    else E.grid[E.ngrid - 1] = r;
    grid_warp();
}

/* ---------------------------------------------------------------- buttons */

static void button_up_all(void)
{
    for (int b = 0; b < 3; b++)
        if (E.buttons & (1u << b)) {
            E.buttons &= ~(1u << b);
            plat_button(b, false, 1, E.x, E.y, E.mods);
        }
}

static void click(int b)
{
    sync_cursor();
    if (E.buttons & (1u << b)) {          /* clicking a dragged button drops it */
        E.buttons &= ~(1u << b);
        plat_button(b, false, 1, E.x, E.y, E.mods);
        return;
    }
    double now = plat_now();
    if (b == E.click_btn && now - E.click_t <= plat_double_click_interval() &&
        fabs(E.x - E.click_x) < 4 && fabs(E.y - E.click_y) < 4 && E.click_count < 3)
        E.click_count++;
    else
        E.click_count = 1;
    E.click_btn = b;
    E.click_t = now;
    E.click_x = E.x;
    E.click_y = E.y;
    plat_button(b, true, E.click_count, E.x, E.y, E.mods);
    plat_button(b, false, E.click_count, E.x, E.y, E.mods);
}

static void drag(int b)
{
    sync_cursor();
    bool down = !(E.buttons & (1u << b));
    if (down) E.buttons |= 1u << b;
    else E.buttons &= ~(1u << b);
    E.click_count = 0;
    plat_button(b, down, 1, E.x, E.y, E.mods);
}

/* ---------------------------------------------------------------- modes */

static void clear_held(void)
{
    memset(E.nheld, 0, sizeof E.nheld);
    E.moving = E.scrolling = false;
}

static void enter_mode(int m)
{
    if (m < 0 || m >= E.cfg.nmodes) m = MODE_DEFAULT;
    int old = E.mode;
    E.mode = m;
    clear_held();
    E.nhints = 0;
    E.ov.nhints = 0;
    E.ov.grid = false;
    E.typed[0] = 0;
    if (old != m) logv("mode %s\n", E.cfg.modes[m]);

    if (m == MODE_DEFAULT) {
        button_up_all();
        plat_ticks(false);
        show();
        if (old != m) notify(ENGINE_EVENT_MODE);
        return;
    }
    sync_cursor();
    E.last_tick = E.last_key = plat_now();
    if (!strcmp(E.cfg.modes[m], "hint")) hints_build();
    if (!strcmp(E.cfg.modes[m], "grid")) grid_reset();
    plat_ticks(true);
    show();
    if (old != m) notify(ENGINE_EVENT_MODE);
}

void engine_enter_mode(int mode) { enter_mode(mode); }

void engine_shutdown(void)
{
    if (E.mode != MODE_DEFAULT) enter_mode(MODE_DEFAULT);
    button_up_all();
}

bool engine_reload(void)
{
    resolve_path();
    static config c;
    char err[256];
    if (!load(E.path, &c, err, sizeof err)) {
        snprintf(E.error, sizeof E.error, "%s", err);
        plat_log("i3-mouse: config not reloaded: %s\n", err);
        notify(ENGINE_EVENT_CONFIG);
        return false;
    }
    E.error[0] = 0;
    char cur[32];
    snprintf(cur, sizeof cur, "%s", E.cfg.modes[E.mode]);
    E.cfg = c;
    int m = config_mode_index(&E.cfg, cur);
    plat_log("i3-mouse: reloaded %s\n", E.path[0] ? E.path : "built-in config");
    enter_mode(m < 0 ? MODE_DEFAULT : m);
    notify(ENGINE_EVENT_CONFIG);
    return true;
}

/* ---------------------------------------------------------------- held motion */

static bool any_held(cmd_type t)
{
    for (int k = 0; k < KEY_COUNT; k++)
        for (int i = 0; i < E.nheld[k]; i++)
            if (E.held[k][i].type == t) return true;
    return false;
}

static void held_vector(cmd_type t, double *vx, double *vy, bool *fast, bool *slow)
{
    *vx = *vy = 0;
    for (int k = 0; k < KEY_COUNT; k++)
        for (int i = 0; i < E.nheld[k]; i++) {
            command c = E.held[k][i];
            if (c.type == CMD_SPEED) {
                if (c.arg == SPEED_FAST) *fast = true;
                else *slow = true;
            }
            if (c.type != t) continue;
            switch (c.arg) {
            case DIR_LEFT:  *vx -= 1; break;
            case DIR_RIGHT: *vx += 1; break;
            case DIR_UP:    *vy -= 1; break;
            case DIR_DOWN:  *vy += 1; break;
            }
        }
    if (*vx && *vy) { *vx *= M_SQRT1_2; *vy *= M_SQRT1_2; }
}

static double multiplier(bool fast, bool slow)
{
    if (E.cfg.fast_modifier && (E.mods & E.cfg.fast_modifier) == E.cfg.fast_modifier) fast = true;
    if (E.cfg.slow_modifier && (E.mods & E.cfg.slow_modifier) == E.cfg.slow_modifier) slow = true;
    return (fast ? E.cfg.fast_multiplier : 1) * (slow ? E.cfg.slow_multiplier : 1);
}

static void nudge(cmd_type t, int dir)
{
    double dx = dir == DIR_LEFT ? -1 : dir == DIR_RIGHT ? 1 : 0;
    double dy = dir == DIR_UP ? -1 : dir == DIR_DOWN ? 1 : 0;
    double m = multiplier(false, false);
    if (t == CMD_MOVE) {
        sync_cursor();
        m *= plat_scale(E.x, E.y);
        warp(E.x + dx * E.cfg.step * m, E.y + dy * E.cfg.step * m);
    } else {
        double s = E.cfg.scroll_step * m * (E.cfg.scroll_invert ? -1 : 1);
        plat_scroll(dx * s, dy * s, E.mods);
    }
}

static void hold(keyid key, command c)
{
    if (E.nheld[key] >= MAX_CMDS) return;
    double now = plat_now();
    if (c.type == CMD_MOVE && !any_held(CMD_MOVE)) { E.move_t0 = now; sync_cursor(); }
    if (c.type == CMD_SCROLL && !any_held(CMD_SCROLL)) E.scroll_t0 = now;
    E.held[key][E.nheld[key]++] = c;
    if (c.type == CMD_MOVE || c.type == CMD_SCROLL) nudge(c.type, c.arg);
}

void engine_tick(double now)
{
    double dt = now - E.last_tick;
    E.last_tick = now;
    if (dt < 0) dt = 0;
    if (dt > 0.05) dt = 0.05;     /* a stall must not turn into a jump */
    if (E.mode == MODE_DEFAULT) return;
    for (int k = 0; k < KEY_COUNT; k++)
        if (E.nheld[k] || E.alias_on[k]) { E.last_key = now; break; }   /* holding a key is not idle */
    if (E.cfg.idle_timeout > 0 && !E.buttons && now - E.last_key > E.cfg.idle_timeout) {
        logv("idle, leaving mode %s\n", E.cfg.modes[E.mode]);
        enter_mode(MODE_DEFAULT);
        return;
    }

    /* follow the real cursor, in case the trackpad moved it */
    double rx, ry;
    plat_cursor(&rx, &ry);
    if (fabs(rx - E.x) > 1.5 || fabs(ry - E.y) > 1.5) { E.x = rx; E.y = ry; }

    bool fast = false, slow = false;
    double vx, vy;
    held_vector(CMD_MOVE, &vx, &vy, &fast, &slow);
    if (vx || vy) {
        double t = now - E.move_t0;
        double v = fmin(E.cfg.max_speed, E.cfg.speed + E.cfg.acceleration * t) * multiplier(fast, slow) *
                   plat_scale(E.x, E.y);
        warp(E.x + vx * v * dt, E.y + vy * v * dt);
    }
    held_vector(CMD_SCROLL, &vx, &vy, &fast, &slow);
    if (vx || vy) {
        double t = now - E.scroll_t0;
        double v = fmin(E.cfg.scroll_max_speed, E.cfg.scroll_speed + E.cfg.scroll_acceleration * t) *
                   multiplier(fast, slow) * (E.cfg.scroll_invert ? -1 : 1);
        plat_scroll(vx * v * dt, vy * v * dt, E.mods);
    }
    if (E.ov.cx != E.x || E.ov.cy != E.y || E.ov.dragging != (E.buttons != 0)) show();
}

/* ---------------------------------------------------------------- keys */

static void run(const binding *b, keyid key)
{
    for (int i = 0; i < b->ncmds; i++) {
        command c = b->cmds[i];
        switch (c.type) {
        case CMD_MODE:   enter_mode(c.arg); break;
        case CMD_MOVE:
        case CMD_SCROLL:
        case CMD_SPEED:  hold(key, c); break;
        case CMD_CLICK:  click(c.arg); break;
        case CMD_DRAG:   drag(c.arg); break;
        case CMD_CENTER:
        case CMD_SCREEN: {
            prect s[MAX_SCREENS];
            int n = screens(s);
            sync_cursor();
            int i2 = screen_at(s, n, E.x, E.y);
            if (c.type == CMD_SCREEN) i2 = ((i2 + c.arg) % n + n) % n;
            E.x = s[i2].x + s[i2].w / 2;   /* jumping screens is not a clamped move */
            E.y = s[i2].y + s[i2].h / 2;
            plat_move(E.x, E.y, E.buttons, E.mods);
            if (!strcmp(E.cfg.modes[E.mode], "grid")) grid_reset();
            break;
        }
        case CMD_GRID:
            if (!strcmp(E.cfg.modes[E.mode], "grid")) grid_op(c.arg);
            break;
        case CMD_HINT: {
            size_t t = strlen(E.typed);
            if (t) E.typed[t - 1] = 0;
            break;
        }
        case CMD_RELOAD: engine_reload(); return;   /* b may point into the old config */
        case CMD_HELP:   notify(ENGINE_EVENT_HELP); break;
        case CMD_NOP:
        case CMD_NONE: break;
        }
    }
    show();
}

static void release(keyid key)
{
    E.nheld[key] = 0;
    if (!any_held(CMD_MOVE)) E.moving = false;
    if (!any_held(CMD_SCROLL)) E.scrolling = false;
}

static keyid other_side(keyid k)
{
    switch (k) {
    case KEY_LSHIFT: return KEY_RSHIFT; case KEY_RSHIFT: return KEY_LSHIFT;
    case KEY_LCTRL:  return KEY_RCTRL;  case KEY_RCTRL:  return KEY_LCTRL;
    case KEY_LALT:   return KEY_RALT;   case KEY_RALT:   return KEY_LALT;
    case KEY_LSUPER: return KEY_RSUPER; case KEY_RSUPER: return KEY_LSUPER;
    default: return KEY_NONE;
    }
}

/* Modifiers that are standing in for a letter (modtap) do not count as held. */
static unsigned effective_mods(unsigned mods)
{
    for (int k = KEY_LSHIFT; k <= KEY_RSUPER; k++)
        if (E.alias_on[k] && !E.modheld[other_side((keyid)k)]) mods &= ~key_modifier_bit((keyid)k);
    return mods;
}

static keyid modtap_for(keyid mod)
{
    for (int i = 0; i < E.cfg.nmodtaps; i++)
        if (E.cfg.modtaps[i].mod == mod) return E.cfg.modtaps[i].as;
    return KEY_NONE;
}

static bool handle(keyid key, bool down, bool repeat)
{
    if (!down) {
        release(key);
        bool s = E.swallowed[key];
        E.swallowed[key] = false;
        return s;
    }
    if (repeat) return E.swallowed[key];
    E.swallowed[key] = false;          /* a key-up we never saw must not haunt this press */
    E.last_key = plat_now();

    const binding *b = config_lookup(&E.cfg, E.mode, key, E.mods);
    unsigned speedmods = E.cfg.fast_modifier | E.cfg.slow_modifier;
    if (!b && (E.mods & speedmods)) b = config_lookup(&E.cfg, E.mode, key, E.mods & ~speedmods);
    if (b) {
        E.swallowed[key] = true;
        run(b, key);
        return true;
    }
    if (E.mode == MODE_DEFAULT) return false;

    if (!strcmp(E.cfg.modes[E.mode], "hint") && !(E.mods & (MOD_CTRL | MOD_SUPER))) {
        char ch = key_char(key);
        if (ch && strchr(E.cfg.hint_chars, ch)) {
            E.swallowed[key] = true;
            hint_type(ch);
            return true;
        }
    }
    if (key == KEY_ESCAPE) {           /* every mode can be left, even a broken one */
        E.swallowed[key] = true;
        enter_mode(MODE_DEFAULT);
        return true;
    }
    if (E.mods & E.cfg.passthrough) return false;
    E.swallowed[key] = true;           /* unbound keys don't leak into apps */
    return true;
}

bool engine_key(keyid key, unsigned mods, bool down, bool repeat)
{
    if (key <= KEY_NONE || key >= KEY_COUNT) return false;

    if (key_is_modifier(key)) {
        E.modheld[key] = down;
        keyid as = modtap_for(key);
        if (down && !repeat && as != KEY_NONE && E.mode != MODE_DEFAULT && !E.alias_on[key]) {
            E.alias_on[key] = true;
            E.mods = effective_mods(mods);
            handle(as, true, false);
        } else if (!down && E.alias_on[key]) {
            E.alias_on[key] = false;
            E.mods = effective_mods(mods);
            handle(as, false, false);
        } else {
            E.mods = effective_mods(mods);
        }
        return false;                  /* modifiers always reach the system */
    }
    E.mods = effective_mods(mods);
    return handle(key, down, repeat);
}

/* ---------------------------------------------------------------- lost key-ups */

static unsigned held_mod_bits(void)
{
    unsigned m = 0;
    for (int k = KEY_LSHIFT; k <= KEY_RSUPER; k++)
        if (E.modheld[k]) m |= key_modifier_bit((keyid)k);
    return m;
}

static bool aliased(keyid k)
{
    for (int m = KEY_LSHIFT; m <= KEY_RSUPER; m++)
        if (E.alias_on[m] && modtap_for((keyid)m) == k) return true;
    return false;
}

void engine_sync_keys(bool (*is_down)(keyid key))
{
    for (int k = KEY_LSHIFT; k <= KEY_RSUPER; k++)
        if (E.modheld[k] && !is_down((keyid)k)) {
            unsigned rest = 0;         /* the other modifiers still held */
            for (int o = KEY_LSHIFT; o <= KEY_RSUPER; o++)
                if (o != k && E.modheld[o]) rest |= key_modifier_bit((keyid)o);
            engine_key((keyid)k, rest, false, false);
        }
    for (int k = KEY_NONE + 1; k < KEY_COUNT; k++) {
        if (key_is_modifier((keyid)k) || (!E.nheld[k] && !E.swallowed[k])) continue;
        if (aliased((keyid)k) || is_down((keyid)k)) continue;
        E.mods = effective_mods(held_mod_bits());
        handle((keyid)k, false, false);
    }
}
