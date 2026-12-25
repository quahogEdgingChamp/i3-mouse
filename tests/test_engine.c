/* Engine and config tests against a fake platform: one 1000x800 screen. */
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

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
#ifdef _WIN32
static double scale2 = 1;                 /* of the second screen */
double plat_scale(double x, double y) { (void)y; return x >= 1000 ? scale2 : 1; }
#endif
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
    CHECK(!config_parse("hint_chars aA\n", &c, err, sizeof err));        /* the same key twice */
    CHECK(config_parse("hint_chars ASDF\n", &c, err, sizeof err) && !strcmp(c.hint_chars, "asdf"));
    CHECK(!config_parse("frobnicate 3\n", &c, err, sizeof err));
    CHECK(config_parse("set $m Ctrl\nset $mm $m+Alt\nbindsym $mm+x nop # comment\n", &c, err, sizeof err));
    CHECK(c.nbinds == 1 && c.binds[0].mods == (MOD_CTRL | MOD_ALT) && c.binds[0].key == KEY_X);
    /* a variable that would not fit is an error, not silently cut short */
    char longset[300];
    snprintf(longset, sizeof longset, "set $v %0200d\n", 0);
    CHECK(!config_parse(longset, &c, err, sizeof err) && strstr(err, "too long") != NULL);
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

static void test_config_get_and_edit(void)
{
    const char *text =
        "set $mod Super\n"
        "set $toggle $mod+m\n"
        "speed           300     # speed the moment\n"
        "color grid #4cc3bc\n"
        "  exclude_app com.a\n"
        "mode \"normal\" {\n"
        "    speed 999\n"
        "    bindsym h move left\n"
        "}\n"
        "exclude_app com.b\n";
    char v[64];
    CHECK(config_get(text, "speed", v, sizeof v) && !strcmp(v, "300"));
    CHECK(config_get(text, "set $toggle", v, sizeof v) && !strcmp(v, "$mod+m"));
    CHECK(config_get(text, "color grid", v, sizeof v) && !strcmp(v, "#4cc3bc"));
    CHECK(!config_get(text, "color hint_bg", v, sizeof v));
    CHECK(!config_get(text, "max_speed", v, sizeof v));

    /* replacing keeps the comment column and leaves the mode block alone */
    const char *one[] = {"1450"};
    char *e = config_edit(text, "speed", one, 1);
    CHECK(e && strstr(e, "speed           1450    # speed the moment\n"));
    CHECK(e && strstr(e, "    speed 999\n"));
    free(e);
    const char *shortv[] = {"5"};
    e = config_edit(text, "speed", shortv, 1);
    CHECK(e && strstr(e, "speed           5       # speed the moment\n"));
    free(e);

    /* a missing key goes before the first mode block */
    const char *ms[] = {"2000"};
    e = config_edit(text, "max_speed", ms, 1);
    CHECK(e && strstr(e, "max_speed 2000\nmode \"normal\""));
    free(e);

    /* lists: reuse, append after the last, drop the surplus */
    const char *apps3[] = {"com.x", "com.y", "com.z"};
    e = config_edit(text, "exclude_app", apps3, 3);
    CHECK(e && strstr(e, "  exclude_app com.x\n") && strstr(e, "}\nexclude_app com.y\nexclude_app com.z\n"));
    free(e);
    e = config_edit(text, "exclude_app", NULL, 0);
    CHECK(e && !strstr(e, "exclude_app"));
    free(e);

    /* every edit of the default config still parses, with the new values */
    const char *sp[] = {"450"}, *col[] = {"#ff0000"}, *tg[] = {"Ctrl+Alt+j"}, *hc[] = {"yes"}, *ex[] = {"com.apple.Terminal"};
    char *a = config_edit(config_default_text(), "speed", sp, 1);
    char *b = a ? config_edit(a, "color indicator", col, 1) : NULL;
    char *c2 = b ? config_edit(b, "set $toggle", tg, 1) : NULL;
    char *d = c2 ? config_edit(c2, "hint_click", hc, 1) : NULL;
    char *f = d ? config_edit(d, "exclude_app", ex, 1) : NULL;
    config c;
    char err[256];
    CHECK(f && config_parse(f, &c, err, sizeof err));
    CHECK(c.speed == 450 && c.color_indicator == 0xff0000ff && c.hint_click);
    CHECK(c.nexclude_apps == 1 && !strcmp(c.exclude_apps[0], "com.apple.Terminal"));
    const binding *bb = config_lookup(&c, 0, KEY_J, MOD_CTRL | MOD_ALT);
    CHECK(bb && bb->cmds[0].type == CMD_MODE && bb->cmds[0].arg == config_mode_index(&c, "normal"));
    bb = config_lookup(&c, config_mode_index(&c, "normal"), KEY_J, MOD_CTRL | MOD_ALT);
    CHECK(bb && bb->cmds[0].type == CMD_MODE && bb->cmds[0].arg == 0);
    CHECK(!config_lookup(&c, 0, KEY_M, MOD_SUPER));
    free(a); free(b); free(c2); free(d); free(f);
}

static int events[3];
static void on_event(int ev) { if (ev >= 0 && ev < 3) events[ev]++; }

static void test_events_help_and_idle(void)
{
    reset(NULL);
    memset(events, 0, sizeof events);
    engine_set_listener(on_event);
    tap(KEY_M, MOD_SUPER);
    CHECK(events[ENGINE_EVENT_MODE] == 1);
    CHECK(tap(KEY_SLASH, MOD_SHIFT));             /* ? is swallowed and asks for help */
    CHECK(events[ENGINE_EVENT_HELP] == 1);
    tap(KEY_ESCAPE, 0);
    CHECK(events[ENGINE_EVENT_MODE] == 2);
    engine_set_listener(NULL);

    reset("idle_timeout 2\nbindsym Super+m mode normal\nmode \"normal\" {\nbindsym h move left\n}\n");
    tap(KEY_M, MOD_SUPER);
    run_for(1.5);
    tap(KEY_H, 0);                                 /* a key restarts the clock */
    run_for(1.5);
    CHECK(engine_mode() == mode_named("normal"));
    run_for(1);
    CHECK(engine_mode() == 0);
}

static void test_hint_click(void)
{
    reset("hint_click yes\nhint_then default\nhint_chars ab\nhint_spacing 400\nbindsym Super+f mode hint\nmode \"hint\" {\n}\n");
    tap(KEY_F, MOD_SUPER);
    CHECK(last_ov.nhints == 4);
    tap(KEY_B, 0);
    tap(KEY_A, 0);                                 /* "ba": bottom-left */
    CHECK(engine_mode() == 0);
    CHECK(clicks_down[BTN_LEFT] == 1 && clicks_up[BTN_LEFT] == 1);
    CHECK(NEAR(cur_x, 250) && NEAR(cur_y, 600));
}

static bool down_keys[KEY_COUNT];
static bool fake_is_down(keyid k) { return down_keys[k]; }

static void test_sync_keys(void)
{
    reset(NULL);
    memset(down_keys, 0, sizeof down_keys);
    tap(KEY_M, MOD_SUPER);
    press(KEY_L, 0);                               /* l held, its key-up gets lost */
    down_keys[KEY_L] = true;
    run_for(0.2);
    double x = cur_x;
    CHECK(x > 500);
    engine_sync_keys(fake_is_down);                /* still down: nothing changes */
    run_for(0.2);
    CHECK(cur_x > x);
    down_keys[KEY_L] = false;
    engine_sync_keys(fake_is_down);
    x = cur_x;
    run_for(0.3);
    CHECK(NEAR(cur_x, x));                         /* stopped */
    CHECK(!lift(KEY_L, 0));                        /* the late key-up is no longer swallowed */

    /* a modtap: RShift stands in for j; losing its release stops the motion */
    press(KEY_RSHIFT, MOD_SHIFT);
    down_keys[KEY_RSHIFT] = true;
    run_for(0.2);
    double y = cur_y;
    CHECK(y > 400);
    down_keys[KEY_RSHIFT] = false;
    engine_sync_keys(fake_is_down);
    y = cur_y;
    run_for(0.3);
    CHECK(NEAR(cur_y, y));
}

static void test_lost_key_up_does_not_linger(void)
{
    reset(NULL);
    tap(KEY_M, MOD_SUPER);
    CHECK(press(KEY_ESCAPE, 0));                   /* leaves the mode; its key-up gets lost */
    CHECK(engine_mode() == 0);
    CHECK(!press(KEY_ESCAPE, 0));                  /* typing again: down and up both reach the app */
    CHECK(!lift(KEY_ESCAPE, 0));
}

static void test_idle_ignores_held_keys(void)
{
    reset("idle_timeout 1\nmodtap RShift j\nbindsym Super+m mode normal\n"
          "mode \"normal\" {\nbindsym j scroll down\n}\n");
    tap(KEY_M, MOD_SUPER);
    press(KEY_J, 0);
    run_for(2.5);                                  /* held, with no repeats: still busy */
    CHECK(engine_mode() == mode_named("normal"));
    lift(KEY_J, 0);
    press(KEY_RSHIFT, MOD_SHIFT);                  /* the modtap alias counts as held too */
    run_for(2.5);
    CHECK(engine_mode() == mode_named("normal"));
    lift(KEY_RSHIFT, 0);
    run_for(1.5);
    CHECK(engine_mode() == 0);
}

static void test_config_error_falls_back(void)
{
#ifdef _WIN32
    char path[] = "build/i3m-test-XXXXXX";     /* make test runs in the repository */
#else
    char path[] = "/tmp/i3m-test-XXXXXX";
#endif
    int fd = mkstemp(path);
    CHECK(fd >= 0);
    const char *bad = "speed fast\n";
    CHECK(write(fd, bad, strlen(bad)) == (ssize_t)strlen(bad));
    close(fd);
    char err[256];
    CHECK(!engine_init(path, false, err, sizeof err));
    CHECK(strstr(engine_last_error(), "line 1") != NULL);
    CHECK(engine_config()->nmodes > 1);            /* runs on the built-in default */
    FILE *f = fopen(path, "w");
    fputs("speed 123\n", f);
    fclose(f);
    CHECK(engine_reload());
    CHECK(engine_last_error()[0] == 0 && engine_config()->speed == 123);
    unlink(path);
}

static void test_config_encodings(void)
{
    char *t = config_decode("\xef\xbb\xbfspeed 5\n", 11);
    CHECK(t && !strcmp(t, "speed 5\n"));
    free(t);
    t = config_decode("speed 5\n", 8);
    CHECK(t && !strcmp(t, "speed 5\n"));
    free(t);
    /* "aé€" and a character outside the BMP, UTF-16 in both byte orders */
    static const char le[] = "\xff\xfe" "a\0" "\xe9\0" "\xac\x20" "\x3d\xd8" "\x00\xde";
    static const char be[] = "\xfe\xff" "\0a" "\0\xe9" "\x20\xac" "\xd8\x3d" "\xde\x00";
    const char *want = "a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80";
    t = config_decode(le, sizeof le - 1);
    CHECK(t && !strcmp(t, want));
    free(t);
    t = config_decode(be, sizeof be - 1);
    CHECK(t && !strcmp(t, want));
    free(t);
    t = config_decode("\xff\xfe\x3d\xd8", 4);              /* half a surrogate pair */
    CHECK(t && !strcmp(t, "\xef\xbf\xbd"));
    free(t);
    t = config_decode("", 0);
    CHECK(t && !t[0]);
    free(t);
}

/* Windows line ends parse, and editing keeps them. */
static void test_crlf(void)
{
    const char *crlf = "speed 5\r\nstep 9     # tap\r\nmode \"normal\" {\r\n    bindsym h move left\r\n}\r\n";
    config c;
    char err[256];
    CHECK(config_parse(crlf, &c, err, sizeof err) && c.speed == 5 && c.step == 9);
    const char *v[] = {"7"};
    char *out = config_edit(crlf, "speed", v, 1);
    CHECK(out && !strncmp(out, "speed 7\r\nstep 9     # tap\r\n", 27));
    free(out);
    out = config_edit(crlf, "max_speed", v, 1);
    CHECK(out && strstr(out, "max_speed 7\r\nmode"));
    free(out);
    out = config_edit(crlf, "step", v, 1);
    CHECK(out && strstr(out, "step 7     # tap\r\nmode"));
    free(out);
}

#ifdef _WIN32
/* Points on a display at 200 %: twice the pixels per point for speed, steps and hints. */
static void test_display_scale(void)
{
    reset(NULL);
    nscreens = 2;
    scr[1] = (prect){1000, 0, 2000, 1600};
    scale2 = 2;
    cur_x = 1500;
    cur_y = 800;
    tap(KEY_M, MOD_SUPER);
    tap(KEY_L, 0);
    CHECK(NEAR(cur_x, 1500 + 2 * engine_config()->step));
    cur_x = 500;
    tap(KEY_L, 0);
    CHECK(NEAR(cur_x, 500 + engine_config()->step));
    tap(KEY_F, 0);
    int near = 0, far = 0;
    for (int i = 0; i < last_ov.nhints; i++) *(last_ov.hints[i].x < 1000 ? &near : &far) += 1;
    CHECK(near == far);                        /* the same size in points, so as many hints */
    tap(KEY_ESCAPE, 0);
    scr[1] = (prect){1000, 0, 800, 600};
    scale2 = 1;
}
#endif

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
    test_config_get_and_edit();
    test_events_help_and_idle();
    test_hint_click();
    test_sync_keys();
    test_config_error_falls_back();
    test_lost_key_up_does_not_linger();
    test_idle_ignores_held_keys();
    test_config_encodings();
    test_crlf();
#ifdef _WIN32
    test_display_scale();
#endif
    printf("%d checks, %d failed\n", checks, failures);
    return failures != 0;
}
