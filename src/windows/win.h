/* Shared by the files of the Windows backend; the UI uses app.h instead.
 * Everything here belongs to the engine's thread unless it says otherwise. */
#ifndef I3M_WIN_H
#define I3M_WIN_H

#include "sdk.h"

#include <stdbool.h>
#include <stddef.h>

#include "../engine.h"
#include "../platform.h"
#include "app.h"

#define MAX_MONITORS 16
#define WIN_SIGNATURE 0x69334D31      /* "i3M1" in dwExtraInfo marks the input we send ourselves */

/* ---- win.c ---- */
extern HINSTANCE win_instance;
extern bool win_keys_only;
void win_post_event(int event);        /* to the UI, if it runs */
void win_post_key(keyid key, unsigned mods, bool down, int native);
void win_set_problem(const char *text);
/* Input goes out once the hook has answered, so that nothing we send makes a
 * key wait; win_flush sends it. */
void win_send(const INPUT *in, int n);
void win_flush(void);
void win_leave_modes(void);

typedef struct { RECT r, work; double scale; bool primary; char name[32]; } win_monitor;
int  win_monitors(win_monitor *out, int max);
void win_read_monitors(void);
win_monitor win_monitor_at(double x, double y);   /* the nearest one */

/* UTF-8 to UTF-16 into buf, always terminated; returns buf. Any thread. */
wchar_t *win_wide(const char *s, wchar_t *buf, int len);
char    *win_utf8(const wchar_t *s, char *buf, int len);
/* The last Windows error as a sentence, without its full stop. Any thread. */
const char *win_error(DWORD code, char *buf, int len);

/* ---- keyboard.c ---- */
bool kb_install(void);                 /* the hook; false when Windows refused */
void kb_uninstall(void);
void kb_reinstall(const char *why);
void kb_forget(void);                  /* key-ups went by unseen: every key counts as up */
bool kb_is_down(keyid key);
void kb_config_changed(void);
void kb_front_changed(void);           /* another window came to the front */
const char *kb_front(void);             /* the program in front, "firefox.exe" */
const char *kb_blocked(void);           /* the same, when it runs as administrator and we don't */
bool kb_excluded(void);
bool kb_paused(void);
/* The program a window belongs to, looking into the frames of Store apps. Any thread. */
bool win_exe_of(HWND w, char *exe, int len, DWORD *process);
void kb_set_paused(bool paused);
void kb_capture(bool on, bool swallow);
/* SendInput items that put the modifiers in `mods` which the apps don't see
 * around a click; returns how many were written (at most 4). */
int  kb_modifiers_for(unsigned mods, bool down, INPUT *out);

/* ---- overlay.c ---- */
bool ov_init(void);
void ov_flush(void);                   /* draws what plat_overlay was last told */
void ov_refresh(void);                 /* the mode or the config changed */
void ov_screens_changed(void);
void ov_cheat_sheet(bool show);
bool ov_cheat_sheet_on(void);
void ov_shutdown(void);

#endif
