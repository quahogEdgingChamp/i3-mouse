/* i3-mouse --doctor: what the Windows backend sees, for bug reports and for
 * finding out why a key does nothing. It sets no hook and may run while another
 * copy runs. */
#include "win.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../linux/describe.h"

#define LABEL "%-15s"

/* The build number as people know it: GetVersionEx answers with the version a
 * program's manifest names, the registry with the real one. */
void app_windows_version(char *out, size_t len)
{
    wchar_t build[32] = L"?", name[64] = L"";
    DWORD ubr = 0, n = sizeof build;
    static const wchar_t KEY[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    RegGetValueW(HKEY_LOCAL_MACHINE, KEY, L"CurrentBuild", RRF_RT_REG_SZ, NULL, build, &n);
    n = sizeof name;
    RegGetValueW(HKEY_LOCAL_MACHINE, KEY, L"DisplayVersion", RRF_RT_REG_SZ, NULL, name, &n);
    n = sizeof ubr;
    RegGetValueW(HKEY_LOCAL_MACHINE, KEY, L"UBR", RRF_RT_REG_DWORD, NULL, &ubr, &n);
    snprintf(out, len, "Windows %s %ls (build %ls.%lu)", _wtoi(build) >= 22000 ? "11" : "10", name, build, ubr);
}

static DWORD hook_timeout(void)
{
    DWORD ms = 0, n = sizeof ms;
    wchar_t text[16];
    if (!RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"LowLevelHooksTimeout", RRF_RT_REG_DWORD, NULL, &ms, &n))
        return ms;
    n = sizeof text;
    if (!RegGetValueW(HKEY_CURRENT_USER, L"Control Panel\\Desktop", L"LowLevelHooksTimeout", RRF_RT_REG_SZ, NULL, text, &n))
        return (DWORD)_wtoi(text);
    return 0;
}

static LRESULT CALLBACK pass_on(int code, WPARAM w, LPARAM l) { return CallNextHookEx(NULL, code, w, l); }

static void chords(void)
{
    const config *c = engine_config();
    int shown = 0;
    printf("Chords of the default mode:\n");
    for (int i = 0; i < c->nbinds; i++) {
        const binding *b = &c->binds[i];
        if (b->mode != MODE_DEFAULT) continue;
        char chord[64], what[64] = "";
        describe_config_chord(b->key, b->mods, chord, sizeof chord);
        if (b->ncmds && b->cmds[0].type == CMD_MODE)
            snprintf(what, sizeof what, "mode %s", describe_mode_name(c, b->cmds[0].arg));
        printf("  %-18s %s\n", chord, what);
        shown++;
    }
    if (!shown) printf("  none: only the tray menu or i3-mouse --mode can start a mode\n");
}

int app_doctor(void)
{
    char text[1024];
    printf("i3-mouse %s\n\n", app_version());
    app_windows_version(text, sizeof text);
    printf(LABEL "%s\n", "System", text);
    printf(LABEL "%s\n", "Rights", app_is_admin() ? "administrator: keys reach i3-mouse in every program"
                                                  : "usual ones: programs that run as administrator keep their keys");
    if (GetSystemMetrics(SM_REMOTESESSION)) printf(LABEL "a remote desktop session\n", "Session");

    app_displays(text, sizeof text);
    bool first = true;
    for (char *line = strtok(text, "\n"); line; line = strtok(NULL, "\n"), first = false)
        printf(LABEL "%s\n", first ? "Displays" : "", line);

    /* the same call the app makes; a hook set here is gone again at once */
    win_instance = GetModuleHandleW(NULL);
    HHOOK h = SetWindowsHookExW(WH_KEYBOARD_LL, pass_on, win_instance, 0);
    bool hook = h != NULL;
    if (h) {
        UnhookWindowsHookEx(h);
        DWORD ms = hook_timeout();
        if (ms) printf(LABEL "can be set; Windows waits %lu ms for it\n", "Keyboard hook", ms);
        else printf(LABEL "can be set\n", "Keyboard hook");
    } else {
        char why[200];
        printf(LABEL "refused: %s\n", "Keyboard hook", win_error(GetLastError(), why, sizeof why));
    }
    printf(LABEL "%s\n", "i3-mouse", FindWindowW(L"" APP_ID, NULL) ? "a copy runs" : "no copy runs");
    printf("\n");
    chords();
    printf("\n");

    const char *path = engine_config_path(), *err = engine_last_error();
    printf(LABEL "%s", "Config", path[0] ? path : "built-in (no config file)");
    if (err[0]) printf("\n" LABEL "error: %s; the built-in config runs until it is fixed\n", "", err);
    else printf(", loads fine\n");
    const char *base = getenv("LOCALAPPDATA");
    printf(LABEL "%s\\i3-mouse\\i3-mouse.log\n", "Log", base ? base : "?");

    printf("\n%s\n", !hook    ? "Windows refuses the keyboard hook; i3-mouse can't hear your keys."
                     : err[0] ? "The config file has an error; i3-mouse runs on the built-in config."
                              : "No problem found.");
    return !hook || err[0] ? 1 : 0;
}
