/* Windows backend: a low-level keyboard hook reads the keys (keyboard.c),
 * SendInput moves, clicks and scrolls, layered windows draw the overlay
 * (overlay.c). It leaves its modes when the PC locks or sleeps or another
 * desktop (a UAC prompt) takes the keyboard, and offers the UI the services
 * listed in app.h.
 *
 * All of that runs on one thread with its own message loop, apart from the UI.
 * The engine works in pixels here, since every display may have its own scale;
 * plat_scale turns the config's points into them. */
#include "win.h"

#include <dwmapi.h>
#include <math.h>
#include <shellscalingapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <io.h>
#include <wtsapi32.h>

#include "../version.h"

#define TICK_MS       8             /* ~120 Hz */
#define SYNC_TICKS    12            /* held keys are compared every 12th tick */
#define BEAT_MS       1000
#define LATE_MS       400           /* a beat this late: the hook may have been late too, and dropped */
#define LOG_MAX       (1024 * 1024)
#define CLICK_POINTS  40.0          /* points of scrolling per notch of the wheel, as on Linux */
#define KEYS_GAP      0.1           /* seconds without a scroll: the keys were let go */

#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif

enum { WM_JOB = WM_APP + 1, WM_STOP };

HINSTANCE win_instance;
bool win_keys_only;
bool app_log_to_terminal;

static HWND engine_wnd, ui_wnd;
static DWORD engine_thread;
static HANDLE tick_timer;
static bool ticking, stopping;
static int status;
static char problem[256];
static char log_file[MAX_PATH * 3];

/* ------------------------------------------------------------------ text */

wchar_t *win_wide(const char *s, wchar_t *buf, int len)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, s, -1, buf, len)) buf[len - 1] = 0;   /* cut when too long */
    return buf;
}

char *win_utf8(const wchar_t *s, char *buf, int len)
{
    if (!WideCharToMultiByte(CP_UTF8, 0, s, -1, buf, len, NULL, NULL)) {
        /* cut between characters, not inside one */
        int n = len - 1;
        while (n > 0 && ((unsigned char)buf[n] & 0xc0) == 0x80) n--;
        buf[n > 0 ? n : 0] = 0;
    }
    return buf;
}

const char *win_error(DWORD code, char *buf, int len)
{
    wchar_t w[256] = L"";
    DWORD n = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, w, 256, NULL);
    while (n && (w[n - 1] <= L' ' || w[n - 1] == L'.')) w[--n] = 0;
    if (n) win_utf8(w, buf, len);
    else snprintf(buf, (size_t)len, "error %lu", code);
    return buf;
}

void plat_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
}

/* ------------------------------------------------------------------ to the UI */

void app_ui_window(void *hwnd) { ui_wnd = hwnd; }

void win_post_event(int event)
{
    if (ui_wnd) PostMessageW(ui_wnd, APP_WM_EVENT, (WPARAM)event, 0);
}

void win_post_key(keyid key, unsigned mods, bool down, int native)
{
    if (ui_wnd) PostMessageW(ui_wnd, APP_WM_KEY, (WPARAM)(native | down << 16), (LPARAM)(key | mods << 16));
}

void win_set_problem(const char *text)
{
    if (!strcmp(problem, text)) return;
    snprintf(problem, sizeof problem, "%s", text);
    win_post_event(APP_EVENT_STATUS);
}

/* ------------------------------------------------------------------ displays */

static win_monitor monitors[MAX_MONITORS];
static int nmonitors;

static BOOL CALLBACK add_monitor(HMONITOR m, HDC dc, LPRECT r, LPARAM p)
{
    (void)dc; (void)r; (void)p;
    MONITORINFOEXW mi;
    mi.cbSize = sizeof mi;
    if (nmonitors >= MAX_MONITORS || !GetMonitorInfoW(m, (MONITORINFO *)&mi)) return TRUE;
    UINT dx = 96, dy = 96;
    GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &dx, &dy);
    win_monitor *o = &monitors[nmonitors++];
    memset(o, 0, sizeof *o);
    o->r = mi.rcMonitor;
    o->work = mi.rcWork;
    o->scale = dx / 96.0;
    o->primary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;
    win_utf8(mi.szDevice, o->name, sizeof o->name);
    return TRUE;
}

/* The primary display first, as plat_screens promises. */
void win_read_monitors(void)
{
    win_monitor old[MAX_MONITORS];
    int nold = nmonitors;
    memcpy(old, monitors, sizeof old);
    nmonitors = 0;
    EnumDisplayMonitors(NULL, NULL, add_monitor, 0);
    for (int i = 1; i < nmonitors; i++)
        if (monitors[i].primary) {
            win_monitor first = monitors[i];
            monitors[i] = monitors[0];
            monitors[0] = first;
        }
    if (nold == nmonitors && !memcmp(old, monitors, sizeof *old * (size_t)nold)) return;
    if (nold) {
        plat_log("i3-mouse: %d display%s now\n", nmonitors, nmonitors == 1 ? "" : "s");
        ov_screens_changed();
        win_post_event(APP_EVENT_DISPLAYS);
    }
}

int win_monitors(win_monitor *out, int max)
{
    int n = nmonitors < max ? nmonitors : max;
    memcpy(out, monitors, sizeof *out * (size_t)n);
    return n;
}

win_monitor win_monitor_at(double x, double y)
{
    win_monitor best = {.r = {0, 0, 1920, 1080}, .work = {0, 0, 1920, 1080}, .scale = 1};
    double bestd = INFINITY;
    for (int i = 0; i < nmonitors; i++) {
        const RECT *r = &monitors[i].r;
        double dx = x < r->left ? r->left - x : x >= r->right ? x - r->right + 1 : 0;
        double dy = y < r->top ? r->top - y : y >= r->bottom ? y - r->bottom + 1 : 0;
        double d = dx * dx + dy * dy;
        if (d < bestd) {
            bestd = d;
            best = monitors[i];
        }
    }
    return best;
}

int plat_screens(prect *out, int max)
{
    int n = nmonitors < max ? nmonitors : max;
    for (int i = 0; i < n; i++) {
        const RECT *r = &monitors[i].r;
        out[i] = (prect){r->left, r->top, r->right - r->left, r->bottom - r->top};
    }
    return n;
}

double plat_scale(double x, double y) { return win_monitor_at(x, y).scale; }

/* ------------------------------------------------------------------ pointer */

#define QUEUE_MAX 96

static INPUT queue[QUEUE_MAX];
static int nqueue;
static bool move_queued;
static POINT move_to;               /* where the queued move goes */
static DWORD owed;                  /* MOUSEEVENTF_*UP that didn't get through */

void win_flush(void)
{
    if (!nqueue) return;
    int n = nqueue;
    nqueue = 0;
    move_queued = false;
    UINT sent = SendInput((UINT)n, queue, sizeof queue[0]);
    /* the lock screen or a UAC prompt has the input: a button let go meanwhile
     * would stay held when they are gone */
    for (int i = (int)sent; i < n; i++)
        if (queue[i].type == INPUT_MOUSE)
            owed |= queue[i].mi.dwFlags & (MOUSEEVENTF_LEFTUP | MOUSEEVENTF_RIGHTUP | MOUSEEVENTF_MIDDLEUP);
}

static void pay_owed(void)
{
    if (!owed) return;
    INPUT in = {.type = INPUT_MOUSE};
    in.mi.dwFlags = owed;
    in.mi.dwExtraInfo = WIN_SIGNATURE;
    if (SendInput(1, &in, sizeof in)) owed = 0;
}

void win_send(const INPUT *in, int n)
{
    if (nqueue + n > QUEUE_MAX) win_flush();
    memcpy(queue + nqueue, in, sizeof *in * (size_t)n);
    nqueue += n;
}

static POINT cursor(void)
{
    static POINT last;
    if (move_queued) return move_to;
    POINT p;
    if (GetCursorPos(&p)) last = p;     /* fails while another desktop has the screen */
    return last;
}

void plat_cursor(double *x, double *y)
{
    POINT p = cursor();
    *x = p.x;
    *y = p.y;
}

/* Windows maps 0..65535 back to a pixel by rounding down, so round up here:
 * every pixel of a 2560 x 1440 desktop then comes out exactly (tested). */
static LONG normal(int v, int size) { return (LONG)(((LONGLONG)v * 65536 + size - 1) / size); }

static INPUT move_input(POINT p)
{
    int vx = GetSystemMetrics(SM_XVIRTUALSCREEN), vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    int vw = GetSystemMetrics(SM_CXVIRTUALSCREEN), vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    INPUT in = {.type = INPUT_MOUSE};
    in.mi.dx = normal(p.x - vx, vw > 0 ? vw : 1);
    in.mi.dy = normal(p.y - vy, vh > 0 ? vh : 1);
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    in.mi.dwExtraInfo = WIN_SIGNATURE;
    return in;
}

/* A move while a button is held down is a drag; Windows sees to that itself. */
void plat_move(double x, double y, unsigned buttons, unsigned mods)
{
    (void)buttons; (void)mods;
    if (win_keys_only) return;
    POINT p = {(LONG)lround(x), (LONG)lround(y)};
    INPUT in = move_input(p);
    win_send(&in, 1);
    move_queued = true;
    move_to = p;
}

/* Windows counts double clicks itself, so clicks is not needed. */
void plat_button(int button, bool down, int clicks, double x, double y, unsigned mods)
{
    static const DWORD FLAGS[3][2] = {{MOUSEEVENTF_LEFTUP, MOUSEEVENTF_LEFTDOWN},
                                      {MOUSEEVENTF_RIGHTUP, MOUSEEVENTF_RIGHTDOWN},
                                      {MOUSEEVENTF_MIDDLEUP, MOUSEEVENTF_MIDDLEDOWN}};
    (void)clicks;
    if (win_keys_only || button < 0 || button > 2) return;
    /* SendInput presses the button's place on the mouse, which left-handed people swap */
    if (button != BTN_MIDDLE && GetSystemMetrics(SM_SWAPBUTTON)) button = button == BTN_LEFT ? BTN_RIGHT : BTN_LEFT;
    INPUT in[10];
    int n = kb_modifiers_for(mods, true, in), held = n;
    POINT at = cursor(), want = {(LONG)lround(x), (LONG)lround(y)};
    if (at.x != want.x || at.y != want.y) in[n++] = move_input(want);
    INPUT b = {.type = INPUT_MOUSE};
    b.mi.dwFlags = FLAGS[button][down];
    b.mi.dwExtraInfo = WIN_SIGNATURE;
    in[n++] = b;
    if (held) n += kb_modifiers_for(mods, false, in + n);
    win_send(in, n);
}

static int per_notch(UINT what)
{
    UINT lines = 3;
    SystemParametersInfoW(what, 0, &lines, 0);
    return lines >= 1 && lines <= 12 ? WHEEL_DELTA / (int)lines : WHEEL_DELTA;
}

static void wheel(DWORD flag, int delta)
{
    INPUT in = {.type = INPUT_MOUSE};
    in.mi.dwFlags = flag;
    in.mi.mouseData = (DWORD)delta;
    in.mi.dwExtraInfo = WIN_SIGNATURE;
    win_send(&in, 1);
}

/* One direction of the wheel. Steps are whole lines, a third of a notch with
 * the usual three lines per notch: smooth while a key is held, and every app
 * that reads the wheel can act on each step. A tap always scrolls. */
typedef struct { double left; } axis;

static void scroll(axis *a, double points, DWORD flag, UINT setting, int sign, bool fresh)
{
    int step = per_notch(setting);
    double units = points * WHEEL_DELTA / CLICK_POINTS;
    if (fresh || (units > 0) != (a->left > 0)) a->left = 0;
    if (units == 0) return;
    a->left += units;
    if (fresh && fabs(a->left) < step) a->left = a->left < 0 ? -step : step;
    int whole = (int)(a->left / step) * step;
    if (!whole) return;
    a->left -= whole;
    wheel(flag, whole * sign);
}

void plat_scroll(double dx, double dy, unsigned mods)
{
    static axis h, v;
    static double last = -1;
    (void)mods;
    if (win_keys_only) return;
    double now = plat_now();
    bool fresh = last < 0 || now - last > KEYS_GAP;
    last = now;
    /* the wheel turned towards you (negative) shows content further down */
    scroll(&v, dy, MOUSEEVENTF_WHEEL, SPI_GETWHEELSCROLLLINES, -1, fresh);
    scroll(&h, dx, MOUSEEVENTF_HWHEEL, SPI_GETWHEELSCROLLCHARS, 1, fresh);
}

double plat_now(void)
{
    static LARGE_INTEGER freq;
    LARGE_INTEGER t;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t);
    return (double)t.QuadPart / (double)freq.QuadPart;
}

double plat_double_click_interval(void) { return GetDoubleClickTime() / 1000.0; }

/* ------------------------------------------------------------------ the engine's thread */

void win_leave_modes(void)
{
    if (engine_mode() != MODE_DEFAULT) engine_enter_mode(MODE_DEFAULT);
}

void plat_ticks(bool on)
{
    if (on == ticking || !tick_timer) return;
    ticking = on;
    LARGE_INTEGER due = {.QuadPart = -10000LL * TICK_MS};
    if (on) SetWaitableTimer(tick_timer, &due, TICK_MS, NULL, NULL, FALSE);
    else CancelWaitableTimer(tick_timer);
}

static void tick(void)
{
    static unsigned n;
    if (!ticking) return;
    /* the selftest's keys are not real keys */
    if (++n % SYNC_TICKS == 0 && !app_selftest) engine_sync_keys(kb_is_down);
    engine_tick(plat_now());
}

static void on_engine_event(int event)
{
    if (event == ENGINE_EVENT_CONFIG) kb_config_changed();
    if (event != ENGINE_EVENT_HELP) ov_refresh();
    win_post_event(event);
}

/* The lock screen, a UAC prompt, Ctrl+Alt+Del: they run on a desktop of their
 * own, and no key-up there reaches us. */
static void keyboard_lost(void)
{
    win_leave_modes();
    kb_forget();
}

static void CALLBACK on_win_event(HWINEVENTHOOK h, DWORD event, HWND w, LONG obj, LONG child, DWORD thread, DWORD t)
{
    (void)h; (void)w; (void)obj; (void)child; (void)thread; (void)t;
    if (event == EVENT_SYSTEM_DESKTOPSWITCH) keyboard_lost();
    else kb_front_changed();
}

static bool desktop_is_ours(void)
{
    HDESK d = OpenInputDesktop(0, FALSE, DESKTOP_SWITCHDESKTOP);
    if (d) CloseDesktop(d);
    return d != NULL;
}

/* Once a second: what no message tells. */
static void beat(void)
{
    static ULONGLONG last;
    static bool was_ours = true;
    ULONGLONG now = GetTickCount64();
    bool late = last && now - last > BEAT_MS + LATE_MS;
    last = now;
    bool ours = desktop_is_ours();
    if (ours != was_ours) keyboard_lost();
    was_ours = ours;
    if (ours) pay_owed();
    if (late && !win_keys_only) kb_reinstall("this thread was held up");
    win_read_monitors();
    kb_front_changed();
}

static LRESULT CALLBACK engine_proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    switch (m) {
    case WM_JOB:
        ((void (*)(void *))w)((void *)l);
        return 0;
    case WM_STOP:
        stopping = true;
        return 0;
    case WM_TIMER:
        beat();
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
        win_read_monitors();
        break;
    case WM_WTSSESSION_CHANGE:
        keyboard_lost();
        if (w == WTS_SESSION_UNLOCK || w == WTS_CONSOLE_CONNECT || w == WTS_REMOTE_CONNECT) kb_reinstall("unlocked");
        return 0;
    case WM_POWERBROADCAST:
        if (w == PBT_APMSUSPEND) keyboard_lost();
        if (w == PBT_APMRESUMEAUTOMATIC) {
            keyboard_lost();
            kb_reinstall("woke up");
        }
        return TRUE;
    }
    return DefWindowProcW(h, m, w, l);
}

static double selftest_due = -1;

/* Everything that happens on this thread: ticks, messages, and the hook, which
 * Windows calls while messages are being fetched. What a key made us send or
 * draw goes out after that, so no key waits for it. */
static void run_loop(void)
{
    while (!stopping) {
        DWORD wait = INFINITE;
        if (selftest_due >= 0) {
            double left = (selftest_due - plat_now()) * 1000;
            wait = left > 0 ? (DWORD)left + 1 : 0;
        }
        DWORD n = tick_timer ? 1 : 0;
        DWORD r = MsgWaitForMultipleObjectsEx(n, &tick_timer, wait, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
        if (n && r == WAIT_OBJECT_0) tick();
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            if (m.message == WM_QUIT) stopping = true;
            DispatchMessageW(&m);
        }
        if (selftest_due >= 0 && plat_now() >= selftest_due) {
            double again = selftest_step();
            selftest_due = again < 0 ? -1 : plat_now() + again;
            if (again < 0) {
                status = selftest_failures() ? 1 : 0;
                stopping = true;
            }
        }
        win_flush();
        ov_flush();
    }
}

static void engine_setup(void)
{
    WNDCLASSW wc = {.lpfnWndProc = engine_proc, .hInstance = win_instance, .lpszClassName = L"i3-mouse engine"};
    RegisterClassW(&wc);
    /* a real window, never shown: broadcasts don't reach message-only ones */
    HWND w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"", WS_POPUP, 0, 0, 0, 0, NULL,
                             NULL, win_instance, NULL);
    tick_timer = CreateWaitableTimerExW(NULL, NULL, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!tick_timer) tick_timer = CreateWaitableTimerExW(NULL, NULL, 0, TIMER_ALL_ACCESS);   /* before 1803 */
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    win_read_monitors();
    if (!win_keys_only) {
        engine_set_listener(on_engine_event);
        if (!ov_init()) plat_log("i3-mouse: the overlay could not start; keys work without it\n");
    }
    if (!app_selftest) {
        if (!kb_install()) win_set_problem("Windows refused the keyboard hook, so i3-mouse can't hear your keys.");
        SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, NULL, on_win_event, 0, 0, WINEVENT_OUTOFCONTEXT);
        SetWinEventHook(EVENT_SYSTEM_DESKTOPSWITCH, EVENT_SYSTEM_DESKTOPSWITCH, NULL, on_win_event, 0, 0,
                        WINEVENT_OUTOFCONTEXT);
        WTSRegisterSessionNotification(w, NOTIFY_FOR_THIS_SESSION);
        kb_front_changed();
        SetTimer(w, 1, BEAT_MS, NULL);
    }
    engine_thread = GetCurrentThreadId();
    engine_wnd = w;
}

static void engine_teardown(void)
{
    engine_shutdown();                  /* lets go of held buttons */
    win_flush();
    kb_uninstall();
    ov_shutdown();
    WTSUnRegisterSessionNotification(engine_wnd);
    DestroyWindow(engine_wnd);
    engine_wnd = NULL;
}

static DWORD WINAPI engine_main(void *ready)
{
    engine_setup();
    SetEvent(ready);
    run_loop();
    engine_teardown();
    return 0;
}

/* ------------------------------------------------------------------ jobs from the UI */

/* Runs fn on the engine's thread and waits for it. That thread never waits for
 * the UI's, so the two can't lock up. */
static void on_engine(void (*fn)(void *), void *arg)
{
    if (!engine_wnd || GetCurrentThreadId() == engine_thread) fn(arg);
    else SendMessageW(engine_wnd, WM_JOB, (WPARAM)fn, (LPARAM)arg);
}

static struct {
    config cfg;
    char   mode[32], path[1024], error[256], problem[256], front[128], blocked[128];
    bool   paused, excluded, sheet;
} seen;

static void job_sync(void *arg)
{
    (void)arg;
    seen.cfg = *engine_config();
    snprintf(seen.mode, sizeof seen.mode, "%s", engine_mode_name());
    snprintf(seen.path, sizeof seen.path, "%s", engine_config_path());
    snprintf(seen.error, sizeof seen.error, "%s", engine_last_error());
    snprintf(seen.problem, sizeof seen.problem, "%s", problem);
    snprintf(seen.front, sizeof seen.front, "%s", kb_front());
    snprintf(seen.blocked, sizeof seen.blocked, "%s", kb_blocked());
    seen.paused = kb_paused();
    seen.excluded = kb_excluded();
    seen.sheet = ov_cheat_sheet_on();
}

void app_sync(void) { on_engine(job_sync, NULL); }
const config *app_config(void) { return &seen.cfg; }
const char *app_mode(void) { return seen.mode; }
const char *app_config_path(void) { return seen.path; }
const char *app_config_error(void) { return seen.error; }
const char *app_problem(void) { return seen.problem; }
const char *app_blocked_by(void) { return seen.blocked; }
const char *app_front_app(void) { return seen.front; }
bool app_front_excluded(void) { return seen.excluded; }
bool app_paused(void) { return seen.paused; }
bool app_cheat_sheet_visible(void) { return seen.sheet; }
const char *app_log_path(void) { return log_file; }
const char *app_version(void) { return I3M_VERSION; }

static void job_reload(void *ok) { *(bool *)ok = engine_reload(); }
static void job_pause(void *p) { kb_set_paused(*(bool *)p); }
static void job_sheet(void *p) { ov_cheat_sheet(*(bool *)p); }
static void job_capture(void *p) { kb_capture(((bool *)p)[0], ((bool *)p)[1]); }

static void job_mode(void *name)
{
    int m = config_mode_index(engine_config(), name);
    kb_set_paused(false);
    engine_enter_mode(m < 0 ? MODE_DEFAULT : m);
}

bool app_reload(void)
{
    bool ok = false;
    on_engine(job_reload, &ok);
    app_sync();
    return ok;
}

void app_set_paused(bool paused)
{
    on_engine(job_pause, &paused);
    app_sync();
}

void app_enter_mode(const char *name)
{
    char copy[32];
    snprintf(copy, sizeof copy, "%s", name);
    on_engine(job_mode, copy);
    app_sync();
}

void app_cheat_sheet(bool show)
{
    on_engine(job_sheet, &show);
    seen.sheet = show;
}

static app_key_fn capture_fn;

void app_capture_keys(app_key_fn fn, bool swallow)
{
    bool args[2] = {fn != NULL, swallow};
    capture_fn = fn;
    on_engine(job_capture, args);
}

void app_captured_key(uintptr_t w, intptr_t l)
{
    if (capture_fn) capture_fn((keyid)(l & 0xffff), (unsigned)(l >> 16) & 0xff, (w >> 16) & 1, (int)(w & 0xffff));
}

bool app_is_admin(void)
{
    static int is = -1;
    HANDLE t;
    if (is < 0 && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) {
        TOKEN_ELEVATION e = {0};
        DWORD n;
        GetTokenInformation(t, TokenElevation, &e, sizeof e, &n);
        CloseHandle(t);
        is = e.TokenIsElevated != 0;
    }
    return is > 0;
}

typedef struct { app_open *out; int n, max; } open_list;

static BOOL CALLBACK add_open(HWND w, LPARAM p)
{
    open_list *l = (open_list *)p;
    if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER) || l->n >= l->max) return TRUE;
    if (GetWindowLongPtrW(w, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
    int cloaked = 0;                    /* suspended Store apps and other virtual desktops */
    DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    wchar_t title[128];
    if (cloaked || !GetWindowTextW(w, title, 128)) return TRUE;
    app_open a;
    DWORD pid;
    if (!win_exe_of(w, a.exe, sizeof a.exe, &pid) || pid == GetCurrentProcessId()) return TRUE;
    for (int i = 0; i < l->n; i++)
        if (!_stricmp(l->out[i].exe, a.exe)) return TRUE;
    win_utf8(title, a.title, sizeof a.title);
    l->out[l->n++] = a;
    return TRUE;
}

int app_open_apps(app_open *out, int max)
{
    open_list l = {out, 0, max};
    EnumWindows(add_open, (LPARAM)&l);
    return l.n;
}

int app_displays(char *out, size_t len)
{
    if (!engine_wnd) win_read_monitors();
    win_monitor m[MAX_MONITORS];
    int n = win_monitors(m, MAX_MONITORS);
    size_t used = 0;
    out[0] = 0;
    for (int i = 0; i < n && used < len; i++)
        used += (size_t)snprintf(out + used, len - used, "%s%s %ldx%ld at %ld,%ld, %.0f%%%s", i ? "\n" : "", m[i].name,
                                 m[i].r.right - m[i].r.left, m[i].r.bottom - m[i].r.top, m[i].r.left, m[i].r.top,
                                 m[i].scale * 100, m[i].primary ? ", primary" : "");
    return n;
}

/* ------------------------------------------------------------------ startup */

static UINT old_codepage;

static void restore_codepage(void)
{
    fflush(stdout);
    fflush(stderr);
    SetConsoleOutputCP(old_codepage);
}

static bool to_file_or_pipe(DWORD which)
{
    HANDLE h = GetStdHandle(which);
    DWORD t = h && h != INVALID_HANDLE_VALUE ? GetFileType(h) : FILE_TYPE_UNKNOWN;
    return t == FILE_TYPE_DISK || t == FILE_TYPE_PIPE;
}

void app_console(void)
{
    win_instance = GetModuleHandleW(NULL);
    bool out = to_file_or_pipe(STD_OUTPUT_HANDLE), err = to_file_or_pipe(STD_ERROR_HANDLE);
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    if (!out) (void)!freopen("CONOUT$", "w", stdout);
    if (!err) (void)!freopen("CONOUT$", "w", stderr);
    old_codepage = GetConsoleOutputCP();
    if (old_codepage && old_codepage != CP_UTF8 && SetConsoleOutputCP(CP_UTF8)) atexit(restore_codepage);
}

/* stderr goes to %LOCALAPPDATA%\i3-mouse\i3-mouse.log, except with -v in a
 * terminal. Rotated once past 1 MB. */
static void log_to_file(void)
{
    const char *base = getenv("LOCALAPPDATA");
    if (app_log_to_terminal || !base) return;
    char dir[MAX_PATH * 2], old[sizeof log_file + 2];
    snprintf(dir, sizeof dir, "%s\\i3-mouse", base);
    wchar_t w[MAX_PATH * 2], w2[MAX_PATH * 2];
    CreateDirectoryW(win_wide(dir, w, MAX_PATH * 2), NULL);
    snprintf(log_file, sizeof log_file, "%s\\i3-mouse.log", dir);
    WIN32_FILE_ATTRIBUTE_DATA st;
    win_wide(log_file, w, MAX_PATH * 2);
    if (GetFileAttributesExW(w, GetFileExInfoStandard, &st) && st.nFileSizeLow > LOG_MAX) {
        snprintf(old, sizeof old, "%s.1", log_file);
        MoveFileExW(w, win_wide(old, w2, MAX_PATH * 2), MOVEFILE_REPLACE_EXISTING);
    }
    if (!_wfreopen(w, L"a", stderr)) {
        log_file[0] = 0;
        return;
    }
    time_t t = time(NULL);
    char when[64];
    strftime(when, sizeof when, "%Y-%m-%d %H:%M:%S", localtime(&t));
    plat_log("---- i3-mouse %s started %s\n", I3M_VERSION, when);
}

/* Ctrl+C, or the terminal closing: runs on a thread of its own, and Windows ends
 * the program when it returns, so wait until the buttons are let go. */
static HANDLE stopped;

static BOOL WINAPI on_ctrl(DWORD type)
{
    (void)type;
    if (app_selftest) status = 1;       /* stopped before it finished: not a pass */
    plat_quit();
    if (stopped) WaitForSingleObject(stopped, 3000);
    return TRUE;
}

void plat_quit(void)
{
    if (ui_wnd) PostMessageW(ui_wnd, WM_CLOSE, 0, 0);
    else if (engine_wnd) PostMessageW(engine_wnd, WM_STOP, 0, 0);
}

void app_quit(void) { ui_quit(); }

int plat_main(bool keys_only)
{
    win_keys_only = keys_only;
    stopped = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (keys_only || app_selftest) {
        SetConsoleCtrlHandler(on_ctrl, TRUE);
        if (app_selftest) selftest_due = 0;
        engine_setup();
        run_loop();
        engine_teardown();
        if (problem[0]) {
            fprintf(stderr, "i3-mouse: %s\n", problem);
            status = 1;
        }
        SetEvent(stopped);
        return status;
    }

    if (!ui_claim()) {
        fprintf(stderr, "i3-mouse is already running; showing it.\n");
        return 0;
    }
    if (app_log_to_terminal) {
        SetConsoleCtrlHandler(on_ctrl, TRUE);
    } else {
        fprintf(stderr, "i3-mouse: running. Press your activation key ($mod+m by default).\n");
        fflush(stderr);
        log_to_file();
        if (old_codepage) SetConsoleOutputCP(old_codepage);
        FreeConsole();                  /* closing the terminal must not end it */
    }
    HANDLE ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    HANDLE thread = CreateThread(NULL, 0, engine_main, ready, 0, NULL);
    if (!thread) return 1;
    WaitForSingleObject(ready, INFINITE);
    CloseHandle(ready);
    app_sync();
    ui_start();
    status = ui_run();
    ui_wnd = NULL;
    PostMessageW(engine_wnd, WM_STOP, 0, 0);
    WaitForSingleObject(thread, 3000);
    CloseHandle(thread);
    SetEvent(stopped);
    return status;
}
