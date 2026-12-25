/* make test-input: starts i3-mouse with a config of its own, sends it real keys
 * with SendInput, and checks what reaches a window, where the pointer goes and
 * what Windows thinks is held. It takes the desktop for some ten seconds.
 *
 * It is careful with that desktop: it waits until nobody uses the PC, sends keys
 * only while its own window is in front, clicks only inside that window, and
 * sends no Win chord before a harmless key has proved that the hook works. */
#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDLE_MS 3000

static int checks, failures;
#define CHECK(cond, what) do { checks++; bool ok_ = (cond); if (!ok_) failures++; \
    printf("  %s  %s\n", ok_ ? "ok  " : "FAIL", what); fflush(stdout); } while (0)

static HWND win;
static wchar_t dir[MAX_PATH], exe[MAX_PATH];
static PROCESS_INFORMATION app;

/* What the window has seen since the last forget(). */
static struct {
    int keys, chars, menus, wheel, wheels, presses, doubles, releases, moves;
    wchar_t last_char;
    WPARAM last_key;
    bool wheel_shift, press_shift, key_ctrl, key_shift;
    POINT press_at, release_at;
} saw;

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    POINT at = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
    switch (m) {
    case WM_KEYDOWN: case WM_SYSKEYDOWN:
        if (w == VK_SHIFT || w == VK_CONTROL || w == VK_MENU || w == VK_LWIN || w == 0xe8) break;
        saw.keys++;
        saw.last_key = w;
        saw.key_ctrl = GetKeyState(VK_CONTROL) < 0;
        saw.key_shift = GetKeyState(VK_SHIFT) < 0;
        break;
    case WM_CHAR: saw.chars++; saw.last_char = (wchar_t)w; return 0;
    case WM_ENTERMENULOOP:
        saw.menus++;
        PostMessageW(h, WM_CANCELMODE, 0, 0);
        break;
    case WM_MOUSEWHEEL:
        saw.wheels++;
        saw.wheel += GET_WHEEL_DELTA_WPARAM(w);
        saw.wheel_shift |= (LOWORD(w) & MK_SHIFT) != 0;
        return 0;
    case WM_LBUTTONDBLCLK:
        saw.doubles++;
        /* fall through */
    case WM_LBUTTONDOWN:
        saw.presses++;
        saw.press_shift = (w & MK_SHIFT) != 0;
        saw.press_at = at;
        return 0;
    case WM_LBUTTONUP: saw.releases++; saw.release_at = at; return 0;
    case WM_MOUSEMOVE: saw.moves++; return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void pump(int ms)
{
    ULONGLONG end = GetTickCount64() + (ULONGLONG)ms;
    MSG m;
    do {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(1);
    } while (GetTickCount64() < end);
}

static void forget(void) { pump(30); memset(&saw, 0, sizeof saw); }
static bool in_front(void) { return GetForegroundWindow() == win; }
static bool held(int vk) { return (GetAsyncKeyState(vk) & 0x8000) != 0; }

/* ------------------------------------------------------------------ the app */

static DWORD run(const wchar_t *arguments, bool wait)
{
    wchar_t line[MAX_PATH * 2];
    STARTUPINFOW si = {.cb = sizeof si};
    PROCESS_INFORMATION p;
    DWORD code = 99;
    swprintf(line, MAX_PATH * 2, L"\"%ls\" %ls", exe, arguments);
    if (!CreateProcessW(exe, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &p)) return code;
    if (!wait) {
        app = p;
        return 0;
    }
    WaitForSingleObject(p.hProcess, 5000);
    GetExitCodeProcess(p.hProcess, &code);
    CloseHandle(p.hThread);
    CloseHandle(p.hProcess);
    return code;
}

static void write_config(const char *text)
{
    wchar_t path[MAX_PATH + 32];
    swprintf(path, MAX_PATH + 32, L"%ls\\i3-mouse\\config", dir);
    FILE *f = _wfopen(path, L"wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

/* The built-in config after some lines of ours. */
static bool make_config(const wchar_t *path, const char *first)
{
    wchar_t command[MAX_PATH + 64];
    char line[1024];
    swprintf(command, MAX_PATH + 64, L"\"\"%ls\" --print-config\"", exe);
    FILE *in = _wpopen(command, L"rb"), *out = _wfopen(path, L"wb");
    size_t total = 0;
    if (!in || !out) return false;
    while (fgets(line, sizeof line, in)) {
        if (!strncmp(line, "mode \"normal\"", 13)) fputs(first, out);
        total += strlen(line);
        fputs(line, out);
    }
    fclose(out);
    return _pclose(in) == 0 && total > 1000;
}

/* ------------------------------------------------------------------ keys */

static void stop(int code)
{
    static const WORD MODS[] = {VK_LSHIFT, VK_RSHIFT, VK_LCONTROL, VK_LMENU, VK_LWIN};
    run(L"--quit", true);
    if (app.hProcess && WaitForSingleObject(app.hProcess, 3000) != WAIT_OBJECT_0) TerminateProcess(app.hProcess, 1);
    for (int i = 0; i < 5; i++)
        if (held(MODS[i])) keybd_event((BYTE)MODS[i], (BYTE)MapVirtualKeyW(MODS[i], 0), KEYEVENTF_KEYUP, 0);
    static const wchar_t *const LEFT[] = {L"\\i3-mouse\\config", L"\\i3-mouse\\app.ini", L"\\i3-mouse", L""};
    for (int i = 0; i < 4; i++) {
        wchar_t path[MAX_PATH + 32];
        swprintf(path, MAX_PATH + 32, L"%ls%ls", dir, LEFT[i]);
        if (!DeleteFileW(path)) RemoveDirectoryW(path);
    }
    printf("%d checks, %d failed\n", checks, failures);
    exit(code ? code : failures != 0);
}

static void key(WORD vk, bool down)
{
    if (down && !in_front()) {
        printf("another window came to the front; stopping\n");
        stop(1);
    }
    INPUT in = {.type = INPUT_KEYBOARD};
    in.ki.wVk = vk;
    in.ki.wScan = (WORD)MapVirtualKeyW(vk, MAPVK_VK_TO_VSC);
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    if (vk == VK_LWIN || vk == VK_RCONTROL || vk == VK_RMENU || vk == VK_RSHIFT) in.ki.dwFlags |= KEYEVENTF_EXTENDEDKEY;
    SendInput(1, &in, sizeof in);
    pump(15);
}

static void tap(WORD vk) { key(vk, true); key(vk, false); }

static POINT pointer(void)
{
    POINT p = {0, 0};
    GetCursorPos(&p);
    return p;
}

/* The pointer into the middle of the window, where a click hits nobody else. */
static bool to_window(void)
{
    RECT r;
    GetClientRect(win, &r);
    POINT p = {r.right / 2, r.bottom / 2};
    ClientToScreen(win, &p);
    SetCursorPos(p.x, p.y);
    pump(30);
    return WindowFromPoint(p) == win;
}

/* Whether a mode is on: a plain key is then swallowed. */
static bool typing(void)
{
    forget();
    tap('X');
    pump(20);
    return saw.keys == 1 && saw.last_key == 'X';
}

/* ------------------------------------------------------------------ the checks */

static void moving(void)
{
    printf("moving\n");
    to_window();
    forget();
    POINT a = pointer();
    tap('L');
    POINT b = pointer();
    CHECK(b.x >= a.x + 12 && b.y == a.y, "a tap of l moves right by a step");
    CHECK(saw.keys == 0 && saw.chars == 0, "the window saw no key");
    a = b;
    key('J', true);
    pump(250);
    key('J', false);
    b = pointer();
    CHECK(b.y > a.y + 40 && b.x == a.x, "holding j glides down");
    pump(60);
    CHECK(pointer().y == b.y, "and letting go stops it");
}

static void modifiers(void)
{
    printf("modifiers in a mode\n");
    to_window();
    forget();
    POINT a = pointer();
    key(VK_RSHIFT, true);
    pump(200);
    CHECK(pointer().y > a.y + 20, "a held right Shift moves down, as the j it stands for");
    CHECK(!held(VK_RSHIFT), "and the apps don't see it held");
    key(VK_RSHIFT, false);
    a = pointer();
    pump(60);
    CHECK(pointer().y == a.y, "letting go of it stops the pointer");

    to_window();
    forget();
    key(VK_LSHIFT, true);
    CHECK(!held(VK_LSHIFT), "Shift for faster stays away from the apps");
    key('N', true);
    pump(150);
    key('N', false);
    CHECK(saw.wheel < 0 && !saw.wheel_shift, "scrolling down with it is not a Shift-scroll");
    CHECK(saw.wheel % 40 == 0, "in steps of whole lines");
    key(VK_LSHIFT, false);

    forget();
    tap('N');
    pump(30);
    CHECK(saw.wheels >= 1 && saw.wheel <= -40, "a tap of n scrolls");

    forget();
    key(VK_LMENU, true);
    pump(40);
    key(VK_LMENU, false);
    pump(60);
    CHECK(saw.menus == 0, "a lone Alt for slower doesn't open the menu bar");
}

static void clicking(void)
{
    printf("clicking\n");
    if (!to_window()) {
        CHECK(false, "the pointer is over the test's window");
        return;
    }
    forget();
    pump(GetDoubleClickTime() + 50);
    tap(VK_SPACE);
    pump(30);
    CHECK(saw.presses == 1 && saw.releases == 1 && !saw.press_shift && saw.chars == 0, "Space clicks");
    tap(VK_SPACE);
    pump(30);
    CHECK(saw.doubles == 1, "twice quickly is a double click");
    pump(GetDoubleClickTime() + 50);
    forget();
    key(VK_LSHIFT, true);
    tap(VK_SPACE);
    pump(30);
    CHECK(saw.presses == 1 && saw.press_shift, "with Shift held it is a Shift-click");
    CHECK(!held(VK_LSHIFT), "and Shift is gone again for the apps");
    key(VK_LSHIFT, false);

    pump(GetDoubleClickTime() + 50);
    forget();
    tap('V');
    pump(30);
    CHECK(saw.presses == 1 && saw.releases == 0 && held(VK_LBUTTON), "v holds the button down");
    key('L', true);
    pump(120);
    key('L', false);
    tap('V');
    pump(30);
    CHECK(saw.releases == 1 && saw.release_at.x > saw.press_at.x + 10, "and drops it where the pointer went");
}

static void leaving(void)
{
    printf("leaving with a modifier held\n");
    forget();
    key(VK_LSHIFT, true);
    tap(VK_ESCAPE);
    forget();
    tap('A');
    pump(30);
    CHECK(saw.chars == 1 && saw.last_char == L'A', "Shift held through Esc types a capital letter");
    CHECK(held(VK_LSHIFT), "the apps see it held now");
    key(VK_LSHIFT, false);
    CHECK(!held(VK_LSHIFT), "and let go");
    CHECK(typing(), "keys type again");
}

/* Only after the hook has shown that it swallows keys. */
static void chords(void)
{
    printf("Win+M\n");
    forget();
    key(VK_LWIN, true);
    tap('M');
    key(VK_LWIN, false);
    pump(700);
    CHECK(in_front(), "the window is still in front: no Start menu, nothing minimised");
    CHECK(!held(VK_LWIN), "Win is up");
    if (!in_front()) stop(1);
    CHECK(!typing(), "mouse mode is on");
    key(VK_LWIN, true);
    tap('M');
    key(VK_LWIN, false);
    pump(400);
    CHECK(in_front() && typing(), "Win+M again goes back to typing");
}

static void passing(void)
{
    printf("chords for the app (passthrough Ctrl in this config)\n");
    run(L"--mode normal", true);
    pump(60);
    forget();
    key(VK_LSHIFT, true);
    key(VK_LCONTROL, true);
    tap('K');
    key(VK_LCONTROL, false);
    key(VK_LSHIFT, false);
    pump(30);
    CHECK(saw.keys == 1 && saw.last_key == 'K' && saw.key_ctrl && saw.key_shift,
          "Shift, hidden before Ctrl came, joins Ctrl+Shift+K");
    CHECK(!held(VK_LSHIFT) && !held(VK_LCONTROL), "and nothing stays held");
    tap(VK_ESCAPE);
}

static void hint_mode(void)
{
    printf("hints\n");
    run(L"--mode hint", true);
    pump(150);
    forget();
    tap('A');
    tap('S');
    pump(60);
    MONITORINFO mi = {.cbSize = sizeof mi};
    GetMonitorInfoW(MonitorFromPoint((POINT){0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    POINT p = pointer();
    CHECK(p.x > 0 && p.x < mi.rcMonitor.right / 4 && p.y < mi.rcMonitor.bottom / 6 && saw.keys == 0,
          "typing as jumps to the second label");
    tap(VK_ESCAPE);
}

static void pausing(void)
{
    printf("pause and reload\n");
    run(L"--pause", true);
    pump(100);
    run(L"--mode normal", true);        /* ends the pause, as choosing a mode in the menu does */
    pump(60);
    CHECK(!typing(), "a mode chosen while paused starts");
    tap(VK_ESCAPE);
    run(L"--pause", true);
    pump(100);
    forget();
    CHECK(typing(), "paused, keys type");
    run(L"--resume", true);
    write_config("step 100\nbindsym Ctrl+Alt+F9 mode normal\nmode \"normal\" {\nbindsym l move right\n}\n");
    pump(900);
    run(L"--mode normal", true);
    pump(60);
    to_window();
    POINT a = pointer();
    tap('L');
    CHECK(pointer().x >= a.x + 100, "a changed config file loads by itself");
    tap(VK_ESCAPE);
    CHECK(typing(), "Esc leaves a mode that doesn't bind it");
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc != 2 || !MultiByteToWideChar(CP_ACP, 0, argv[1], -1, dir, MAX_PATH) ||
        !GetFullPathNameW(dir, MAX_PATH, exe, NULL)) {
        fprintf(stderr, "usage: test_input i3-mouse.exe\n");
        return 2;
    }
    if (FindWindowW(L"local.i3mouse", NULL)) {
        fprintf(stderr, "i3-mouse runs already; quit it first\n");
        return 2;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    /* a folder for its config, so yours isn't touched and no Welcome window opens */
    wchar_t temp[MAX_PATH], path[MAX_PATH + 32];
    GetTempPathW(MAX_PATH, temp);
    swprintf(dir, MAX_PATH, L"%lsi3-mouse-test-%lu", temp, GetCurrentProcessId());
    CreateDirectoryW(dir, NULL);
    swprintf(path, MAX_PATH + 32, L"%ls\\i3-mouse", dir);
    CreateDirectoryW(path, NULL);
    SetEnvironmentVariableW(L"XDG_CONFIG_HOME", dir);
    SetEnvironmentVariableW(L"I3MOUSE_CONFIG", NULL);
    swprintf(path, MAX_PATH + 32, L"%ls\\i3-mouse\\app.ini", dir);
    WritePrivateProfileStringW(L"app", L"onboarded", L"1", path);
    WritePrivateProfileStringW(L"app", L"show-tray-icon", L"0", path);
    WritePrivateProfileStringW(L"app", L"check-for-updates", L"0", path);
    swprintf(path, MAX_PATH + 32, L"%ls\\i3-mouse\\config", dir);
    if (!make_config(path, "passthrough Super+Ctrl\n")) {
        fprintf(stderr, "i3-mouse --print-config did not work\n");
        return 1;
    }

    LASTINPUTINFO li = {.cbSize = sizeof li};
    for (int i = 0; ; i++) {
        GetLastInputInfo(&li);
        if (GetTickCount() - li.dwTime >= IDLE_MS) break;
        if (i == 0) printf("waiting until nobody uses the keyboard and mouse...\n");
        if (i == 240) {
            printf("skipped: the PC is in use\n");
            return 77;
        }
        Sleep(500);
    }

    WNDCLASSW wc = {.style = CS_DBLCLKS, .lpfnWndProc = proc, .hInstance = GetModuleHandleW(NULL),
                    .lpszClassName = L"i3-mouse input test", .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1),
                    .hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW)};
    RegisterClassW(&wc);
    HMENU bar = CreateMenu();
    AppendMenuW(bar, MF_STRING, 1, L"&File");
    int w = GetSystemMetrics(SM_CXSCREEN), h = GetSystemMetrics(SM_CYSCREEN);
    win = CreateWindowExW(WS_EX_TOPMOST, wc.lpszClassName, L"i3-mouse is testing its keys, a few seconds",
                          WS_OVERLAPPEDWINDOW | WS_VISIBLE, w / 5, h / 5, w * 3 / 5, h * 3 / 5, NULL, bar, wc.hInstance, NULL);
    POINT before = pointer();
    run(L"", false);
    for (int i = 0; i < 50 && !FindWindowW(L"local.i3mouse", NULL); i++) pump(100);
    /* a key of our own makes Windows let us take the front */
    keybd_event(0xe8, 0, 0, 0);
    keybd_event(0xe8, 0, KEYEVENTF_KEYUP, 0);
    SetForegroundWindow(win);
    pump(400);
    if (!in_front()) {
        printf("skipped: Windows keeps another window in front\n");
        stop(77);
    }

    printf("the hook\n");
    CHECK(typing(), "without a mode, keys reach the window");
    CHECK(run(L"--mode normal", true) == 0, "i3-mouse --mode normal reaches the copy that runs");
    pump(60);
    bool works = !typing();
    CHECK(works, "in mouse mode they don't");
    if (works) {
        moving();
        modifiers();
        clicking();
        leaving();
        chords();
        passing();
        hint_mode();
        pausing();
    }
    SetCursorPos(before.x, before.y);
    run(L"--quit", true);
    CHECK(WaitForSingleObject(app.hProcess, 3000) == WAIT_OBJECT_0, "i3-mouse --quit ends it");
    CHECK(!held(VK_LSHIFT) && !held(VK_LWIN) && !held(VK_LMENU) && !held(VK_LBUTTON), "nothing is left held down");
    DestroyWindow(win);
    stop(0);
}
