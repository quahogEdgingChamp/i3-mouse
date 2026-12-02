/* Engine and config tests against a fake platform: one 1000x800 screen. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "../src/engine.h"
#include "../src/platform.h"

/* ------------------------------------------------------------ fake platform */

static double now_t, cur_x = 500, cur_y = 400;
static int    nscreens = 1;
static prect  scr[2] = {{0, 0, 1000, 800}, {1000, 0, 800, 600}};
static bool   ticking;
static int    clicks_down[3], clicks_up[3], last_clicks;
static unsigned last_buttons, last_click_mods;
static double scroll_x, scroll_y;
static overlay_t last_ov;

int plat_screens(prect *out, int max)
{
    for (int i = 0; i < nscreens && i < max; i++) out[i] = scr[i];
    return nscreens;
}
void plat_cursor(double *x, double *y) { *x = cur_x; *y = cur_y; }
void plat_move(double x, double y, unsigned buttons, unsigned mods)
{
    (void)mods;
    cur_x = x;
    cur_y = y;
    last_buttons = buttons;
}
void plat_button(int b, bool down, int clicks, double x, double y, unsigned mods)
{
    (void)x; (void)y;
    if (down) clicks_down[b]++; else clicks_up[b]++;
    last_clicks = clicks;
    last_click_mods = mods;
}
void plat_scroll(double dx, double dy, unsigned mods) { (void)mods; scroll_x += dx; scroll_y += dy; }
void plat_overlay(const overlay_t *o) { last_ov = *o; }
void plat_ticks(bool on) { ticking = on; }
double plat_now(void) { return now_t; }
double plat_double_click_interval(void) { return 0.5; }
void plat_log(const char *fmt, ...) { (void)fmt; }

/* ------------------------------------------------------------ helpers */

static int failures, checks;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define NEAR(a, b) (fabs((a) - (b)) < 0.01)

static void reset(const char *conf)
{
    config c;
    char err[256];
    bool ok = config_parse(conf ? conf : config_default_text(), &c, err, sizeof err);
    if (!ok) fprintf(stderr, "config error: %s\n", err);
    CHECK(ok);
    engine_use_config(&c);
    now_t = 100;
    cur_x = 500;
    cur_y = 400;
    nscreens = 1;
    memset(clicks_down, 0, sizeof clicks_down);
    memset(clicks_up, 0, sizeof clicks_up);
    scroll_x = scroll_y = 0;
    last_buttons = 0;
    memset(&last_ov, 0, sizeof last_ov);
}

static bool press(keyid k, unsigned mods) { return engine_key(k, mods, true, false); }
static bool lift(keyid k, unsigned mods) { return engine_key(k, mods, false, false); }
static bool tap(keyid k, unsigned mods) { bool s = press(k, mods); lift(k, mods); return s; }

static void run_for(double seconds)
{
    for (double t = 0; t < seconds - 1e-9; t += 1.0 / 120) {
        now_t += 1.0 / 120;
        engine_tick(now_t);
    }
}

static int mode_named(const char *name) { return config_mode_index(engine_config(), name); }

/* ------------------------------------------------------------ tests */

static void test_default_config_parses(void)
{
    config c;
    char err[256];
    CHECK(config_parse(config_default_text(), &c, err, sizeof err));
    CHECK(config_mode_index(&c, "normal") > 0);
    CHECK(config_mode_index(&c, "hint") > 0);
    CHECK(config_mode_index(&c, "grid") > 0);
    CHECK(config_mode_index(&c, "scroll") > 0);
    CHECK(c.nmodtaps == 3);
    CHECK(c.color_indicator == 0x4cc3bcff);
    CHECK(c.color_hint_bg == 0x15191deeu);
    CHECK(c.passthrough == MOD_SUPER);
    const binding *b = config_lookup(&c, 0, KEY_M, MOD_SUPER);
    CHECK(b && b->cmds[0].type == CMD_MODE);
    b = config_lookup(&c, config_mode_index(&c, "normal"), KEY_RETURN, 0);
    CHECK(b && b->ncmds == 2 && b->cmds[0].type == CMD_CLICK && b->cmds[1].type == CMD_MODE && b->cmds[1].arg == 0);
}

static void test_config_errors(void)
{
    config c;
    char err[256];
    CHECK(!config_parse("bindsym Super+q mode nowhere\n", &c, err, sizeof err));
    CHECK(strstr(err, "nowhere") != NULL);
    CHECK(!config_parse("bindsym $mod+q nop\n", &c, err, sizeof err));
    CHECK(strstr(err, "undefined variable: $mod") != NULL);
    CHECK(!config_parse("mode \"a\" {\nbindsym h move sideways\n}\n", &c, err, sizeof err));
    CHECK(strstr(err, "line 2") != NULL);
    CHECK(!config_parse("bindsym Hyper+h move left\n", &c, err, sizeof err));
    CHECK(!config_parse("mode \"a\" {\n", &c, err, sizeof err));
    CHECK(!config_parse("speed fast\n", &c, err, sizeof err));
    CHECK(!config_parse("hint_chars aa\n", &c, err, sizeof err));
    CHECK(!config_parse("frobnicate 3\n", &c, err, sizeof err));
    CHECK(config_parse("set $m Ctrl\nset $mm $m+Alt\nbindsym $mm+x nop # comment\n", &c, err, sizeof err));
    CHECK(c.nbinds == 1 && c.binds[0].mods == (MOD_CTRL | MOD_ALT) && c.binds[0].key == KEY_X);
    /* a later binding for the same chord wins */
    CHECK(config_parse("bindsym x nop\nbindsym x reload\n", &c, err, sizeof err));
    CHECK(c.nbinds == 1 && c.binds[0].cmds[0].type == CMD_RELOAD);
}

static void test_activation_swallows_only_bound_keys(void)
{
    reset(NULL);
    CHECK(!press(KEY_H, 0));                 /* default mode: typing goes to apps */
    CHECK(!lift(KEY_H, 0));
    CHECK(!press(KEY_LSUPER, MOD_SUPER));    /* modifiers always pass */
    CHECK(press(KEY_M, MOD_SUPER));          /* $mod+m swallowed */
    CHECK(engine_mode() == mode_named("normal"));
    CHECK(ticking && last_ov.visible && last_ov.indicator);
    CHECK(lift(KEY_M, MOD_SUPER));           /* and so is its key-up */
    CHECK(!lift(KEY_LSUPER, 0));
    CHECK(press(KEY_W, 0));                  /* unbound keys don't leak in a mode */
    CHECK(lift(KEY_W, 0));
    CHECK(!press(KEY_C, MOD_SUPER));         /* but Cmd+C passes through */
    CHECK(!lift(KEY_C, MOD_SUPER));
    CHECK(press(KEY_ESCAPE, 0));
    CHECK(engine_mode() == 0 && !ticking && !last_ov.visible);
    CHECK(lift(KEY_ESCAPE, 0));              /* key-up after leaving is still swallowed */
}

static void test_move_accelerates_and_stops(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    press(KEY_L, 0);
    CHECK(NEAR(cur_x, 512));                 /* immediate step */
    run_for(0.1);
    double after_short = cur_x;
    CHECK(after_short > 512 + 30 && after_short < 512 + 60);  /* ~300 px/s plus acceleration */
    run_for(0.1);
    double second = cur_x - after_short;
    CHECK(second > after_short - 512);       /* faster in the second 100 ms */
    lift(KEY_L, 0);
    double stopped = cur_x;
    run_for(0.2);
    CHECK(cur_x == stopped);
    CHECK(cur_y == 400);
}

static void test_move_clamps_to_screen(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    press(KEY_H, 0);
    run_for(3);
    lift(KEY_H, 0);
    CHECK(cur_x == 0);
    press(KEY_J, 0);
    run_for(3);
    lift(KEY_J, 0);
    CHECK(cur_y == 799);
}

static void test_move_crosses_to_second_screen(void)
{
    reset(NULL);
    nscreens = 2;
    engine_enter_mode(mode_named("normal"));
    press(KEY_L, 0);
    run_for(1.5);
    lift(KEY_L, 0);
    CHECK(cur_x > 1000);                     /* moved onto the right display */
    CHECK(cur_x <= 1799);
}

static void test_speed_modifiers(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    press(KEY_LALT, MOD_ALT);                 /* slow: D on the Corne */
    press(KEY_L, MOD_ALT);                    /* Alt+l is unbound, falls back to l */
    CHECK(NEAR(cur_x, 500 + 12 * 0.2));
    run_for(0.5);
    lift(KEY_L, MOD_ALT);
    lift(KEY_LALT, 0);
    double slow = cur_x - 500;
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    press(KEY_L, 0);
    run_for(0.5);
    lift(KEY_L, 0);
    double normal = cur_x - 500;
    CHECK(slow < normal * 0.3);
}

static void test_modtap_alias(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    /* holding J on the Corne sends right Shift after the tapping term */
    CHECK(!press(KEY_RSHIFT, MOD_SHIFT));
    CHECK(NEAR(cur_y, 412));
    run_for(0.2);
    CHECK(cur_y > 450);
    lift(KEY_RSHIFT, 0);
    double y = cur_y;
    run_for(0.2);
    CHECK(cur_y == y);
    /* the alias does not count as Shift: no fast multiplier, and Shift+o is not hit */
    press(KEY_RSHIFT, MOD_SHIFT);
    CHECK(tap(KEY_O, MOD_SHIFT));           /* o = screen next, not Shift+o */
    lift(KEY_RSHIFT, 0);
    /* in the default mode the modifier is left alone */
    engine_enter_mode(0);
    double y0 = cur_y;
    CHECK(!press(KEY_RSHIFT, MOD_SHIFT));
    run_for(0.1);
    CHECK(cur_y == y0);
    lift(KEY_RSHIFT, 0);
}

static void test_click_and_double_click(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    tap(KEY_SPACE, 0);
    CHECK(clicks_down[BTN_LEFT] == 1 && clicks_up[BTN_LEFT] == 1 && last_clicks == 1);
    now_t += 0.2;
    tap(KEY_M, 0);
    CHECK(last_clicks == 2);
    now_t += 0.2;
    tap(KEY_SPACE, 0);
    CHECK(last_clicks == 3);
    now_t += 1;
    tap(KEY_SPACE, 0);
    CHECK(last_clicks == 1);
    tap(KEY_PERIOD, 0);
    CHECK(clicks_down[BTN_RIGHT] == 1);
    tap(KEY_COMMA, 0);
    CHECK(clicks_down[BTN_MIDDLE] == 1);
    /* Shift+click keeps Shift */
    tap(KEY_SPACE, MOD_SHIFT);
    CHECK(last_click_mods == MOD_SHIFT);
    /* Enter clicks and leaves */
    tap(KEY_RETURN, 0);
    CHECK(engine_mode() == 0);
}

static void test_drag(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    tap(KEY_V, 0);
    CHECK(clicks_down[BTN_LEFT] == 1 && clicks_up[BTN_LEFT] == 0);
    press(KEY_L, 0);
    run_for(0.1);
    lift(KEY_L, 0);
    CHECK(last_buttons == 1u << BTN_LEFT);    /* moves are drags */
    CHECK(last_ov.dragging);
    tap(KEY_SPACE, 0);                         /* a click drops it */
    CHECK(clicks_up[BTN_LEFT] == 1 && clicks_down[BTN_LEFT] == 1);
    tap(KEY_V, 0);                             /* leaving a mode drops a held button */
    tap(KEY_ESCAPE, 0);
    CHECK(clicks_up[BTN_LEFT] == 2);
}

static void test_scroll(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    press(KEY_N, 0);
    CHECK(NEAR(scroll_y, 40));
    run_for(0.25);
    lift(KEY_N, 0);
    CHECK(scroll_y > 200);
    CHECK(cur_y == 400);                       /* scrolling doesn't move the cursor */
    tap(KEY_S, 0);
    CHECK(engine_mode() == mode_named("scroll"));
    scroll_x = 0;
    press(KEY_H, 0);
    run_for(0.1);
    lift(KEY_H, 0);
    CHECK(scroll_x < -40);
}

static void test_hints(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("normal"));
    tap(KEY_F, 0);
    CHECK(engine_mode() == mode_named("hint"));
    CHECK(last_ov.nhints == 14 * 11);           /* 1000/70 x 800/70 */
    CHECK(strlen(last_ov.hints[0].label) == 2);
    /* the second hint on the first row is "as" */
    const hint_t *h = &last_ov.hints[1];
    CHECK(!strcmp(h->label, "as"));
    double hx = h->x, hy = h->y;
    tap(KEY_A, 0);
    CHECK(!strcmp(last_ov.typed, "a"));
    tap(KEY_BACKSPACE, 0);
    CHECK(!strcmp(last_ov.typed, ""));
    tap(KEY_A, 0);
    tap(KEY_S, 0);
    CHECK(NEAR(cur_x, hx) && NEAR(cur_y, hy));
    CHECK(engine_mode() == mode_named("normal"));
    /* direct entry with $mod+Shift+m from anywhere */
    engine_enter_mode(0);
    CHECK(press(KEY_M, MOD_SUPER | MOD_SHIFT));
    CHECK(engine_mode() == mode_named("hint"));
}

static void test_hints_stay_two_letters_on_big_screens(void)
{
    reset(NULL);
    nscreens = 2;
    scr[0] = (prect){0, 0, 3840, 2160};
    engine_enter_mode(mode_named("hint"));
    CHECK(last_ov.nhints <= 26 * 26);
    CHECK(strlen(last_ov.hints[last_ov.nhints - 1].label) == 2);
    scr[0] = (prect){0, 0, 1000, 800};
}

static void test_grid(void)
{
    reset(NULL);
    engine_enter_mode(mode_named("grid"));
    CHECK(NEAR(cur_x, 500) && NEAR(cur_y, 400));
    CHECK(last_ov.grid);
    tap(KEY_L, 0);                              /* right half */
    CHECK(NEAR(cur_x, 750) && NEAR(cur_y, 400));
    tap(KEY_K, 0);                              /* its top half */
    CHECK(NEAR(cur_x, 750) && NEAR(cur_y, 200));
    tap(KEY_BACKSPACE, 0);
    CHECK(NEAR(cur_x, 750) && NEAR(cur_y, 400));
    tap(KEY_H, 0);
    CHECK(NEAR(cur_x, 625));
    CHECK(NEAR(last_ov.grid_rect.w, 250));
    tap(KEY_RETURN, 0);
    CHECK(clicks_down[BTN_LEFT] == 1 && engine_mode() == 0);
}

static void test_escape_always_exits(void)
{
    reset("bindsym x mode trap\nmode \"trap\" {\nbindsym y nop\n}\n");
    tap(KEY_X, 0);
    CHECK(engine_mode() == 1);
    tap(KEY_ESCAPE, 0);
    CHECK(engine_mode() == 0);
}

static void test_center_and_screens(void)
{
    reset(NULL);
    nscreens = 2;
    cur_x = 10;
    cur_y = 10;
    engine_enter_mode(mode_named("normal"));
    tap(KEY_Z, 0);
    CHECK(NEAR(cur_x, 500) && NEAR(cur_y, 400));
    tap(KEY_O, 0);
    CHECK(NEAR(cur_x, 1400) && NEAR(cur_y, 300));
    tap(KEY_O, 0);
    CHECK(NEAR(cur_x, 500));
    tap(KEY_O, MOD_SHIFT);
    CHECK(NEAR(cur_x, 1400));
}

int main(void)
{
    test_default_config_parses();
    test_config_errors();
    test_activation_swallows_only_bound_keys();
    test_move_accelerates_and_stops();
    test_move_clamps_to_screen();
    test_move_crosses_to_second_screen();
    test_speed_modifiers();
    test_modtap_alias();
    test_click_and_double_click();
    test_drag();
    test_scroll();
    test_hints();
    test_hints_stay_two_letters_on_big_screens();
    test_grid();
    test_escape_always_exits();
    test_center_and_screens();
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
