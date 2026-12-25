/* What the portable engine needs from an operating system backend, and what the
 * backend calls back into. One backend per OS: src/macos/, src/linux/ and
 * src/windows/. Coordinates are global, in points, origin at the top-left of
 * the primary display, y growing downward. On Windows they are pixels, since
 * every display may have a scale of its own there: see plat_scale. */
#ifndef I3M_PLATFORM_H
#define I3M_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

#include "keys.h"

typedef struct { double x, y, w, h; } prect;

typedef struct { double x, y; char label[8]; } hint_t;

/* Everything the overlay should show. The backend redraws when called. */
typedef struct {
    bool          visible;        /* false: hide everything */
    bool          indicator;      /* ring around the cursor */
    bool          dragging;       /* a button is held down */
    double        cx, cy;         /* cursor position for the indicator */
    int           nhints;
    const hint_t *hints;
    const char   *typed;          /* hints not starting with this are hidden */
    bool          grid;
    prect         grid_rect;
} overlay_t;

/* ---- implemented by each backend ---- */
int    plat_screens(prect *out, int max);              /* active displays, primary first */
void   plat_cursor(double *x, double *y);
/* buttons: bitmask of held buttons (1 << BTN_*), mods: MOD_* bits for the event */
void   plat_move(double x, double y, unsigned buttons, unsigned mods);
void   plat_button(int button, bool down, int clicks, double x, double y, unsigned mods);
/* dx, dy in points; dy > 0 shows content further down, dx > 0 content to the right */
void   plat_scroll(double dx, double dy, unsigned mods);
void   plat_overlay(const overlay_t *o);
void   plat_ticks(bool on);                             /* call engine_tick ~120 times/s */
double plat_now(void);                                   /* monotonic seconds */
/* Units of the coordinates above per point, for the display at x, y: speeds,
 * steps and hint spacing are in points. 1 where coordinates are points. */
#ifdef _WIN32
double plat_scale(double x, double y);
#else
static inline double plat_scale(double x, double y) { (void)x; (void)y; return 1; }
#endif
double plat_double_click_interval(void);
void   plat_log(const char *fmt, ...);

/* Runs the event loop until quit. keys_only: only report keys (i3-mouse --keys). */
int    plat_main(bool keys_only);
void   plat_quit(void);

/* ---- implemented by the portable side, called by the backend ---- */
/* A key event. Returns true when it must be swallowed (not delivered to apps).
 * native is the OS key code, for --keys output. */
bool input_key(keyid key, unsigned mods, bool down, bool repeat, int native);
void engine_tick(double now);
bool engine_reload(void);
void engine_shutdown(void);

/* --selftest (src/selftest.c). A backend that supports it calls selftest_step()
 * once the OS lets it post events, then again after each returned delay in
 * seconds, until it returns < 0; then exits with selftest_failures() != 0. */
extern bool app_selftest;
double selftest_step(void);
int    selftest_failures(void);

#endif
