/* The keyboard on Windows: a low-level hook (WH_KEYBOARD_LL) that sees every
 * key first and may keep it from the apps.
 *
 * What the apps saw is never remembered here but asked of Windows: a key the
 * hook swallowed leaves GetAsyncKeyState up, so a key-up is let through exactly
 * when the system thinks the key is down. A key-down that slipped past us
 * (Windows skips a hook that answers late) can't leave a key stuck that way.
 *
 * Modifiers reach the apps, with two exceptions while a mode is on: the ones
 * that stand in for a letter (modtap) and the ones that only mean faster or
 * slower. An app that saw them would open its menu bar (a lone Alt), switch the
 * keyboard layout (Alt+Shift) or scroll sideways (Shift with the wheel). When a
 * key or a click then goes to an app after all, the modifiers go first.
 *
 * Don't register for raw keyboard input anywhere in this program: Windows then
 * stops calling the hook (tested on 11, build 26300; see research-notes.md). */
#include "win.h"

#include <stdio.h>
#include <string.h>

#include "../config.h"

/* Scan codes only the hook shows: made up by Windows, not by the keyboard. */
#define FAKE_LCTRL  0x21d       /* goes with the right Alt on layouts with AltGr */
#define FAKE_LSHIFT 0x22a       /* Shift let go for a moment around numpad keys */
#define FAKE_RSHIFT 0x236
#define EXTENDED    0x100

#define VK_MASK_KEY 0xe8        /* assigned to nothing: ends a lone press of Win or Alt */

static const keyid KEYMAP[0x200] = {
    [0x01] = KEY_ESCAPE, [0x02] = KEY_1, [0x03] = KEY_2, [0x04] = KEY_3, [0x05] = KEY_4, [0x06] = KEY_5,
    [0x07] = KEY_6, [0x08] = KEY_7, [0x09] = KEY_8, [0x0a] = KEY_9, [0x0b] = KEY_0, [0x0c] = KEY_MINUS,
    [0x0d] = KEY_EQUAL, [0x0e] = KEY_BACKSPACE, [0x0f] = KEY_TAB, [0x10] = KEY_Q, [0x11] = KEY_W, [0x12] = KEY_E,
    [0x13] = KEY_R, [0x14] = KEY_T, [0x15] = KEY_Y, [0x16] = KEY_U, [0x17] = KEY_I, [0x18] = KEY_O, [0x19] = KEY_P,
    [0x1a] = KEY_LBRACKET, [0x1b] = KEY_RBRACKET, [0x1c] = KEY_RETURN, [0x1d] = KEY_LCTRL, [0x1e] = KEY_A,
    [0x1f] = KEY_S, [0x20] = KEY_D, [0x21] = KEY_F, [0x22] = KEY_G, [0x23] = KEY_H, [0x24] = KEY_J, [0x25] = KEY_K,
    [0x26] = KEY_L, [0x27] = KEY_SEMICOLON, [0x28] = KEY_APOSTROPHE, [0x29] = KEY_GRAVE, [0x2a] = KEY_LSHIFT,
    [0x2b] = KEY_BACKSLASH, [0x2c] = KEY_Z, [0x2d] = KEY_X, [0x2e] = KEY_C, [0x2f] = KEY_V, [0x30] = KEY_B,
    [0x31] = KEY_N, [0x32] = KEY_M, [0x33] = KEY_COMMA, [0x34] = KEY_PERIOD, [0x35] = KEY_SLASH,
    [0x36] = KEY_RSHIFT, [0x38] = KEY_LALT, [0x39] = KEY_SPACE, [0x3a] = KEY_CAPSLOCK, [0x3b] = KEY_F1,
    [0x3c] = KEY_F2, [0x3d] = KEY_F3, [0x3e] = KEY_F4, [0x3f] = KEY_F5, [0x40] = KEY_F6, [0x41] = KEY_F7,
    [0x42] = KEY_F8, [0x43] = KEY_F9, [0x44] = KEY_F10, [0x57] = KEY_F11, [0x58] = KEY_F12,
    [0x11c] = KEY_RETURN, [0x11d] = KEY_RCTRL, [0x136] = KEY_RSHIFT, [0x138] = KEY_RALT, [0x147] = KEY_HOME,
    [0x148] = KEY_UP, [0x149] = KEY_PAGEUP, [0x14b] = KEY_LEFT, [0x14d] = KEY_RIGHT, [0x14f] = KEY_END,
    [0x150] = KEY_DOWN, [0x151] = KEY_PAGEDOWN, [0x153] = KEY_DELETE, [0x15b] = KEY_LSUPER, [0x15c] = KEY_RSUPER,
};

/* The modifiers as Windows names them, for asking about them and sending them. */
static const struct { WORD vk, scan; DWORD flags; } MODIFIER[] = {
    [KEY_LSHIFT - KEY_LSHIFT] = {VK_LSHIFT, 0x2a, 0},
    [KEY_RSHIFT - KEY_LSHIFT] = {VK_RSHIFT, 0x36, KEYEVENTF_EXTENDEDKEY},
    [KEY_LCTRL - KEY_LSHIFT] = {VK_LCONTROL, 0x1d, 0},
    [KEY_RCTRL - KEY_LSHIFT] = {VK_RCONTROL, 0x1d, KEYEVENTF_EXTENDEDKEY},
    [KEY_LALT - KEY_LSHIFT] = {VK_LMENU, 0x38, 0},
    [KEY_RALT - KEY_LSHIFT] = {VK_RMENU, 0x38, KEYEVENTF_EXTENDEDKEY},
    [KEY_LSUPER - KEY_LSHIFT] = {VK_LWIN, 0x5b, KEYEVENTF_EXTENDEDKEY},
    [KEY_RSUPER - KEY_LSHIFT] = {VK_RWIN, 0x5c, KEYEVENTF_EXTENDEDKEY},
};
#define VK_OF(mod) (MODIFIER[(mod) - KEY_LSHIFT].vk)

static HHOOK hook;
static bool down[KEY_COUNT];        /* held on the keyboard, whether or not the apps saw it */
static bool mask_due[KEY_COUNT];    /* Win or Alt: a key was swallowed while it was held */
static bool paused, excluded, capturing, capture_swallow;
static char front[128];             /* the program in front */
static char blocked[128];           /* the same, when it runs as administrator and we don't */

/* ------------------------------------------------------------------ helpers */

static bool apps_see(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

static unsigned held_mods(void)
{
    unsigned m = 0;
    for (int k = KEY_LSHIFT; k <= KEY_RSUPER; k++)
        if (down[k]) m |= key_modifier_bit((keyid)k);
    return m;
}

static bool is_modtap(keyid mod)
{
    const config *c = engine_config();
    for (int i = 0; i < c->nmodtaps; i++)
        if (c->modtaps[i].mod == mod) return true;
    return false;
}

/* Keep this modifier from the apps? Not when it joins a chord they get, such as
 * Win+Shift+S. */
static bool hidden_in_mode(keyid mod)
{
    if (engine_mode() == MODE_DEFAULT) return false;
    const config *c = engine_config();
    unsigned bit = key_modifier_bit(mod);
    if (held_mods() & ~bit & c->passthrough) return false;
    return is_modtap(mod) || (bit & (c->fast_modifier | c->slow_modifier) & ~c->passthrough);
}

static INPUT modifier_input(keyid mod, bool press)
{
    INPUT in = {.type = INPUT_KEYBOARD};
    in.ki.wVk = VK_OF(mod);
    in.ki.wScan = MODIFIER[mod - KEY_LSHIFT].scan;
    in.ki.dwFlags = MODIFIER[mod - KEY_LSHIFT].flags | (press ? 0 : KEYEVENTF_KEYUP);
    in.ki.dwExtraInfo = WIN_SIGNATURE;
    return in;
}

int kb_modifiers_for(unsigned mods, bool press, INPUT *out)
{
    static const keyid SIDES[][2] = {
        {KEY_LSHIFT, KEY_RSHIFT}, {KEY_LCTRL, KEY_RCTRL}, {KEY_LALT, KEY_RALT}, {KEY_LSUPER, KEY_RSUPER}};
    int n = 0;
    for (int i = 0; i < 4; i++) {
        if (!(mods & key_modifier_bit(SIDES[i][0]))) continue;
        if (apps_see(VK_OF(SIDES[i][0])) || apps_see(VK_OF(SIDES[i][1]))) continue;
        out[n++] = modifier_input(SIDES[i][0], press);
    }
    return n;
}

/* ------------------------------------------------------------------ the hook */

/* The scan code with EXTENDED, as the keyboard sends it. A program that sends
 * keys may leave it out; the layout then says which key types that. */
static int scan_code(const KBDLLHOOKSTRUCT *k)
{
    int scan = (int)k->scanCode;
    if (scan > 0xff) return scan;                       /* the made-up ones */
    if (scan) return scan | (k->flags & LLKHF_EXTENDED ? EXTENDED : 0);
    UINT s = MapVirtualKeyW(k->vkCode, MAPVK_VK_TO_VSC_EX);
    return (int)(s & 0xff) | ((s & 0xff00) == 0xe000 ? EXTENDED : 0);
}

/* Windows opens Start when Win goes up with nothing pressed since it went down,
 * and an app its menu bar for Alt. A key we swallowed doesn't count, so another
 * one goes in between, while the modifier is still down for everyone. */
static void send_mask(void)
{
    INPUT in[2] = {{.type = INPUT_KEYBOARD}, {.type = INPUT_KEYBOARD}};
    in[0].ki.wVk = in[1].ki.wVk = VK_MASK_KEY;
    in[0].ki.dwExtraInfo = in[1].ki.dwExtraInfo = WIN_SIGNATURE;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(2, in, sizeof in[0]);
}

static bool swallowed(void)
{
    for (int k = KEY_LALT; k <= KEY_RSUPER; k++)
        if (down[k] && apps_see(VK_OF(k))) mask_due[k] = true;
    return true;
}

/* A key-down the apps get. Modifiers they were not shown but that are still
 * held go first; the key itself then follows them, in place of this one. */
static bool passed(const KBDLLHOOKSTRUCT *k)
{
    INPUT in[KEY_RSUPER - KEY_LSHIFT + 2];
    int n = 0;
    bool mode = engine_mode() != MODE_DEFAULT;
    for (int m = KEY_LSHIFT; m <= KEY_RSUPER; m++)
        if (down[m] && !apps_see(VK_OF(m)) && !(mode && is_modtap((keyid)m))) in[n++] = modifier_input((keyid)m, true);
    if (!n) return false;
    INPUT key = {.type = INPUT_KEYBOARD};
    key.ki.wVk = (WORD)k->vkCode;
    key.ki.wScan = (WORD)(k->scanCode & 0xff);
    key.ki.dwFlags = k->flags & LLKHF_EXTENDED ? KEYEVENTF_EXTENDEDKEY : 0;
    key.ki.dwExtraInfo = WIN_SIGNATURE;
    in[n++] = key;
    SendInput((UINT)n, in, sizeof in[0]);
    return true;
}

static bool on_modifier(const KBDLLHOOKSTRUCT *k, keyid key, bool press, int scan)
{
    bool repeat = press && down[key];
    down[key] = press;
    if (capturing) {
        if (!repeat) win_post_key(key, held_mods(), press, scan);
        if (press && capture_swallow) return true;
    } else {
        bool hide = press && !repeat && hidden_in_mode(key);
        if (!paused && !repeat) input_key(key, held_mods(), press, false, scan);
        if (hide) return true;
        if (repeat) return !apps_see((int)k->vkCode);
    }
    if (press) return false;
    bool due = mask_due[key];
    mask_due[key] = false;
    if (!apps_see((int)k->vkCode)) return true;
    if (due) send_mask();
    return false;
}

static bool on_key(const KBDLLHOOKSTRUCT *k)
{
    if (k->dwExtraInfo == WIN_SIGNATURE) return false;
    if (k->vkCode == VK_PACKET) return false;           /* text typed by a program, not a key */
    bool press = !(k->flags & LLKHF_UP);
    int scan = scan_code(k);
    if (scan == FAKE_LSHIFT || scan == FAKE_RSHIFT) return false;
    if (scan == FAKE_LCTRL) {                           /* goes the way of the right Alt behind it */
        if (press) return capturing ? capture_swallow : hidden_in_mode(KEY_RALT);
        return !apps_see(VK_LCONTROL);
    }
    keyid key = (unsigned)scan < sizeof KEYMAP / sizeof KEYMAP[0] ? KEYMAP[scan] : KEY_NONE;
    if (key_is_modifier(key)) return on_modifier(k, key, press, scan);

    bool repeat = press && key != KEY_NONE && down[key];
    down[key] = press && key != KEY_NONE;
    if (capturing) {
        if (!repeat) win_post_key(key, held_mods(), press, scan);
        if (press && capture_swallow) return swallowed();
        if (!press && capture_swallow) return !apps_see((int)k->vkCode);
        return false;
    }
    bool ours = !paused && !(excluded && engine_mode() == MODE_DEFAULT) &&
                input_key(key, held_mods(), press, repeat, scan);
    if (win_keys_only) return false;
    if (!press) return key != KEY_NONE && !apps_see((int)k->vkCode);
    return ours ? swallowed() : passed(k);
}

static LRESULT CALLBACK hook_proc(int code, WPARAM w, LPARAM l)
{
    if (code == HC_ACTION && on_key((const KBDLLHOOKSTRUCT *)l)) return 1;
    return CallNextHookEx(NULL, code, w, l);
}

bool kb_install(void)
{
    if (!hook) hook = SetWindowsHookExW(WH_KEYBOARD_LL, hook_proc, win_instance, 0);
    if (!hook) {
        char why[200];
        plat_log("i3-mouse: no keyboard hook: %s\n", win_error(GetLastError(), why, sizeof why));
    }
    return hook != NULL;
}

void kb_uninstall(void)
{
    if (hook) UnhookWindowsHookEx(hook);
    hook = NULL;
}

/* Windows drops a hook that answered late too often and tells nobody. */
void kb_reinstall(const char *why)
{
    kb_uninstall();
    kb_install();
    plat_log("i3-mouse: keyboard hook set again (%s)\n", why);
}

bool kb_is_down(keyid key) { return key > KEY_NONE && key < KEY_COUNT && down[key]; }

void kb_forget(void)
{
    memset(down, 0, sizeof down);
    memset(mask_due, 0, sizeof mask_due);
    engine_sync_keys(kb_is_down);
}

/* ------------------------------------------------------------------ the program in front */

static DWORD integrity(HANDLE process, bool *denied)
{
    HANDLE token;
    *denied = false;
    if (!OpenProcessToken(process, TOKEN_QUERY, &token)) {
        *denied = GetLastError() == ERROR_ACCESS_DENIED;
        return 0;
    }
    union { TOKEN_MANDATORY_LABEL label; BYTE room[96]; } t;
    DWORD n, level = 0;
    if (GetTokenInformation(token, TokenIntegrityLevel, &t, sizeof t, &n))
        level = *GetSidSubAuthority(t.label.Label.Sid, (DWORD)(*GetSidSubAuthorityCount(t.label.Label.Sid) - 1));
    CloseHandle(token);
    return level;
}

/* Windows keeps the input of a program from those of a lower integrity level. */
static bool above_us(DWORD pid)
{
    static DWORD ours;
    bool denied;
    if (!ours) ours = integrity(GetCurrentProcess(), &denied);
    HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!p) return GetLastError() == ERROR_ACCESS_DENIED && ours < SECURITY_MANDATORY_HIGH_RID;
    DWORD level = integrity(p, &denied);
    CloseHandle(p);
    return level > ours || (denied && ours < SECURITY_MANDATORY_HIGH_RID);
}

static bool excluded_app(const char *exe)
{
    const config *c = engine_config();
    size_t n = strlen(exe);
    size_t stem = n > 4 && !_stricmp(exe + n - 4, ".exe") ? n - 4 : n;
    for (int i = 0; i < c->nexclude_apps && n; i++) {
        const char *want = c->exclude_apps[i];
        if (!_stricmp(want, exe) || (strlen(want) == stem && !_strnicmp(want, exe, stem))) return true;
    }
    return false;
}

/* Store apps all sit in windows of ApplicationFrameHost.exe; the app itself owns
 * a window inside. */
static BOOL CALLBACK find_inner(HWND w, LPARAM out)
{
    DWORD pid = 0, *p = (DWORD *)out;
    GetWindowThreadProcessId(w, &pid);
    if (pid == *p) return TRUE;
    *p = pid;
    return FALSE;
}

bool win_exe_of(HWND w, char *exe, int len, DWORD *process)
{
    DWORD pid = 0;
    exe[0] = 0;
    GetWindowThreadProcessId(w, &pid);
    for (int pass = 0; pass < 2 && pid; pass++) {
        HANDLE p = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!p) break;
        wchar_t path[MAX_PATH * 2];
        DWORD n = MAX_PATH * 2;
        bool ok = QueryFullProcessImageNameW(p, 0, path, &n);
        CloseHandle(p);
        if (!ok) break;
        wchar_t *base = wcsrchr(path, L'\\');
        win_utf8(base ? base + 1 : path, exe, len);
        if (pass || _stricmp(exe, "ApplicationFrameHost.exe")) break;
        DWORD inner = pid;
        EnumChildWindows(w, find_inner, (LPARAM)&inner);
        if (inner == pid) break;
        pid = inner;
    }
    if (process) *process = pid;
    return exe[0] != 0;
}

static void update_excluded(void)
{
    bool ex = excluded_app(front);
    if (ex && !excluded) win_leave_modes();
    if (!ex && excluded) kb_forget();       /* the engine missed keys while the app had them */
    excluded = ex;
}

void kb_config_changed(void) { update_excluded(); }

void kb_front_changed(void)
{
    HWND w = GetForegroundWindow();
    if (!w) return;                         /* between two windows */
    char exe[sizeof front], was_blocked[sizeof blocked];
    DWORD pid = 0;
    win_exe_of(w, exe, sizeof exe, &pid);
    bool above = pid && pid != GetCurrentProcessId() && above_us(pid);
    if (pid == GetCurrentProcessId()) exe[0] = 0;
    snprintf(was_blocked, sizeof was_blocked, "%s", blocked);
    snprintf(blocked, sizeof blocked, "%s", !above ? "" : exe[0] ? exe : "A program");
    bool moved = strcmp(exe, front) != 0;
    snprintf(front, sizeof front, "%s", exe);
    if (moved) {
        update_excluded();
        win_post_event(APP_EVENT_FRONT_APP);
    }
    if (strcmp(blocked, was_blocked)) {
        if (blocked[0]) {
            win_leave_modes();              /* no key will reach us to leave it otherwise */
            plat_log("i3-mouse: %s runs as administrator; keys can't reach i3-mouse there\n", blocked);
        }
        kb_forget();
        win_post_event(APP_EVENT_BLOCKED);
    }
}

const char *kb_front(void) { return front; }
const char *kb_blocked(void) { return blocked; }
bool kb_excluded(void) { return excluded; }
bool kb_paused(void) { return paused; }

void kb_set_paused(bool p)
{
    if (p == paused) return;
    if (p) win_leave_modes();
    paused = p;
    engine_sync_keys(kb_is_down);
    plat_log(p ? "i3-mouse: paused\n" : "i3-mouse: resumed\n");
    win_post_event(APP_EVENT_PAUSED);
}

void kb_capture(bool on, bool swallow)
{
    if (on) win_leave_modes();
    capturing = on;
    capture_swallow = on && swallow;
    if (!on) engine_sync_keys(kb_is_down);
}
