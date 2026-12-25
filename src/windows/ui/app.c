/* The app around the engine on Windows: one copy at a time and the commands other
 * copies send it, which window is open, timers, and the entry points of app.h.
 * The twin of src/linux/ui/app.c; a hidden window takes the place of D-Bus. */
#include "ui.h"

#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../engine.h"
#include "../../platform.h"

#define COMMAND_SIGNATURE 0x69336D63    /* "i3mc" in WM_COPYDATA */
#define MAX_TIMERS 12

enum { UI_WM_CHANGED = WM_APP + 5 };

static HWND hidden;
static HANDLE only_copy;                /* the mutex that says a copy runs */
static view *views[UI_WINDOW_COUNT];
static bool quitting, change_posted;
static char show_on_start[32];

HWND ui_window(void) { return hidden; }
bool ui_quitting(void) { return quitting; }

/* ------------------------------------------------------------------ small helpers */

void ui_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fflush(stderr);
}

char *ui_format(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(NULL, 0, fmt, ap);
    va_end(ap);
    char *s = n < 0 ? NULL : malloc((size_t)n + 1);
    if (!s) return _strdup("");
    va_start(ap, fmt);
    vsnprintf(s, (size_t)n + 1, fmt, ap);
    va_end(ap);
    return s;
}

static struct { void (*fn)(void); } timers[MAX_TIMERS];

void ui_later(void (*fn)(void), unsigned ms)
{
    int at = -1;
    if (!hidden) return;
    for (int i = 0; i < MAX_TIMERS; i++) {
        if (timers[i].fn == fn) {
            at = i;
            break;
        }
        if (at < 0 && !timers[i].fn) at = i;
    }
    if (at < 0) return;
    timers[at].fn = fn;
    SetTimer(hidden, (UINT_PTR)at + 1, ms, NULL);
}

void ui_cancel(void (*fn)(void))
{
    for (int i = 0; i < MAX_TIMERS; i++)
        if (timers[i].fn == fn) {
            timers[i].fn = NULL;
            KillTimer(hidden, (UINT_PTR)i + 1);
        }
}

static void on_timer(UINT_PTR id)
{
    if (id < 1 || id > MAX_TIMERS) return;
    void (*fn)(void) = timers[id - 1].fn;
    timers[id - 1].fn = NULL;
    KillTimer(hidden, id);
    if (fn) fn();
}

typedef struct { wchar_t what[1100], arguments[1100]; } open_request;

/* Starting a program can take seconds, so not on the thread that draws. */
static DWORD WINAPI open_thread(void *data)
{
    open_request *r = data;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    INT_PTR ok = (INT_PTR)ShellExecuteW(NULL, NULL, r->what, r->arguments[0] ? r->arguments : NULL, NULL, SW_SHOWNORMAL);
    /* a config file has no extension, so nothing may be set to open it */
    if (ok == SE_ERR_NOASSOC || ok == SE_ERR_ASSOCINCOMPLETE) {
        wchar_t quoted[1104];
        swprintf(quoted, 1104, L"\"%ls\"", r->what);
        ok = (INT_PTR)ShellExecuteW(NULL, NULL, L"notepad.exe", quoted, NULL, SW_SHOWNORMAL);
    }
    if (ok <= 32) ui_log("i3-mouse: can't open %ls (error %d)\n", r->what, (int)ok);
    CoUninitialize();
    free(r);
    return 0;
}

void ui_open(const char *what, const char *arguments)
{
    open_request *r = calloc(1, sizeof *r);
    if (!r) return;
    view_wide(what, r->what, 1100);
    if (arguments) view_wide(arguments, r->arguments, 1100);
    HANDLE t = CreateThread(NULL, 0, open_thread, r, 0, NULL);
    if (t) CloseHandle(t);
    else free(r);
}

void ui_copy(HWND owner, const char *text)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, text, -1, NULL, 0);
    HGLOBAL m = GlobalAlloc(GMEM_MOVEABLE, (size_t)n * sizeof(wchar_t));
    if (!m || !OpenClipboard(owner)) {
        if (m) GlobalFree(m);
        return;
    }
    MultiByteToWideChar(CP_UTF8, 0, text, -1, GlobalLock(m), n);
    GlobalUnlock(m);
    EmptyClipboard();
    if (!SetClipboardData(CF_UNICODETEXT, m)) GlobalFree(m);
    CloseClipboard();
}

/* ------------------------------------------------------------------ windows */

void ui_show(ui_window_kind kind)
{
    if (quitting || kind >= UI_WINDOW_COUNT) return;
    if (!views[kind])
        views[kind] = kind == UI_WINDOW_SETTINGS ? settings_view(model_preferences()->pane)
                      : kind == UI_WINDOW_HELP   ? help_view("getting-started")
                                                 : welcome_view();
    if (views[kind]) view_show(views[kind]);
}

void ui_show_settings(settings_pane pane)
{
    ui_show(UI_WINDOW_SETTINGS);
    if (views[UI_WINDOW_SETTINGS]) settings_select(views[UI_WINDOW_SETTINGS], pane);
}

void ui_show_help(const char *topic)
{
    ui_show(UI_WINDOW_HELP);
    if (views[UI_WINDOW_HELP]) help_select(views[UI_WINDOW_HELP], topic);
}

void ui_activate(void)
{
    bool setup = !model_preferences()->onboarded || app_problem()[0];
    ui_show(setup ? UI_WINDOW_WELCOME : UI_WINDOW_SETTINGS);
}

void ui_toggle_cheat_sheet(void) { app_cheat_sheet(!app_cheat_sheet_visible()); }

/* Never leave the recorder or the key viewer listening for a window that's gone. */
void windows_forget_capture(view *v)
{
    if (model_capture_owner() == v) model_capture_stop();
}

void ui_changed(void)
{
    if (!hidden || change_posted) return;
    change_posted = true;
    PostMessageW(hidden, UI_WM_CHANGED, 0, 0);
}

static void show_changes(void)
{
    change_posted = false;
    /* stop listening once the user is in another window */
    view *v = model_capture_owner();
    if (v && !view_active(v)) model_capture_stop();
    for (int k = 0; k < UI_WINDOW_COUNT; k++)
        if (view_window(views[k])) view_refresh(views[k]);
    tray_update();
}

/* ------------------------------------------------------------------ commands from other copies */

static void show_what(const char *what)
{
    settings_pane pane = model_pane_from_name(what);
    if (!strcmp(what, "settings")) ui_show(UI_WINDOW_SETTINGS);
    else if (!strcmp(what, "help")) ui_show(UI_WINDOW_HELP);
    else if (!strcmp(what, "welcome")) ui_show(UI_WINDOW_WELCOME);
    else if (!strcmp(what, "cheatsheet")) ui_toggle_cheat_sheet();
    else if (pane != PANE_COUNT) ui_show_settings(pane);
    else ui_log("i3-mouse: --show knows settings, help, welcome, cheatsheet and the Settings panes, not %s\n", what);
}

static void run_command(const char *action, const char *arg)
{
    if (!strcmp(action, "activate")) ui_activate();
    else if (!strcmp(action, "mode")) app_enter_mode(arg);
    else if (!strcmp(action, "show")) show_what(arg);
    else if (!strcmp(action, "pause")) app_set_paused(true);
    else if (!strcmp(action, "resume")) app_set_paused(false);
    else if (!strcmp(action, "update")) updater_update_now();
    else if (!strcmp(action, "quit")) app_quit();
}

static char command_action[16], command_arg[64];

/* Once the sender has its answer: a window that opens may take a moment. */
static void command_later(void)
{
    run_command(command_action, command_arg);
    model_refresh();
}

/* "action\0argument\0", from a program of the same user. */
static bool take_command(const COPYDATASTRUCT *c)
{
    const char *s = c->lpData;
    size_t n = c->cbData;
    if (c->dwData != COMMAND_SIGNATURE || n < 2 || n > sizeof command_action + sizeof command_arg || s[n - 1]) return false;
    size_t first = strlen(s) + 1;
    snprintf(command_action, sizeof command_action, "%s", s);
    snprintf(command_arg, sizeof command_arg, "%s", first < n ? s + first : "");
    if (!strcmp(command_action, "mode")) run_command(command_action, command_arg);   /* a shortcut: at once */
    else ui_later(command_later, 0);
    return true;
}

int ui_remote(const char *action, const char *arg)
{
    HWND w = FindWindowW(L"" APP_ID, NULL);
    if (!w) return 1;
    char data[80];
    int n = snprintf(data, sizeof data, "%s", action) + 1;
    n += snprintf(data + n, sizeof data - (size_t)n, "%s", arg ? arg : "") + 1;
    if (n > (int)sizeof data) return 1;
    COPYDATASTRUCT c = {COMMAND_SIGNATURE, (DWORD)n, data};
    DWORD pid = 0;
    DWORD_PTR result = 0;
    GetWindowThreadProcessId(w, &pid);
    AllowSetForegroundWindow(pid);      /* it may bring its window to the front for us */
    SetLastError(0);
    if (SendMessageTimeoutW(w, WM_COPYDATA, 0, (LPARAM)&c, SMTO_ABORTIFHUNG, 5000, &result)) return 0;
    return GetLastError() == ERROR_ACCESS_DENIED ? 2 : 1;
}

void ui_show_on_start(const char *what) { snprintf(show_on_start, sizeof show_on_start, "%s", what); }

/* ------------------------------------------------------------------ the hidden window */

static void new_theme(void)
{
    view_theme_changed();
    tray_update();
}

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (tray_message(m, w, l)) return 0;
    switch (m) {
    case APP_WM_EVENT: ui_event((int)w); return 0;
    case APP_WM_KEY: app_captured_key(w, l); return 0;
    case UI_WM_CHANGED: show_changes(); return 0;
    case UI_WM_FILE: store_file_changed(); return 0;
    case UI_WM_UPDATER: updater_answer((void *)l); return 0;
    case WM_TIMER: on_timer(w); return 0;
    case WM_COPYDATA: return take_command((const COPYDATASTRUCT *)l);
    case WM_SETTINGCHANGE:
    case WM_SYSCOLORCHANGE:
    case WM_THEMECHANGED:
        ui_later(new_theme, 100);       /* they come in bunches */
        return 0;
    case WM_CLOSE: app_quit(); return 0;
    case WM_ENDSESSION:
        if (w) store_flush();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

/* Menus in the dark like the rest of a dark desktop. There is no documented way;
 * this is what Explorer and Notepad call, by number, and it is left out where it
 * doesn't exist. */
static void dark_menus(void)
{
    typedef int (WINAPI *set_mode)(int);
    typedef void (WINAPI *flush_menus)(void);
    wchar_t build[16] = L"0";
    DWORD n = sizeof build;
    RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"CurrentBuild", RRF_RT_REG_SZ,
                 NULL, build, &n);
    if (_wtoi(build) < 18362) return;
    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux) return;
    set_mode set = (set_mode)(uintptr_t)GetProcAddress(ux, MAKEINTRESOURCEA(135));
    flush_menus flush = (flush_menus)(uintptr_t)GetProcAddress(ux, MAKEINTRESOURCEA(136));
    if (set) set(1);                    /* follow the system */
    if (flush) flush();
}

bool ui_claim(void)
{
    only_copy = CreateMutexW(NULL, FALSE, L"Local\\" APP_ID);
    bool other = !only_copy || GetLastError() == ERROR_ALREADY_EXISTS, go_on = false;
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (other && install_replaces(&go_on)) {
        if (!go_on) return false;
        other = false;
    }
    if (other) {
        /* the other copy may still be starting */
        for (int i = 0; i < 20; i++) {
            if (ui_remote(show_on_start[0] ? "show" : "activate", show_on_start) == 0) break;
            Sleep(100);
        }
        return false;
    }
    SetCurrentProcessExplicitAppUserModelID(L"" APP_ID);
    dark_menus();
    WNDCLASSW wc = {.lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"" APP_ID};
    RegisterClassW(&wc);
    /* a real window, never shown: broadcasts don't reach message-only ones */
    hidden = CreateWindowExW(WS_EX_TOOLWINDOW, wc.lpszClassName, L"i3-mouse", WS_POPUP, 0, 0, 0, 0, NULL, NULL,
                             wc.hInstance, NULL);
    app_ui_window(hidden);
    return true;
}

void ui_start(void)
{
    model_refresh();
    store_watch();
    install_refresh();
    tray_start();
    updater_start();
    if (!model_preferences()->onboarded || app_problem()[0]) ui_show(UI_WINDOW_WELCOME);
    if (show_on_start[0]) show_what(show_on_start);
}

/* F1 and Ctrl+comma work in every window, entries included. */
static bool shortcut(const MSG *m)
{
    if (m->message != WM_KEYDOWN) return false;
    if (m->wParam == VK_F1) ui_show(UI_WINDOW_HELP);
    else if (m->wParam == VK_OEM_COMMA && GetKeyState(VK_CONTROL) < 0) ui_show(UI_WINDOW_SETTINGS);
    else return false;
    return true;
}

int ui_run(void)
{
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) {
        if (shortcut(&m)) continue;
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    return 0;
}

void ui_quit(void)
{
    if (quitting) return;
    quitting = true;
    store_flush();
    model_capture_stop();
    for (int k = 0; k < UI_WINDOW_COUNT; k++) {
        view_free(views[k]);
        views[k] = NULL;
    }
    tray_stop();
    app_ui_window(NULL);
    HWND w = hidden;
    hidden = NULL;
    DestroyWindow(w);
    ReleaseMutex(only_copy);
    CloseHandle(only_copy);
    PostQuitMessage(0);
}

void ui_event(int event)
{
    char old[32];
    snprintf(old, sizeof old, "%s", app_mode());
    model_refresh();
    if (event == ENGINE_EVENT_HELP) {
        ui_toggle_cheat_sheet();
    } else if (event == ENGINE_EVENT_MODE) {
        if (!strcmp(app_mode(), "default")) app_cheat_sheet(false);
        else if (model_preferences()->cheat_sheet_on_enter && !strcmp(old, "default")) app_cheat_sheet(true);
    }
}
