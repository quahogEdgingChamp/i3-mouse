/* Updates on Windows: once a day the newest release on GitHub is compared with
 * this copy (src/update.c reads it), and Update downloads its program, checks
 * the signature, puts it in place of this one and starts it. The twin of
 * src/linux/ui/updater.c, and the same release key: the download must carry a
 * signature by it, which ssh-keygen checks; Windows 10 and 11 bring that along.
 *
 * The network and ssh-keygen take their time, so they work on a thread, which
 * hands its answer to the UI's window. */
#include "ui.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <winhttp.h>

#include "../../update.h"
#include "../../version.h"

#define FIRST_CHECK_MS      (60 * 1000)         /* after the start, so the desktop can settle */
#define DUE_EVERY_MS        (3600 * 1000)       /* a sleeping PC stretches long timers: look often */
#define CHECK_EVERY_SECONDS (24 * 3600)
#define MAX_JSON            (2 * 1024 * 1024)
#define MAX_PROGRAM         (64 * 1024 * 1024)
#define PATH_LEN            1024

#define RELEASE_SIGNER    "i3-mouse-release"
#define RELEASE_NAMESPACE "i3-mouse-update"
#ifndef RELEASE_KEY         /* the public half; the same as in src/linux/ui/updater.c */
#define RELEASE_KEY "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIG+hZnNEYYHIs0U4mheAgR8C4OryzmzzmzhcV19DkJyQ"
#endif

static updater_state state = UPDATER_IDLE;
static update_release latest;
static char version[32], error[400];
static bool install_when_known;         /* i3-mouse --update: install once the check finds one */
static bool by_hand;                    /* the release has no program for us: open its page */
static ULONGLONG last_check;

updater_state updater_now(void) { return state; }
const char *updater_version(void) { return version; }

bool updater_busy(void)
{
    return state == UPDATER_CHECKING || state == UPDATER_DOWNLOADING || state == UPDATER_INSTALLING;
}

static void set_state(updater_state s)
{
    state = s;
    ui_changed();
}

static void fail(updater_state s, const char *why)
{
    snprintf(error, sizeof error, "%s", why);
    ui_log("i3-mouse: %s: %s\n", s == UPDATER_CHECK_FAILED ? "update check" : "update", error);
    install_when_known = false;
    set_state(s);
    if (s == UPDATER_FAILED) ui_show_settings(PANE_ABOUT);   /* someone asked for it: say why it didn't happen */
}

/* ------------------------------------------------------------------ the thread */

typedef struct {
    enum { CHECKED, INSTALLING, INSTALLED } kind;
    bool  ok;
    int   code;                 /* of HTTP, for a check */
    char *body;
    char  why[400];
} answer;

static void give(answer *a)
{
    if (!ui_window() || !PostMessageW(ui_window(), UI_WM_UPDATER, 0, (LPARAM)a)) {
        free(a->body);
        free(a);
    }
}

static bool testing(void)
{
    const char *test = getenv("I3M_UPDATE_URL");
    return test && test[0];
}

/* A GET, into memory. Plain http only for a test's own server. */
static char *fetch(const char *url, size_t max, size_t *len, int *code, char *why, size_t whylen)
{
    wchar_t w[2048], host[256], path[2048], agent[64];
    URL_COMPONENTS u = {.dwStructSize = sizeof u, .lpszHostName = host, .dwHostNameLength = 256, .lpszUrlPath = path,
                        .dwUrlPathLength = 2048};
    char *data = NULL, name[64];
    size_t n = 0, cap = 0;
    HINTERNET s = NULL, c = NULL, r = NULL;
    *code = 0;
    snprintf(why, whylen, "the address makes no sense");
    if (!WinHttpCrackUrl(view_wide(url, w, 2048), 0, 0, &u)) return NULL;
    bool secure = u.nScheme == INTERNET_SCHEME_HTTPS;
    if (!secure && !testing()) return NULL;
    snprintf(why, whylen, "there is no connection to %.200ls", host);
    snprintf(name, sizeof name, "i3-mouse/%s", app_version());
    s = WinHttpOpen(view_wide(name, agent, 64), WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (s) WinHttpSetTimeouts(s, 10000, 10000, 20000, 30000);
    c = s ? WinHttpConnect(s, host, u.nPort, 0) : NULL;
    r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, NULL, NULL, secure ? WINHTTP_FLAG_SECURE : 0) : NULL;
    static const wchar_t HEADERS[] = L"Accept: application/vnd.github+json, application/octet-stream\r\n"
                                     L"X-GitHub-Api-Version: 2022-11-28\r\n";
    if (!r || !WinHttpSendRequest(r, HEADERS, (DWORD)-1, NULL, 0, 0, 0) || !WinHttpReceiveResponse(r, NULL)) goto done;
    DWORD status = 0, size = sizeof status;
    WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, NULL, &status, &size, NULL);
    *code = (int)status;
    for (;;) {
        DWORD got = 0;
        if (n + 65536 + 1 > cap) {
            char *more = realloc(data, cap = (cap ? cap * 2 : 262144));
            if (!more) break;
            data = more;
        }
        if (!WinHttpReadData(r, data + n, 65536, &got)) break;
        n += got;
        if (!got) {
            data[n] = 0;
            *len = n;
            why[0] = 0;
            break;
        }
        if (n > max) {
            snprintf(why, whylen, "the answer is too long");
            break;
        }
    }
done:
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    if (s) WinHttpCloseHandle(s);
    if (why[0]) {
        free(data);
        data = NULL;
    }
    return data;
}

static DWORD WINAPI check_thread(void *data)
{
    answer *a = data;
    const char *test = getenv("I3M_UPDATE_URL");
    size_t len = 0;
    a->body = fetch(testing() ? test : I3M_UPDATE_URL, MAX_JSON, &len, &a->code, a->why, sizeof a->why);
    a->ok = a->body != NULL;
    give(a);
    return 0;
}

static bool save(const wchar_t *path, const void *data, size_t len)
{
    DWORD put = 0;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = WriteFile(h, data, (DWORD)len, &put, NULL) && put == len;
    CloseHandle(h);
    return ok;
}

/* ssh-keygen -Y verify, with the file on its input. */
static bool signature_good(const wchar_t *dir, const wchar_t *file, char *why, size_t whylen)
{
    static const char SIGNERS[] = RELEASE_SIGNER " namespaces=\"" RELEASE_NAMESPACE "\" " RELEASE_KEY "\n";
    wchar_t tool[MAX_PATH], signers[PATH_LEN], line[PATH_LEN * 3];
    UINT n = GetSystemDirectoryW(tool, MAX_PATH - 40);
    wcscpy(tool + n, L"\\OpenSSH\\ssh-keygen.exe");
    if (GetFileAttributesW(tool) == INVALID_FILE_ATTRIBUTES) {
        snprintf(why, whylen, "Windows' OpenSSH client checks the download, and it isn't installed. Add it under Settings › "
                              "System › Optional features, or install the update by hand");
        return false;
    }
    snprintf(why, whylen, "the signature could not be checked");
    swprintf(signers, PATH_LEN, L"%ls\\allowed_signers", dir);
    if (!save(signers, SIGNERS, sizeof SIGNERS - 1)) return false;
    swprintf(line, PATH_LEN * 3, L"\"%ls\" -Y verify -f \"%ls\" -I " RELEASE_SIGNER " -n " RELEASE_NAMESPACE " -s \"%ls.sig\"",
             tool, signers, file);
    SECURITY_ATTRIBUTES inherit = {sizeof inherit, NULL, TRUE};
    HANDLE in = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, &inherit, OPEN_EXISTING, 0, NULL);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_WRITE, &inherit, OPEN_EXISTING, 0, NULL);
    STARTUPINFOW si = {.cb = sizeof si, .dwFlags = STARTF_USESTDHANDLES, .hStdInput = in, .hStdOutput = nul, .hStdError = nul};
    PROCESS_INFORMATION p;
    DWORD code = 1;
    if (in != INVALID_HANDLE_VALUE && CreateProcessW(tool, line, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &p)) {
        if (WaitForSingleObject(p.hProcess, 30000) == WAIT_OBJECT_0) GetExitCodeProcess(p.hProcess, &code);
        else TerminateProcess(p.hProcess, 1);
        CloseHandle(p.hThread);
        CloseHandle(p.hProcess);
        if (code) snprintf(why, whylen, "the program's signature did not check out; nothing was installed");
    }
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    return code == 0;
}

/* A good signature on an old release must not pass for the new one. */
static bool is_version(const wchar_t *file, const char *want)
{
    char is[64];
    install_version_of(file, is, sizeof is);
    return is[0] && update_compare(is, want) == 0;
}

typedef struct { char program[512], signature[512], version[32]; } request;

static bool update_program(const request *q, char *why, size_t whylen)
{
    wchar_t dir[PATH_LEN], file[PATH_LEN], sig[PATH_LEN], me[PATH_LEN], old[PATH_LEN], fresh[PATH_LEN];
    const char *base = getenv("LOCALAPPDATA");
    char text[PATH_LEN];
    size_t len = 0, siglen = 0;
    int code = 0;
    snprintf(text, sizeof text, "%s\\i3-mouse", base ? base : ".");
    CreateDirectoryW(view_wide(text, dir, PATH_LEN), NULL);
    wcscat(dir, L"\\update");
    CreateDirectoryW(dir, NULL);
    swprintf(file, PATH_LEN, L"%ls\\i3-mouse.exe", dir);
    swprintf(sig, PATH_LEN, L"%ls.sig", file);

    char *signature = fetch(q->signature, 65536, &siglen, &code, why, whylen);
    bool ok = signature && code == 200 && save(sig, signature, siglen);
    free(signature);
    char *program = ok ? fetch(q->program, MAX_PROGRAM, &len, &code, why, whylen) : NULL;
    ok = ok && program && code == 200 && save(file, program, len);
    free(program);
    if (!ok) {
        char reason[200];
        snprintf(reason, sizeof reason, "%s", why[0] ? why : code != 200 ? "the server refused" : "it could not be saved");
        snprintf(why, whylen, "the download failed: %s", reason);
        return false;
    }
    if (!signature_good(dir, file, why, whylen)) return false;
    if (!is_version(file, q->version)) {
        snprintf(why, whylen, "the download is not i3-mouse %s; nothing was installed", q->version);
        return false;
    }
    answer *a = calloc(1, sizeof *a);
    if (a) {
        a->kind = INSTALLING;
        give(a);
    }
    /* A program that runs can't be overwritten, only renamed. The new one is
     * complete next to it before the old one makes room. */
    GetModuleFileNameW(NULL, me, PATH_LEN - 8);
    swprintf(old, PATH_LEN, L"%ls.old", me);
    swprintf(fresh, PATH_LEN, L"%ls.new", me);
    snprintf(why, whylen, "Windows didn't let i3-mouse replace %s", install_program());
    if (!CopyFileW(file, fresh, FALSE)) return false;
    DeleteFileW(old);
    if (!MoveFileExW(me, old, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(fresh);
        return false;
    }
    if (!MoveFileExW(fresh, me, 0)) {
        MoveFileExW(old, me, 0);        /* back to how it was */
        return false;
    }
    DeleteFileW(file);
    DeleteFileW(sig);
    swprintf(sig, PATH_LEN, L"%ls\\allowed_signers", dir);
    DeleteFileW(sig);
    RemoveDirectoryW(dir);
    why[0] = 0;
    return true;
}

static DWORD WINAPI install_thread(void *data)
{
    request *q = data;
    answer *a = calloc(1, sizeof *a);
    if (a) {
        a->kind = INSTALLED;
        a->ok = update_program(q, a->why, sizeof a->why);
        give(a);
    }
    free(q);
    return 0;
}

static bool on_thread(LPTHREAD_START_ROUTINE fn, void *arg)
{
    HANDLE t = arg ? CreateThread(NULL, 0, fn, arg, 0, NULL) : NULL;
    if (t) CloseHandle(t);
    return t != NULL;
}

/* ------------------------------------------------------------------ on the UI's thread */

/* A failed check of a version already found keeps offering it. */
static void check_failed(const char *why)
{
    if (!version[0]) {
        fail(UPDATER_CHECK_FAILED, why);
        return;
    }
    ui_log("i3-mouse: update check: %s\n", why);
    install_when_known = false;
    set_state(UPDATER_AVAILABLE);
}

static void checked(const answer *a)
{
    char why[64];
    if (!a->ok) {
        check_failed(a->why);
        return;
    }
    model_prefs p = *model_preferences();
    p.last_update_check = time(NULL);
    model_save_preferences(&p);
    if (a->code == 403 || a->code == 429) {
        check_failed("GitHub allows only so many checks an hour; try again later");
    } else if (a->code == 404) {
        check_failed("no release was found");
    } else if (a->code != 200) {
        snprintf(why, sizeof why, "the server answered %d", a->code);
        check_failed(why);
    } else if (!update_parse(a->body, &latest)) {
        check_failed("the answer was not a release");
    } else if (update_compare(latest.version, app_version()) > 0) {
        snprintf(version, sizeof version, "%s", latest.version);
        by_hand = false;
        ui_log("i3-mouse: version %s is available\n", version);
        set_state(UPDATER_AVAILABLE);
        if (install_when_known) updater_install();
    } else {
        version[0] = 0;
        set_state(UPDATER_CURRENT);
    }
    install_when_known = false;
}

void updater_answer(void *data)
{
    answer *a = data;
    if (a->kind == CHECKED) {
        checked(a);
    } else if (a->kind == INSTALLING) {
        set_state(UPDATER_INSTALLING);
    } else if (!a->ok) {
        fail(UPDATER_FAILED, a->why);
    } else {
        ui_log("i3-mouse: installed %s; restarting\n", version);
        if (!install_restart(NULL, false)) fail(UPDATER_FAILED, "installed, but i3-mouse could not restart itself: start it again");
    }
    free(a->body);
    free(a);
}

void updater_check(void)
{
    if (updater_busy()) return;
    last_check = GetTickCount64();
    set_state(UPDATER_CHECKING);
    answer *a = calloc(1, sizeof *a);
    if (!on_thread(check_thread, a)) {
        free(a);
        check_failed("out of memory");
    }
}

void updater_install(void)
{
    char name[64];
    if (updater_busy() || !version[0]) return;
    snprintf(name, sizeof name, "i3-mouse-%s-x64.exe", version);
    const update_asset *program = update_asset_named(&latest, name);
    snprintf(name, sizeof name, "i3-mouse-%s-x64.exe.sig", version);
    const update_asset *signature = update_asset_named(&latest, name);
    if (!program || !signature || by_hand) {
        /* only web pages: never let a release document start something else */
        if (!strncmp(latest.page, "https://", 8)) ui_open(latest.page, NULL);
        if (!by_hand) fail(UPDATER_FAILED, "this release has no signed program for Windows; its page has what there is");
        by_hand = true;
        return;
    }
    request *q = calloc(1, sizeof *q);
    if (!q) return;
    snprintf(q->program, sizeof q->program, "%s", program->url);
    snprintf(q->signature, sizeof q->signature, "%s", signature->url);
    snprintf(q->version, sizeof q->version, "%s", version);
    set_state(UPDATER_DOWNLOADING);
    if (!on_thread(install_thread, q)) {
        free(q);
        fail(UPDATER_FAILED, "out of memory");
    }
}

void updater_update_now(void)
{
    if (state == UPDATER_AVAILABLE || state == UPDATER_FAILED) {
        updater_install();
    } else {
        install_when_known = true;
        updater_check();
    }
}

static void due(void)
{
    bool stale = !last_check || GetTickCount64() - last_check >= CHECK_EVERY_SECONDS * 1000ULL;
    if (model_preferences()->check_updates && !updater_busy() && stale) updater_check();
    ui_later(due, DUE_EVERY_MS);
}

void updater_start(void)
{
    /* what an update left behind, now that the old program is gone */
    wchar_t old[PATH_LEN];
    if (GetModuleFileNameW(NULL, old, PATH_LEN - 8)) {
        wcscat(old, L".old");
        DeleteFileW(old);
    }
    ui_later(due, FIRST_CHECK_MS);
}

const char *updater_status_line(void)
{
    static char line[600];
    switch (state) {
    case UPDATER_IDLE: {
        time_t last = (time_t)model_preferences()->last_update_check;
        struct tm *t = last ? localtime(&last) : NULL;
        if (!t) return "Not checked yet.";
        SYSTEMTIME st = {.wYear = (WORD)(t->tm_year + 1900), .wMonth = (WORD)(t->tm_mon + 1), .wDay = (WORD)t->tm_mday,
                         .wHour = (WORD)t->tm_hour, .wMinute = (WORD)t->tm_min};
        wchar_t day[64] = L"", hour[32] = L"";
        GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &st, NULL, day, 64, NULL);
        GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, NULL, hour, 32);
        snprintf(line, sizeof line, "Last checked %ls, %ls.", day, hour);
        return line;
    }
    case UPDATER_CHECKING: return "Checking for updates…";
    case UPDATER_CURRENT: return "i3-mouse is up to date.";
    case UPDATER_AVAILABLE: snprintf(line, sizeof line, "Version %s is available.", version); return line;
    case UPDATER_DOWNLOADING: snprintf(line, sizeof line, "Downloading %s…", version); return line;
    case UPDATER_INSTALLING: snprintf(line, sizeof line, "Installing %s…", version); return line;
    case UPDATER_CHECK_FAILED: snprintf(line, sizeof line, "Couldn't check for updates: %s.", error); return line;
    case UPDATER_FAILED: snprintf(line, sizeof line, "Update failed: %s.", error); return line;
    }
    return "";
}
