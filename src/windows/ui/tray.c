/* The tray icon: it shows what i3-mouse is doing, and its menu holds the modes,
 * pause, Help and Settings. Left click opens the app, right click the menu,
 * middle click pauses. The twin of src/linux/ui/tray.c. */
#include "ui.h"

#include <shellapi.h>
#include <stdio.h>
#include <string.h>

#define TRAY_WM       (WM_APP + 2)
#define RETRY_MS      2000
#define MENU_TEXT_MAX 90

enum { DO_NOTHING = 1, DO_CONFIG, DO_UPDATE, DO_MOUSE, DO_HINT, DO_GRID, DO_TYPING, DO_PAUSE, DO_KEYS, DO_HELP,
       DO_SETTINGS, DO_QUIT };

static bool started, there;
static UINT taskbar_created;
static HICON icon;
static int icon_kind = -1, icon_size;
static bool icon_dark;

static draw_glyph_kind current_glyph(void)
{
    if (app_problem()[0] || app_config_error()[0]) return GLYPH_PROBLEM;
    if (app_paused()) return GLYPH_PAUSED;
    if (app_blocked_by()[0]) return GLYPH_BUSY;
    return strcmp(app_mode(), "default") ? GLYPH_ACTIVE : GLYPH_IDLE;
}

/* The taskbar has a light and a dark look of its own, apart from the apps'. */
static bool dark_taskbar(void)
{
    DWORD light = 0, n = sizeof light;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                 L"SystemUsesLightTheme", RRF_RT_REG_DWORD, NULL, &light, &n);
    return !light;
}

static bool make_icon(void)
{
    draw_glyph_kind k = current_glyph();
    int size = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    bool dark = dark_taskbar();
    if (icon && (int)k == icon_kind && size == icon_size && dark == icon_dark) return false;
    canvas c;
    if (!canvas_open(&c, size, size)) return false;
    uint32_t color = k == GLYPH_ACTIVE ? (dark ? BRAND_TEAL : 0x14807au) : dark ? 0xffffffu : 0x1b1f24u;
    draw_glyph(c.g, 0, 0, size, k, color << 8 | 0xff);
    HICON made = canvas_icon(&c);
    canvas_close(&c);
    if (!made) return false;
    if (icon) DestroyIcon(icon);
    icon = made;
    icon_kind = (int)k;
    icon_size = size;
    icon_dark = dark;
    return true;
}

static NOTIFYICONDATAW data(void)
{
    char tip[128];
    NOTIFYICONDATAW n = {.cbSize = sizeof n, .hWnd = ui_window(), .uID = 1,
                         .uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP, .uCallbackMessage = TRAY_WM, .hIcon = icon};
    snprintf(tip, sizeof tip, "i3-mouse — %s", model_status_line());
    view_wide(tip, n.szTip, sizeof n.szTip / sizeof n.szTip[0]);
    return n;
}

/* At login the taskbar may not be ready; it says so later, or this tries again. */
static void add(void)
{
    if (!started || there || !model_preferences()->show_tray) return;
    make_icon();
    NOTIFYICONDATAW n = data();
    there = Shell_NotifyIconW(NIM_ADD, &n);
    if (!there) {
        ui_later(add, RETRY_MS);
        return;
    }
    n.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &n);
}

static void take_away(void)
{
    ui_cancel(add);
    if (!there) return;
    NOTIFYICONDATAW n = {.cbSize = sizeof n, .hWnd = ui_window(), .uID = 1};
    Shell_NotifyIconW(NIM_DELETE, &n);
    there = false;
}

void tray_update(void)
{
    static char tip[128];
    if (!started) return;
    if (!model_preferences()->show_tray) {
        take_away();
        return;
    }
    if (!there) {
        add();
        return;
    }
    bool changed = make_icon() || strcmp(tip, model_status_line());
    if (!changed) return;
    snprintf(tip, sizeof tip, "%s", model_status_line());
    NOTIFYICONDATAW n = data();
    Shell_NotifyIconW(NIM_MODIFY, &n);
}

void tray_start(void)
{
    started = true;
    taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    /* a copy that runs as administrator would not hear it from the taskbar otherwise */
    ChangeWindowMessageFilterEx(ui_window(), taskbar_created, MSGFLT_ALLOW, NULL);
    add();
}

void tray_stop(void)
{
    take_away();
    started = false;
    if (icon) DestroyIcon(icon);
    icon = NULL;
}

/* ------------------------------------------------------------------ the menu */

static void item(HMENU m, int id, const char *text, bool enabled)
{
    wchar_t w[300];
    AppendMenuW(m, MF_STRING | (enabled ? 0 : MF_GRAYED), (UINT_PTR)id, view_wide(text, w, 300));
}

static void line(HMENU m) { AppendMenuW(m, MF_SEPARATOR, 0, NULL); }

/* Built each time it opens, so it always shows the live state. */
static HMENU build(void)
{
    HMENU m = CreatePopupMenu();
    char text[300], chord[64];
    snprintf(text, sizeof text, "i3-mouse — %s", model_status_line());
    item(m, DO_NOTHING, text, false);
    if (app_problem()[0]) item(m, DO_NOTHING, app_problem(), false);
    if (app_blocked_by()[0]) {
        snprintf(text, sizeof text, "%s runs as administrator, so its keys are its own", app_blocked_by());
        item(m, DO_NOTHING, text, false);
    }
    if (app_config_error()[0]) {
        snprintf(text, sizeof text, "Config error: %.*s%s", MENU_TEXT_MAX, app_config_error(),
                 strlen(app_config_error()) > MENU_TEXT_MAX ? "…" : "");
        item(m, DO_CONFIG, text, true);
    }
    updater_state u = updater_now();
    if (updater_version()[0] && (u == UPDATER_AVAILABLE || u == UPDATER_FAILED)) {
        snprintf(text, sizeof text, "Update to %s…", updater_version());
        item(m, DO_UPDATE, text, true);
    } else if (u == UPDATER_DOWNLOADING || u == UPDATER_INSTALLING) {
        snprintf(text, sizeof text, "Updating to %s…", updater_version());
        item(m, DO_NOTHING, text, false);
    }
    line(m);
    bool ready = !app_problem()[0] && !app_paused();
    if (!strcmp(app_mode(), "default")) {
        bool have = model_activation("normal", chord, sizeof chord);
        snprintf(text, sizeof text, "Mouse Mode%s%s", have ? "\t" : "", have ? chord : "");
        item(m, DO_MOUSE, text, ready);
        have = model_activation("hint", chord, sizeof chord);
        snprintf(text, sizeof text, "Hint Mode%s%s", have ? "\t" : "", have ? chord : "");
        item(m, DO_HINT, text, ready);
        if (model_has_mode("grid")) item(m, DO_GRID, "Grid Mode", ready);
    } else {
        item(m, DO_TYPING, "Back to Typing", true);
    }
    item(m, DO_PAUSE, "Pause i3-mouse", true);
    if (app_paused()) CheckMenuItem(m, DO_PAUSE, MF_BYCOMMAND | MF_CHECKED);
    line(m);
    item(m, DO_KEYS, "Show Keys", true);
    item(m, DO_HELP, "Help…", true);
    item(m, DO_SETTINGS, "Settings…", true);
    line(m);
    item(m, DO_QUIT, "Quit i3-mouse", true);
    return m;
}

static void show_menu(int x, int y)
{
    model_refresh();
    HMENU m = build();
    HWND w = ui_window();
    SetForegroundWindow(w);             /* or the menu stays when the user clicks elsewhere */
    int picked = (int)TrackPopupMenuEx(m, TPM_RETURNCMD | TPM_RIGHTBUTTON, x, y, w, NULL);
    PostMessageW(w, WM_NULL, 0, 0);
    DestroyMenu(m);
    switch (picked) {
    case DO_CONFIG: store_ensure_file(); ui_open(store_path(), NULL); break;
    case DO_UPDATE: updater_install(); break;
    case DO_MOUSE: app_enter_mode("normal"); break;
    case DO_HINT: app_enter_mode("hint"); break;
    case DO_GRID: app_enter_mode("grid"); break;
    case DO_TYPING: app_enter_mode("default"); break;
    case DO_PAUSE: app_set_paused(!app_paused()); break;
    case DO_KEYS: ui_toggle_cheat_sheet(); break;
    case DO_HELP: ui_show(UI_WINDOW_HELP); break;
    case DO_SETTINGS: ui_show(UI_WINDOW_SETTINGS); break;
    case DO_QUIT: app_quit(); break;
    }
}

bool tray_message(UINT m, WPARAM w, LPARAM l)
{
    if (taskbar_created && m == taskbar_created) {
        there = false;                  /* the taskbar started again and knows nothing of us */
        add();
        return true;
    }
    if (m != TRAY_WM) return false;
    switch (LOWORD(l)) {
    case NIN_SELECT:
    case NIN_SELECT | 1: /* NIN_KEYSELECT */
        ui_activate();
        break;
    case WM_MBUTTONUP: app_set_paused(!app_paused()); break;
    case WM_CONTEXTMENU: show_menu((short)LOWORD(w), (short)HIWORD(w)); break;
    }
    return true;
}
