/* Keys on X11. Keys are named by keycode, so a binding stays on its physical
 * key in any layout. The default mode's chords are passive grabs; while a mode
 * is on, an active keyboard grab takes every key, and is let go while a
 * passthrough modifier (Super) is held so Super chords reach i3. Both sit on
 * the window with the input focus, so that it never seems to lose the focus.
 * Around that sits everything that decides whether to grab at all: pause, an
 * excluded app in front, key capture for the shortcut recorder, sleep and
 * screen lockers. Only core grabs: ungrabbing an XInput 2 device grab after a
 * VT switch can crash the X server (libXi issue #11). */
#include <X11/XKBlib.h>
#include <X11/Xatom.h>
#include <X11/Xutil.h>
#include <X11/extensions/XInput2.h>
#include <X11/keysym.h>
#include <glib.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "../engine.h"
#include "app.h"
#include "describe.h"
#include "x11.h"

#define GRAB_RETRY_SECONDS   1.0    /* give up on XGrabKeyboard after this long */
#define GRAB_RETRY_MS        50
#define IDLE_RELEASE_SECONDS 300.0  /* let go of an untouched keyboard grab after this long */
#define IDLE_CHECK_SECONDS   10
#define MAX_CONFLICTS        32

/* ------------------------------------------------------------------ key codes */

/* X keycodes are evdev scancodes + 8, so they name physical keys whatever the
 * layout (us, ru, ...) is. */
static const struct { int code; keyid key; } KEYMAP[] = {
    {9, KEY_ESCAPE},
    {10, KEY_1}, {11, KEY_2}, {12, KEY_3}, {13, KEY_4}, {14, KEY_5},
    {15, KEY_6}, {16, KEY_7}, {17, KEY_8}, {18, KEY_9}, {19, KEY_0},
    {20, KEY_MINUS}, {21, KEY_EQUAL}, {22, KEY_BACKSPACE}, {23, KEY_TAB},
    {24, KEY_Q}, {25, KEY_W}, {26, KEY_E}, {27, KEY_R}, {28, KEY_T},
    {29, KEY_Y}, {30, KEY_U}, {31, KEY_I}, {32, KEY_O}, {33, KEY_P},
    {34, KEY_LBRACKET}, {35, KEY_RBRACKET}, {36, KEY_RETURN}, {37, KEY_LCTRL},
    {38, KEY_A}, {39, KEY_S}, {40, KEY_D}, {41, KEY_F}, {42, KEY_G},
    {43, KEY_H}, {44, KEY_J}, {45, KEY_K}, {46, KEY_L}, {47, KEY_SEMICOLON},
    {48, KEY_APOSTROPHE}, {49, KEY_GRAVE}, {50, KEY_LSHIFT}, {51, KEY_BACKSLASH},
    {52, KEY_Z}, {53, KEY_X}, {54, KEY_C}, {55, KEY_V}, {56, KEY_B},
    {57, KEY_N}, {58, KEY_M}, {59, KEY_COMMA}, {60, KEY_PERIOD}, {61, KEY_SLASH},
    {62, KEY_RSHIFT}, {64, KEY_LALT}, {65, KEY_SPACE}, {66, KEY_CAPSLOCK},
    {67, KEY_F1}, {68, KEY_F2}, {69, KEY_F3}, {70, KEY_F4}, {71, KEY_F5},
    {72, KEY_F6}, {73, KEY_F7}, {74, KEY_F8}, {75, KEY_F9}, {76, KEY_F10},
    {95, KEY_F11}, {96, KEY_F12},
    {104, KEY_RETURN},                                     /* KP_Enter */
    {105, KEY_RCTRL}, {108, KEY_RALT},
    {110, KEY_HOME}, {111, KEY_UP}, {112, KEY_PAGEUP}, {113, KEY_LEFT},
    {114, KEY_RIGHT}, {115, KEY_END}, {116, KEY_DOWN}, {117, KEY_PAGEDOWN},
    {119, KEY_DELETE},
    {133, KEY_LSUPER}, {134, KEY_RSUPER},
};
#define NKEYMAP (sizeof KEYMAP / sizeof KEYMAP[0])

static keyid map_key(int code)
{
    for (size_t i = 0; i < NKEYMAP; i++)
        if (KEYMAP[i].code == code) return KEYMAP[i].key;
    return KEY_NONE;
}

static int code_for(keyid k)
{
    for (size_t i = 0; i < NKEYMAP; i++)
        if (KEYMAP[i].key == k) return KEYMAP[i].code;
    return 0;
}

static unsigned mods_from_state(unsigned s)
{
    unsigned m = 0;
    if (s & ShiftMask) m |= MOD_SHIFT;
    if (s & ControlMask) m |= MOD_CTRL;
    if (s & Mod1Mask) m |= MOD_ALT;
    if (s & Mod4Mask) m |= MOD_SUPER;
    return m;
}

static unsigned state_from_mods(unsigned m)
{
    unsigned s = 0;
    if (m & MOD_SHIFT) s |= ShiftMask;
    if (m & MOD_CTRL) s |= ControlMask;
    if (m & MOD_ALT) s |= Mod1Mask;
    if (m & MOD_SUPER) s |= Mod4Mask;
    return s;
}

/* ------------------------------------------------------------------ held keys */

static bool keydown[256];       /* by keycode, as our events and the last re-read say */
static bool phys[256];          /* the server's key state at the last read_keymap() */
static bool kbd_grabbed;        /* we hold an active keyboard grab */
static bool stopped;            /* kb_shutdown ran: never grab again */

static void read_keymap(void)
{
    char km[32];
    XQueryKeymap(xdpy, km);
    for (int c = 0; c < 256; c++) phys[c] = (km[c / 8] >> (c % 8)) & 1;
}

static bool phys_down(keyid k)
{
    for (size_t i = 0; i < NKEYMAP; i++)
        if (KEYMAP[i].key == k && phys[KEYMAP[i].code]) return true;
    return false;
}

/* Sided modifiers we know to be down. Reliable while the keyboard is grabbed
 * or watched, and right after a re-read. */
static unsigned held_mods(void)
{
    unsigned m = 0;
    for (size_t i = 0; i < NKEYMAP; i++)
        if (keydown[KEYMAP[i].code]) m |= key_modifier_bit(KEYMAP[i].key);
    return m;
}

/* X reports the modifiers from before the event; the engine wants them after
 * it, as macOS does: a Shift press already has Shift, its release has not. */
static unsigned event_mods(unsigned state, keyid k, bool down)
{
    unsigned m = mods_from_state(state);
    /* Right Alt is often ISO_Level3_Shift (Mod5); count it as Alt anyway */
    if (kbd_grabbed) m |= held_mods();
    if (key_is_modifier(k)) {
        unsigned bit = key_modifier_bit(k);
        m &= ~bit;
        if (down || (kbd_grabbed && (held_mods() & bit))) m |= bit;
    }
    return m;
}

void kb_resync(void)
{
    if (!xdpy || x_keys_only || app_selftest) return;   /* the selftest's keys are not real keys */
    read_keymap();
    for (int c = 8; c < 256; c++) {
        if (!phys[c]) keydown[c] = false;
        else if (key_is_modifier(map_key(c))) keydown[c] = true;
    }
    engine_sync_keys(phys_down);
}

/* ------------------------------------------------------------------ state */

static bool paused, busy;
static app_key_fn capture_fn;
static bool capture_swallow;
static bool capture_failed;     /* a swallowing capture could not grab: it waits, it never watches instead */
/* Sleep, a lock or a locker: until the wake, a capture neither grabs nor
 * watches, since raw events would carry what is typed into the lock screen. */
static bool suspended;
static double last_key_t;       /* the last key event, or when the keyboard was grabbed */
static guint idle_id;
static char front_class[128];
static Window front_win;
static bool front_excluded;

static void leave_modes(void)
{
    if (engine_mode() != MODE_DEFAULT) engine_enter_mode(MODE_DEFAULT);
}

static void set_busy(bool b)
{
    if (b == busy) return;
    busy = b;
    x_ui_event(APP_EVENT_KEYBOARD_BUSY);
}

/* ------------------------------------------------------------------ passive grabs */

typedef struct {
    int      code;
    unsigned state;
    keyid    key;
    unsigned mods;
    bool     deflt;     /* a chord of the default mode */
    bool     taken;     /* another client grabbed it first */
} keygrab;

static unsigned ignored_mask;   /* lock modifiers a passive grab must not care about */
static bool modmap_loaded;
static keygrab held[MAX_BINDS]; /* the passive grabs we asked for */
static int nheld;
static keygrab conflicts[MAX_CONFLICTS];
static int nconflicts;
static keygrab warned[MAX_CONFLICTS];
static int nwarned;

static void load_modmap(void)
{
    unsigned num = 0, level3 = 0;
    KeyCode numlock = XKeysymToKeycode(xdpy, XK_Num_Lock);
    KeyCode iso3 = XKeysymToKeycode(xdpy, XK_ISO_Level3_Shift);
    XModifierKeymap *mm = XGetModifierMapping(xdpy);
    for (int i = 0; i < 8; i++)
        for (int j = 0; j < mm->max_keypermod; j++) {
            KeyCode kc = mm->modifiermap[i * mm->max_keypermod + j];
            if (!kc) continue;
            if (kc == numlock) num = 1u << i;
            if (kc == iso3) level3 = 1u << i;
        }
    XFreeModifiermap(mm);
    unsigned ours = ShiftMask | ControlMask | Mod1Mask | Mod4Mask;
    ignored_mask = LockMask | (num & ~ours) | (level3 & ~ours);
    modmap_loaded = true;
}

/* Every grab goes on the window with the input focus, and follows it. When one
 * starts on any other window, the root included, X tells the focused window
 * that it lost the focus (FocusOut, NotifyGrab), and GTK takes that at its
 * word: Firefox closed its popups at the first Super+M (Mozilla bug 1683145).
 * A grab on the focused window itself sends XInput 2 clients, such as GTK 3
 * and 4, nothing, and the others a FocusOut with a FocusIn right behind it. */
static Window focus_win;        /* the root while no window has the focus */
/* The focus may have moved, or X ended our keyboard grab along with its
 * window (closed, or on a workspace no longer shown): look again. */
static bool focus_stale = true;

/* A chord with every combination of the lock modifiers, so Caps Lock or Num
 * Lock being on does not hide it. Returns the first X error, or 0. */
static int grab_chord(Window w, const keygrab *g, bool on)
{
    x_trap_begin();
    for (unsigned sub = ignored_mask;; sub = (sub - 1) & ignored_mask) {
        if (on) XGrabKey(xdpy, g->code, g->state | sub, w, False, GrabModeAsync, GrabModeAsync);
        else XUngrabKey(xdpy, g->code, g->state | sub, w);
        if (!sub) break;
    }
    return x_trap_end();
}

/* The root is asked first, because X looks for grabs there first: a chord that
 * another program holds on it (an i3 bindsym) would never get to ours. The
 * chord stays there when the focused window can't take it: that window is
 * closing, or its app grabs the same chord. */
static void take_chord(keygrab *g)
{
    g->taken = grab_chord(xroot, g, true) == BadAccess;
    if (!g->taken && focus_win != xroot && !grab_chord(focus_win, g, true)) grab_chord(xroot, g, false);
}

static void drop_chord(const keygrab *g)
{
    grab_chord(xroot, g, false);
    if (focus_win != xroot) grab_chord(focus_win, g, false);
}

static void drop_chords(void)
{
    x_trap_begin();
    XUngrabKey(xdpy, AnyKey, AnyModifier, xroot);
    if (focus_win != xroot) XUngrabKey(xdpy, AnyKey, AnyModifier, focus_win);
    x_trap_end();
    nheld = 0;
}

static void watch_focus(Window w, bool on)
{
    if (w == xroot) return;     /* always watched (x11.c) */
    x_trap_begin();
    XSelectInput(xdpy, w, on ? FocusChangeMask : NoEventMask);
    x_trap_end();
}

/* Finds the window with the focus. Its FocusOut says when to look again, so
 * after asking for that event it looks once more: the focus may have moved on
 * before. The chords are dropped from the old window; sync_passive takes them
 * on the new one. */
static void follow_focus(void)
{
    for (int tries = 0; tries < 5; tries++) {
        Window w;
        int revert;
        XGetInputFocus(xdpy, &w, &revert);
        if (w == None || w == PointerRoot) w = xroot;
        if (w == focus_win) {
            focus_stale = false;
            return;
        }
        drop_chords();
        watch_focus(focus_win, false);
        watch_focus(w, true);
        focus_win = w;
    }
}

static int find_grab(const keygrab *list, int n, const keygrab *g)
{
    for (int i = 0; i < n; i++)
        if (list[i].code == g->code && list[i].state == g->state) return i;
    return -1;
}

static void chord_text(const keygrab *g, char *out, size_t len) { describe_config_chord(g->key, g->mods, out, len); }

static void warn_taken(const keygrab *g)
{
    if (find_grab(warned, nwarned, g) >= 0) return;
    if (nwarned < MAX_CONFLICTS) warned[nwarned++] = *g;
    char chord[64];
    chord_text(g, chord, sizeof chord);
    plat_log("i3-mouse: %s is grabbed by another program, probably an i3 bindsym; "
             "it only works while a mode holds the keyboard\n", chord);
}

/* The default mode's chords, plus the current mode's chords with a passthrough
 * modifier: those arrive while the keyboard is let go for that modifier. None
 * while paused, capturing keys, or while an excluded app has the keys. */
static int wanted_grabs(keygrab *want)
{
    const config *c = engine_config();
    int mode = engine_mode(), n = 0;
    if (paused || capture_fn || (front_excluded && mode == MODE_DEFAULT)) return 0;
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        bool deflt = b->mode == MODE_DEFAULT;
        bool mode_chord = mode != MODE_DEFAULT && b->mode == mode && (b->mods & c->passthrough);
        if (!deflt && !mode_chord) continue;
        keygrab g = {code_for(b->key), state_from_mods(b->mods), b->key, b->mods, deflt, false};
        if (!g.code) continue;
        int j = find_grab(want, n, &g);
        if (j >= 0) want[j].deflt |= deflt;
        else want[n++] = g;
    }
    return n;
}

static bool is_default_chord(const keygrab *g)
{
    const config *c = engine_config();
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        if (b->mode == MODE_DEFAULT && code_for(b->key) == g->code && state_from_mods(b->mods) == g->state)
            return true;
    }
    return false;
}

/* Conflicts are learnt only while we grab the default chords; while we don't
 * (paused, an excluded app) the last answer stands, for chords still bound. */
static void update_conflicts(void)
{
    keygrab now[MAX_CONFLICTS];
    int n = 0;
    for (int i = 0; i < nconflicts; i++)
        if (is_default_chord(&conflicts[i]) && find_grab(held, nheld, &conflicts[i]) < 0) now[n++] = conflicts[i];
    for (int i = 0; i < nheld; i++) {
        if (!held[i].taken) continue;
        warn_taken(&held[i]);
        if (held[i].deflt && n < MAX_CONFLICTS) now[n++] = held[i];
    }
    bool same = n == nconflicts;
    for (int i = 0; same && i < n; i++) same = find_grab(conflicts, nconflicts, &now[i]) >= 0;
    if (same) return;
    memcpy(conflicts, now, (size_t)n * sizeof *now);
    nconflicts = n;
    x_ui_event(APP_EVENT_CONFLICTS);
}

/* The chords we hold, on the marker window, for i3-mouse --doctor in another process. */
static void publish_held(void)
{
    Window w = x_ident();
    if (!w) return;
    char text[4096] = "";
    size_t len = 0;
    for (int i = 0; i < nheld; i++) {
        if (held[i].taken) continue;
        char chord[64];
        chord_text(&held[i], chord, sizeof chord);
        int k = snprintf(text + len, sizeof text - len, "%s\n", chord);
        if (k < 0 || (size_t)k >= sizeof text - len) break;
        len += (size_t)k;
    }
    XChangeProperty(xdpy, w, x_atom(X_HELD_PROPERTY), x_atom("UTF8_STRING"), 8, PropModeReplace,
                    (const unsigned char *)text, (int)len);
}

/* Changes only what differs, so a mode change does not drop and retake
 * the default chords. */
static void sync_passive(void)
{
    keygrab want[MAX_BINDS];
    int n = wanted_grabs(want);
    bool changed = false;
    for (int i = 0; i < nheld;) {
        int j = find_grab(want, n, &held[i]);
        if (j >= 0) {
            held[i++].deflt = want[j].deflt;
            continue;
        }
        drop_chord(&held[i]);
        held[i] = held[--nheld];
        changed = true;
    }
    for (int i = 0; i < n; i++) {
        if (find_grab(held, nheld, &want[i]) >= 0) continue;
        take_chord(&want[i]);
        held[nheld++] = want[i];
        changed = true;
    }
    if (changed) {
        update_conflicts();
        publish_held();
    }
}

void kb_regrab(void)
{
    if (!xdpy || x_keys_only) return;
    drop_chords();
    kb_sync();
}

int kb_probe_chord(keyid key, unsigned mods)
{
    keygrab g = {code_for(key), state_from_mods(mods), key, mods, false, false};
    if (!g.code) return -1;
    if (!modmap_loaded) load_modmap();
    bool taken = grab_chord(xroot, &g, true) == BadAccess;
    grab_chord(xroot, &g, false);
    return taken;
}

/* ------------------------------------------------------------------ the active grab */

static int xi_opcode = -1;
static bool raw_selected;
static double grab_fail_t0;     /* first failed XGrabKeyboard, 0 if none */
static guint retry_id;

static bool is_modtap(keyid k)
{
    const config *c = engine_config();
    for (int i = 0; i < c->nmodtaps; i++)
        if (c->modtaps[i].mod == k) return true;
    return false;
}

static bool passthrough_key(keyid k)
{
    return key_is_modifier(k) && (key_modifier_bit(k) & engine_config()->passthrough) && !is_modtap(k);
}

/* A passthrough modifier (Super by default) is physically down. */
static bool passthrough_held(void)
{
    if (!engine_config()->passthrough) return false;
    read_keymap();
    for (size_t i = 0; i < NKEYMAP; i++)
        if (phys[KEYMAP[i].code] && passthrough_key(KEYMAP[i].key)) return true;
    return false;
}

/* Tells the engine a key went up that it will not hear about from X. */
static void synth_release(int code)
{
    keydown[code] = false;
    keyid k = map_key(code);
    if (k != KEY_NONE && !capture_fn && !paused) input_key(k, held_mods(), false, false, code);
}

/* A locker started on idle by something that tells nobody (xautolock,
 * xidlehook) cannot grab while we hold the keyboard, so a grab nobody types
 * into is let go after a while. Independent of the config's idle_timeout,
 * which may be 0 (never). */
static gboolean idle_check(gpointer data)
{
    (void)data;
    if (capture_fn || plat_now() - last_key_t < IDLE_RELEASE_SECONDS) return G_SOURCE_CONTINUE;
    idle_id = 0;
    plat_log("i3-mouse: no key for five minutes; leaving mode %s and letting go of the keyboard, "
             "which a screen locker may want\n", engine_mode_name());
    leave_modes();
    return G_SOURCE_REMOVE;
}

static void release_keyboard(bool passing)
{
    XUngrabKeyboard(xdpy, CurrentTime);
    kbd_grabbed = false;
    if (idle_id) g_source_remove(idle_id);
    idle_id = 0;
    /* the releases of keys still down go to other clients now: end what they were doing */
    for (int c = 8; c < 256; c++)
        if (keydown[c] && !(passing && passthrough_key(map_key(c)))) synth_release(c);
    kb_resync();
}

static gboolean retry_grab(gpointer data)
{
    (void)data;
    retry_id = 0;
    kb_sync();
    return G_SOURCE_REMOVE;
}

static void cancel_retry(void)
{
    if (retry_id) g_source_remove(retry_id);
    retry_id = 0;
    grab_fail_t0 = 0;
}

static const char *grab_error(int r)
{
    switch (r) {
    case AlreadyGrabbed: return "another program holds it";
    case GrabFrozen: return "another program froze it";
    case GrabNotViewable: return "the root window is not viewable";
    default: return "the server refused";
    }
}

/* On the focused window, or on the root when that one is just going away. Xlib
 * reports success for a request that failed, so the error decides. */
static int grab_keyboard(void)
{
    x_trap_begin();
    int r = XGrabKeyboard(xdpy, focus_win, False, GrabModeAsync, GrabModeAsync, CurrentTime);
    if (!x_trap_end() && r != GrabNotViewable) return r;
    return XGrabKeyboard(xdpy, xroot, False, GrabModeAsync, GrabModeAsync, CurrentTime);
}

/* Called again while we hold the keyboard, it moves the grab to the window that
 * has the focus now; X sends no events for one that is there already.
 * The key that turned the mode on may still be held under someone else's grab
 * (i3's own, for a bindsym that runs i3-mouse --mode), so failures are retried
 * for a second before giving up. */
static void take_keyboard(void)
{
    int r = grab_keyboard();
    if (r == GrabSuccess) {
        if (kbd_grabbed) return;
        kbd_grabbed = true;
        last_key_t = plat_now();
        if (!idle_id) idle_id = g_timeout_add_seconds(IDLE_CHECK_SECONDS, idle_check, NULL);
        cancel_retry();
        set_busy(false);
        kb_resync();
        return;
    }
    if (kbd_grabbed) release_keyboard(false);   /* X had ended our grab, and someone was faster */
    double now = plat_now();
    if (!grab_fail_t0) grab_fail_t0 = now;
    if (now - grab_fail_t0 < GRAB_RETRY_SECONDS) {
        if (!retry_id) retry_id = g_timeout_add(GRAB_RETRY_MS, retry_grab, NULL);
        return;
    }
    cancel_retry();
    if (capture_fn) {
        /* never watch instead: whoever holds the keyboard may be a password prompt */
        plat_log("i3-mouse: can't grab the keyboard (%s); the key capture waits\n", grab_error(r));
        capture_failed = true;
    } else {
        plat_log("i3-mouse: can't grab the keyboard (%s); leaving mode %s\n", grab_error(r), engine_mode_name());
        leave_modes();
    }
    set_busy(true);
}

/* XInput 2 raw events arrive whoever holds the keyboard, without grabbing:
 * for --keys and for watching keys without swallowing them. */
static void select_raw(bool on)
{
    if (on == raw_selected || xi_opcode < 0) return;
    unsigned char mask[XIMaskLen(XI_LASTEVENT)] = {0};
    if (on) {
        XISetMask(mask, XI_RawKeyPress);
        XISetMask(mask, XI_RawKeyRelease);
        read_keymap();
        memcpy(keydown, phys, sizeof keydown);   /* so modifiers already down count */
    }
    XIEventMask em = {XIAllMasterDevices, (int)sizeof mask, mask};
    XISelectEvents(xdpy, xroot, &em, 1);
    raw_selected = on;
}

/* Mode on: the whole keyboard, except while a passthrough modifier is held.
 * Mode off: passive grabs only. Capturing with swallow: the whole keyboard. */
static void sync_once(void)
{
    if (x_keys_only) {
        select_raw(true);
        return;
    }
    bool stale = focus_stale;
    if (stale) follow_focus();
    bool mode_on = engine_mode() != MODE_DEFAULT && !paused && !capture_fn;
    bool capturing = capture_fn && !suspended;
    bool swallowing = capturing && capture_swallow && !capture_failed;
    bool passing = mode_on && passthrough_held();
    bool want = swallowing || (mode_on && !passing);
    if (want && (!kbd_grabbed || stale)) take_keyboard();
    else if (!want && kbd_grabbed) release_keyboard(passing);
    if (!want) cancel_retry();
    select_raw(capturing && !capture_swallow);
    sync_passive();
}

/* Re-entrant: releasing keys talks to the engine, whose mode changes come
 * back here; such a nested call runs once more after the current one. */
void kb_sync(void)
{
    static bool running, again;
    if (!xdpy || stopped) return;
    if (running) {
        again = true;
        return;
    }
    running = true;
    do {
        again = false;
        sync_once();
    } while (again);
    running = false;
    XFlush(xdpy);
}

void kb_shutdown(void)
{
    if (!xdpy) return;
    cancel_retry();
    capture_fn = NULL;
    if (kbd_grabbed) XUngrabKeyboard(xdpy, CurrentTime);
    kbd_grabbed = false;
    if (idle_id) g_source_remove(idle_id);
    idle_id = 0;
    if (!x_keys_only) {
        drop_chords();
        watch_focus(focus_win, false);
    }
    select_raw(false);
    stopped = true;
}

/* ------------------------------------------------------------------ sleep and lock */

static guint wake_id;

void kb_suspend(const char *why, bool quiet)
{
    if (!xdpy || x_keys_only || stopped) return;
    if (!quiet || engine_mode() != MODE_DEFAULT || kbd_grabbed)
        plat_log("i3-mouse: %s; leaving modes and letting go of the keyboard\n", why);
    leave_modes();
    suspended = true;
    kb_sync();
}

static gboolean wake_later(gpointer data)
{
    (void)data;
    wake_id = 0;
    kb_resync();
    kb_sync();
    return G_SOURCE_REMOVE;
}

/* Keys may have gone up while the screen was locked or the machine slept, and
 * a VT switch can leave the server's grabs in doubt: read and grab again now,
 * and once more when everything has settled. */
void kb_wake(void)
{
    if (!xdpy || x_keys_only || stopped) return;
    suspended = false;          /* a capture swallows (or watches) again */
    capture_failed = false;
    kb_resync();
    kb_regrab();
    if (wake_id) g_source_remove(wake_id);
    wake_id = g_timeout_add_seconds(3, wake_later, NULL);
}

/* ------------------------------------------------------------------ events */

static void on_key(const XKeyEvent *e)
{
    int code = (int)e->keycode & 0xff;
    keyid k = map_key(code);
    bool down = e->type == KeyPress;
    /* X never repeats modifiers; a re-read may have marked one down before
     * its press got here */
    bool repeat = down && keydown[code] && !key_is_modifier(k);
    keydown[code] = down;
    last_key_t = plat_now();
    unsigned mods = event_mods(e->state, k, down);
    if (capture_fn) {
        if (!repeat && !suspended) capture_fn(k, mods, down, code);
        return;
    }
    if (paused || (front_excluded && engine_mode() == MODE_DEFAULT)) return;
    /* The return value cannot be honoured: a grabbed key has already been
     * taken from the apps. Passthrough works by not grabbing (sync_once). */
    input_key(k, mods, down, repeat, code);
    kb_sync();
}

static void on_raw(XGenericEventCookie *ck)
{
    if (!XGetEventData(xdpy, ck)) return;
    if (ck->evtype == XI_RawKeyPress || ck->evtype == XI_RawKeyRelease) {
        const XIRawEvent *re = ck->data;
        int code = re->detail & 0xff;
        bool down = ck->evtype == XI_RawKeyPress;
        keyid k = map_key(code);
        bool repeat = down && keydown[code] && !key_is_modifier(k);
        keydown[code] = down;
        if (x_keys_only) input_key(k, held_mods(), down, repeat, code);
        else if (capture_fn && !capture_swallow && !suspended && !repeat) capture_fn(k, held_mods(), down, code);
    }
    XFreeEventData(xdpy, ck);
}

bool kb_event(XEvent *e)
{
    switch (e->type) {
    case KeyPress:
    case KeyRelease:
        if (!x_keys_only) on_key(&e->xkey);
        return true;
    case FocusIn:
    case FocusOut:
        /* A grab that starts or ends, ours or i3's, moves no focus. But one that
         * ends while we hold the keyboard may be ours. */
        if (e->xfocus.mode == NotifyGrab || (e->xfocus.mode == NotifyUngrab && !kbd_grabbed)) return true;
        focus_stale = true;
        kb_sync();
        return true;
    case MappingNotify:
        XRefreshKeyboardMapping(&e->xmapping);
        if (e->xmapping.request != MappingPointer) {
            load_modmap();
            kb_regrab();
        }
        return true;
    case GenericEvent:
        if (e->xcookie.extension != xi_opcode) return false;
        on_raw(&e->xcookie);
        return true;
    case PropertyNotify:
        if (e->xproperty.window != xroot || e->xproperty.atom != x_atom("_NET_ACTIVE_WINDOW")) return false;
        kb_front_refresh();
        return true;
    }
    return false;
}

bool kb_init(void)
{
    focus_win = xroot;
    load_modmap();
    if (!x_keys_only) {
        Bool supported = False;
        XkbSetDetectableAutoRepeat(xdpy, True, &supported);
        if (!supported) plat_log("i3-mouse: no detectable autorepeat; held keys may stutter\n");
    }
    int ev, err, major = 2, minor = 2;
    if (!XQueryExtension(xdpy, "XInputExtension", &xi_opcode, &ev, &err) ||
        XIQueryVersion(xdpy, &major, &minor) != Success || major < 2 || (major == 2 && minor < 2)) {
        xi_opcode = -1;
        return false;
    }
    return true;
}

/* ------------------------------------------------------------------ apps */

static bool is_excluded(const char *cls, const char *inst)
{
    const config *c = engine_config();
    for (int i = 0; i < c->nexclude_apps; i++)
        if ((cls[0] && !strcasecmp(c->exclude_apps[i], cls)) || (inst[0] && !strcasecmp(c->exclude_apps[i], inst)))
            return true;
    return false;
}

void kb_front_refresh(void)
{
    if (!xdpy || x_keys_only || stopped) return;
    unsigned long n = 0;
    unsigned long *v = x_longs(xroot, x_atom("_NET_ACTIVE_WINDOW"), XA_WINDOW, &n);
    Window w = v && n ? (Window)v[0] : None;
    if (v) XFree(v);
    char cls[128] = "", inst[128] = "";
    if (w) x_wm_class(w, cls, sizeof cls, inst, sizeof inst);
    bool ex = is_excluded(cls, inst);
    bool moved = w != front_win, changed = ex != front_excluded || strcmp(cls, front_class);
    bool gained = ex && (moved || !front_excluded);
    snprintf(front_class, sizeof front_class, "%s", cls);
    front_win = w;
    front_excluded = ex;
    if (gained) leave_modes();          /* the excluded app gets every key, from now on */
    if (moved) kb_resync();             /* keys let go of in another window */
    kb_sync();
    if (changed) x_ui_event(APP_EVENT_FRONT_APP);
}

const char *app_front_app(void) { return front_class; }
bool app_front_excluded(void) { return front_excluded; }

static void add_app(Window w, char (*out)[128], int max, int *n)
{
    char cls[128], inst[128];
    if (*n >= max || !x_wm_class(w, cls, sizeof cls, inst, sizeof inst) || !cls[0]) return;
    if (!strcasecmp(cls, "i3-mouse") || !strcasecmp(cls, APP_ID)) return;
    for (int i = 0; i < *n; i++)
        if (!strcmp(out[i], cls)) return;
    snprintf(out[(*n)++], 128, "%s", cls);
}

int app_open_apps(char (*out)[128], int max)
{
    if (!xdpy || x_keys_only) return 0;
    int n = 0;
    unsigned long count = 0;
    unsigned long *list = x_longs(xroot, x_atom("_NET_CLIENT_LIST"), XA_WINDOW, &count);
    if (list) {
        for (unsigned long i = 0; i < count; i++) add_app((Window)list[i], out, max, &n);
        XFree(list);
        return n;
    }
    /* no EWMH window manager: top-level windows, and the clients inside frames */
    Window r, parent, *kids = NULL;
    unsigned nkids = 0;
    if (!XQueryTree(xdpy, xroot, &r, &parent, &kids, &nkids)) return 0;
    for (unsigned i = 0; i < nkids; i++) {
        add_app(kids[i], out, max, &n);
        Window *inner = NULL;
        unsigned ninner = 0;
        x_trap_begin();
        bool ok = XQueryTree(xdpy, kids[i], &r, &parent, &inner, &ninner);
        x_trap_end();
        for (unsigned j = 0; ok && j < ninner; j++) add_app(inner[j], out, max, &n);
        if (inner) XFree(inner);
    }
    if (kids) XFree(kids);
    return n;
}

/* ------------------------------------------------------------------ app.h */

bool app_keyboard_busy(void) { return busy; }
bool app_paused(void) { return paused; }

void app_set_paused(bool p)
{
    if (p == paused || !xdpy || x_keys_only || stopped) return;
    paused = p;
    if (p) leave_modes();
    else kb_resync();
    kb_sync();
    plat_log(p ? "i3-mouse: paused\n" : "i3-mouse: resumed\n");
    x_ui_event(APP_EVENT_PAUSED);
}

void app_enter_mode(const char *name)
{
    if (!xdpy || x_keys_only || stopped) return;
    if (capture_fn) {               /* its keys would all go to the capture */
        plat_log("i3-mouse: not entering mode %s while keys are being captured\n", name);
        return;
    }
    int m = config_mode_index(engine_config(), name);
    if (paused) app_set_paused(false);
    engine_enter_mode(m < 0 ? MODE_DEFAULT : m);
}

/* Starting a capture takes a click in i3-mouse's own window, which a locked
 * screen does not allow, so it also ends a suspension whose wake never came
 * (logind sends Lock, but Unlock only for loginctl unlock-session). */
void app_capture_keys(app_key_fn fn, bool swallow)
{
    if (!xdpy || x_keys_only || stopped) return;
    if (fn) {
        leave_modes();
        suspended = false;
    }
    bool stopping = capture_fn && !fn;
    capture_fn = fn;
    capture_swallow = swallow;
    capture_failed = false;
    kb_sync();
    if (stopping) kb_resync();
}

int app_conflicts(char (*out)[64], int max)
{
    for (int i = 0; i < nconflicts && i < max; i++) chord_text(&conflicts[i], out[i], 64);
    return nconflicts;
}

bool app_chord_free(keyid key, unsigned mods)
{
    if (!xdpy || x_keys_only) return true;
    keygrab g = {code_for(key), state_from_mods(mods), key, mods, false, false};
    int i = find_grab(held, nheld, &g);
    if (i >= 0 && !held[i].taken) return true;   /* ours */
    return kb_probe_chord(key, mods) != 1;
}
