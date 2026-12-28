/* Internals shared by the files of the X11 backend:
 *   x11.c       the X connection and main loop, pointer and monitors, startup,
 *               shutdown, the log file and the app_* services of app.h
 *   keyboard.c  keys, grabs, conflicts, pause, excluded apps and key capture
 *   wheel.c     wheel clicks, through a real pointer's scroll axes
 *   overlay.c   the ring, hint, grid and cheat sheet windows
 *   session.c   sleep, the lock screen and screen lockers
 *   doctor.c    i3-mouse --doctor
 * Nothing here is part of a contract; app.h and platform.h are. */
#ifndef I3M_LINUX_X11_H
#define I3M_LINUX_X11_H

#include <X11/Xlib.h>
#include <stdbool.h>
#include <stddef.h>

#include "../platform.h"

#define MAX_MONITORS 16

extern Display *xdpy;            /* NULL until plat_main or app_doctor opens it */
extern Window   xroot;
extern int      xscreen;
extern bool     x_keys_only;     /* i3-mouse --keys */

/* ---- x11.c ---- */
bool        x_open(void);                       /* opens the display; false: app_problem() says why */
void        x_set_problem(const char *fmt, ...); /* the sentence app_problem() returns */
void        x_ui_event(int event);              /* to ui_event(), once the UI runs */
Atom        x_atom(const char *name);
/* Collects X errors instead of logging them, for requests that may fail on
 * purpose (a grab someone else holds, a window that just went away). The end
 * waits for the server and returns the first error code, or 0. Not nested. */
void        x_trap_begin(void);
int         x_trap_end(void);
/* A property of 32-bit items (Xlib hands them out as longs); free with XFree.
 * NULL when the window or the property is not there. */
unsigned long *x_longs(Window w, Atom prop, Atom type, unsigned long *n);
/* WM_CLASS of a window; false (and "" in both) when it has none. */
bool        x_wm_class(Window w, char *cls, size_t clslen, char *inst, size_t instlen);
int         x_monitors(prect *px, int max);    /* monitors in device pixels, primary first */
void        x_read_monitors(void);
double      x_read_scale(void);                 /* Xft.dpi / 96 from RESOURCE_MANAGER, at least 1 */
void        x_finish_click(void);               /* releases a click's button: before anything else the pointer does */
Window      x_ident(void);                      /* the running copy's marker window, or None */
#define     X_IDENT_SELECTION "_I3MOUSE_S%d"     /* owned by x_ident() on screen %d */
#define     X_HELD_PROPERTY   "_I3MOUSE_HELD"    /* on x_ident(): the chords it grabs, one per line */
const char *x_wayland(void);                    /* why this looks like Wayland, or NULL */
void        x_log_path(char *out, size_t len);  /* where the log file goes */

/* ---- keyboard.c ---- */
bool        kb_init(void);                      /* false: no XInput 2.2 */
bool        kb_event(XEvent *e);                /* true when the event was the keyboard's */
void        kb_sync(void);                      /* grabs to match the mode, pause, focus and capture */
void        kb_regrab(void);                    /* forgets the passive grabs and takes them again */
void        kb_resync(void);                    /* re-reads which keys are held */
void        kb_front_refresh(void);             /* the focused window changed, or the exclusions did */
/* Leaves every mode and lets go of the keyboard: sleep, lock, a screen locker.
 * quiet: say nothing when there was nothing to let go of. */
void        kb_suspend(const char *why, bool quiet);
void        kb_wake(void);                      /* after sleep or unlock: held keys and grabs again */
void        kb_shutdown(void);                  /* drops every grab */
/* Tries to grab the chord on the root window: 0 free, 1 taken there, -1 no such key. */
int         kb_probe_chord(keyid key, unsigned mods);

/* ---- wheel.c (and plat_scroll) ---- */
void        wheel_pointer_used(void);           /* we moved or clicked through XTest */
void        wheel_describe(char *out, size_t len); /* how clicks go out, for --doctor */

/* ---- overlay.c ---- */
void        ov_init(void);
bool        ov_event(XEvent *e);
bool        ov_owns(Window w);
void        ov_screens_changed(void);
void        ov_refresh(bool reloaded);          /* the mode changed, or the config (reloaded): redraw */
void        ov_hide_all(void);

/* ---- session.c ---- */
void        session_start(void);                /* logind and screensaver signals, on GDBus */
bool        session_event(XEvent *e);           /* override-redirect windows that cover a monitor */

#endif
