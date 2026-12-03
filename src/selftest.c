/* i3-mouse --selftest: drives the real backend with injected keys and checks
 * that the cursor lands where the engine meant it to. It proves events are
 * actually being posted (i.e. the OS permission works) and the overlay shows.
 * The backend calls selftest_step() repeatedly, waiting the returned seconds. */
#include <math.h>
#include <string.h>

#include "engine.h"
#include "platform.h"

bool app_selftest;

static int step, fails;
static double start_x, start_y, cx, cy;
static prect scr;

static double last_x, last_y;   /* where the cursor was at this step */

static void check(bool ok, const char *what)
{
    plat_log("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) {
        plat_log("        the cursor is at %.0f,%.0f\n", last_x, last_y);
        fails++;
    }
}

static void key(keyid k, unsigned mods)
{
    input_key(k, mods, true, false, -1);
    input_key(k, mods, false, false, -1);
}

static bool in_mode(const char *name) { return !strcmp(engine_mode_name(), name); }

static bool near(double x, double y, double ex, double ey, double tol)
{
    return fabs(x - ex) <= tol && fabs(y - ey) <= tol;
}

int selftest_failures(void) { return fails; }

double selftest_step(void)
{
    double x, y;
    plat_cursor(&x, &y);
    last_x = x;
    last_y = y;
    switch (step++) {
    case 0:
        start_x = x;
        start_y = y;
        if (plat_screens(&scr, 1) < 1) { check(false, "found a display"); return -1; }
        plat_log("i3-mouse selftest on a %.0fx%.0f display\n", scr.w, scr.h);
        input_key(KEY_LSUPER, MOD_SUPER, true, false, -1);
        key(KEY_M, MOD_SUPER);
        input_key(KEY_LSUPER, 0, false, false, -1);
        check(in_mode("normal"), "$mod+m enters normal mode");
        key(KEY_Z, 0);
        return 0.4;
    case 1:
        check(near(x, y, scr.x + scr.w / 2, scr.y + scr.h / 2, 2), "z centres the cursor (events reach the OS)");
        cx = x;
        cy = y;
        input_key(KEY_L, 0, true, false, -1);
        return 0.5;
    case 2:
        input_key(KEY_L, 0, false, false, -1);
        check(x > cx + 100 && fabs(y - cy) < 2, "holding l glides right");
        key(KEY_F, 0);
        check(in_mode("hint"), "f opens hint mode");
        return 1.2;
    case 3:
        key(KEY_A, 0);
        key(KEY_S, 0);
        return 0.3;
    case 4:
        /* "as" is the second label of the first row on the primary display */
        check(in_mode("normal") && x > scr.x && x < scr.x + scr.w / 4 && y < scr.y + scr.h / 6,
              "typing a hint moves the cursor there and returns to normal");
        key(KEY_G, 0);
        check(in_mode("grid"), "g opens grid mode");
        return 0.6;
    case 5:
        key(KEY_L, 0);
        return 0.4;
    case 6:
        key(KEY_K, 0);
        return 0.6;
    case 7:
        check(near(x, y, scr.x + scr.w * 0.75, scr.y + scr.h * 0.25, 2), "grid l then k lands on the top-right quarter");
        key(KEY_ESCAPE, 0);
        check(in_mode("default"), "Escape leaves");
        return 0.2;
    default:
        plat_move(start_x, start_y, 0, 0);
        plat_log(fails ? "selftest: %d check(s) failed\n" : "selftest: all checks passed\n", fails);
        return -1;
    }
}
