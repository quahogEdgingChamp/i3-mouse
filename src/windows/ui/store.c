/* The config file as the settings store. Changes are collected for a moment (a
 * slider sends dozens), put into the text with config_edit, which keeps
 * comments and other lines, checked by parsing the result, and written whole.
 * The file is watched, so edits made elsewhere load by themselves. The twin of
 * src/linux/ui/store.c. */
#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define FLUSH_DELAY_MS  350
#define RELOAD_DELAY_MS 250     /* editors touch the file several times per save */
#define MAX_PENDING     32
#define PATH_LEN        1024

typedef struct { char key[64]; char *values[MAX_EXCLUDES]; int n; } pending_edit;

static pending_edit pending[MAX_PENDING];
static int npending;

typedef struct { char *data; size_t len; } bytes;
static bytes last_seen;         /* the file as we last read or wrote it, to know our own writes */

static wchar_t *wide_path(const char *path, wchar_t *buf)
{
    if (!MultiByteToWideChar(CP_UTF8, 0, path, -1, buf, PATH_LEN)) buf[0] = 0;
    return buf;
}

const char *store_path(void)
{
    static char path[PATH_LEN];
    const char *env = getenv("I3MOUSE_CONFIG"), *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (!home) home = getenv("USERPROFILE");
    if (app_config_path()[0]) snprintf(path, sizeof path, "%s", app_config_path());
    else if (env && env[0]) snprintf(path, sizeof path, "%s", env);
    else if (xdg && xdg[0]) snprintf(path, sizeof path, "%s\\i3-mouse\\config", xdg);
    else snprintf(path, sizeof path, "%s\\.config\\i3-mouse\\config", home ? home : ".");
    for (char *p = path; *p; p++)
        if (*p == '/') *p = '\\';       /* for the shell, and to read well */
    return path;
}

/* The file itself, when the config is a link into a dotfiles folder: replacing
 * the link would cut it off from there. */
static wchar_t *real_path(wchar_t *buf)
{
    wchar_t path[PATH_LEN], full[PATH_LEN];
    wide_path(store_path(), path);
    lstrcpynW(buf, path, PATH_LEN);
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                           FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return buf;
    DWORD n = GetFinalPathNameByHandleW(h, full, PATH_LEN, FILE_NAME_NORMALIZED);
    CloseHandle(h);
    if (n && n < PATH_LEN) lstrcpynW(buf, !wcsncmp(full, L"\\\\?\\", 4) && full[5] == L':' ? full + 4 : full, PATH_LEN);
    return buf;
}

bool store_exists(void)
{
    wchar_t w[PATH_LEN];
    DWORD a = GetFileAttributesW(wide_path(store_path(), w));
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

/* The file's bytes; data is NULL when it can't be read. */
static bytes read_bytes(void)
{
    wchar_t w[PATH_LEN];
    bytes b = {NULL, 0};
    HANDLE h = CreateFileW(wide_path(store_path(), w), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                           NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return b;
    DWORD size = GetFileSize(h, NULL), got = 0;
    if (size < 4 * 1024 * 1024 && (b.data = malloc((size_t)size + 1)) && ReadFile(h, b.data, size, &got, NULL)) {
        b.len = got;
        b.data[got] = 0;
    } else {
        free(b.data);
        b.data = NULL;
    }
    CloseHandle(h);
    return b;
}

/* The config as text, malloc'd, or NULL with the reason in why. */
static char *read_text(const char **why)
{
    if (!store_exists()) return _strdup(config_default_text());
    bytes b = read_bytes();
    *why = "the config file can't be read";
    if (!b.data) return NULL;
    char *text = config_decode(b.data, b.len);
    free(b.data);
    if (!text) return NULL;
    if (text[0] && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, NULL, 0)) {
        *why = "the config file is not UTF-8 text. Edit it by hand, or save it as UTF-8";
        free(text);
        return NULL;
    }
    return text;
}

bool store_get(const char *key, char *out, int len)
{
    const char *why = "";
    char *text = read_text(&why);
    bool found = config_get(text ? text : config_default_text(), key, out, len);
    free(text);
    return found;
}

/* Up to three decimals, trailing zeros dropped, never an exponent. */
void store_format_number(double d, char *out, size_t len)
{
    snprintf(out, len, d == round(d) ? "%.0f" : "%.3f", d);
    if (strchr(out, '.')) {
        char *end = out + strlen(out) - 1;
        while (*end == '0') *end-- = 0;
        if (*end == '.') *end = 0;
    }
    if (!strcmp(out, "-0")) snprintf(out, len, "0");
}

/* ------------------------------------------------------------------ writing */

static void clear_edit(pending_edit *e)
{
    for (int i = 0; i < e->n; i++) free(e->values[i]);
    e->n = 0;
}

static void drop_pending(void)
{
    for (int i = 0; i < npending; i++) clear_edit(&pending[i]);
    npending = 0;
}

static void flush_later(void) { store_flush(); }

void store_set(const char *key, const char *const *values, int n, bool now)
{
    int at = 0;
    while (at < npending && strcmp(pending[at].key, key)) at++;
    if (at == MAX_PENDING) {
        store_flush();
        at = 0;
    }
    if (at == npending) npending++;
    pending_edit *e = &pending[at];
    clear_edit(e);
    snprintf(e->key, sizeof e->key, "%s", key);
    for (int i = 0; i < n && i < MAX_EXCLUDES; i++) e->values[e->n++] = _strdup(values[i]);
    ui_later(flush_later, now ? 0 : FLUSH_DELAY_MS);
}

bool store_has_pending(void) { return npending > 0; }

static void make_folders(wchar_t *path)
{
    for (wchar_t *p = path; *p; p++) {
        if (*p != L'\\' || p == path || p[-1] == L':') continue;
        *p = 0;
        CreateDirectoryW(path, NULL);
        *p = L'\\';
    }
}

/* Into a new file next to it, which then takes its place: a crash or a full disk
 * can't leave half a config. ReplaceFile keeps the old file's permissions. */
static bool write_text(const char *text, DWORD *error)
{
    wchar_t path[PATH_LEN], temp[PATH_LEN + 8];
    size_t len = strlen(text);
    DWORD put = 0;
    make_folders(real_path(path));
    swprintf(temp, PATH_LEN + 8, L"%ls.new", path);
    HANDLE h = CreateFileW(temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    bool ok = h != INVALID_HANDLE_VALUE;
    if (ok) {
        ok = WriteFile(h, text, (DWORD)len, &put, NULL) && put == len && FlushFileBuffers(h);
        *error = GetLastError();
        CloseHandle(h);
    } else {
        *error = GetLastError();
    }
    if (ok) {
        ok = ReplaceFileW(path, temp, NULL, REPLACEFILE_IGNORE_MERGE_ERRORS, NULL, NULL) ||
             MoveFileExW(temp, path, MOVEFILE_REPLACE_EXISTING);
        *error = GetLastError();
    }
    if (!ok) {
        DeleteFileW(temp);
        return false;
    }
    free(last_seen.data);
    last_seen = (bytes){_strdup(text), len};
    return true;
}

/* The change is not in the file: say why, and show the values that are. */
static void refused(const char *message)
{
    ui_log("i3-mouse: %s\n", message);
    model_set_write_error(message);
    model_refresh();
}

static bool write_or_report(const char *text)
{
    DWORD error = 0;
    char msg[PATH_LEN + 300];
    wchar_t w[256] = L"";
    char why[300];
    if (write_text(text, &error)) {
        model_set_write_error("");
        store_watch();
        return true;
    }
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, error, 0, w, 256, NULL);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, why, sizeof why, NULL, NULL);
    why[strcspn(why, "\r\n")] = 0;
    snprintf(msg, sizeof msg, "Could not write %s: %s", store_path(), why);
    refused(msg);
    return false;
}

bool store_flush(void)
{
    static config parsed;               /* large: not on the stack */
    ui_cancel(flush_later);
    if (!npending) return true;
    const char *why = "";
    char msg[400], err[256];
    char *text = read_text(&why);
    for (int i = 0; i < npending && text; i++) {
        char *out = config_edit(text, pending[i].key, (const char *const *)pending[i].values, pending[i].n);
        if (!out) continue;
        free(text);
        text = out;
    }
    drop_pending();
    if (!text) {
        snprintf(msg, sizeof msg, "Not saved: %s.", why);
        refused(msg);
        return false;
    }
    if (!config_parse(text, &parsed, err, sizeof err)) {
        snprintf(msg, sizeof msg, "Not saved: %s", err);
        refused(msg);
        free(text);
        return false;
    }
    bool ok = write_or_report(text);
    free(text);
    if (ok) app_reload();
    return ok;
}

void store_ensure_file(void)
{
    if (!store_exists() && write_or_report(config_default_text())) app_reload();
}

bool store_reset(void)
{
    drop_pending();
    if (store_exists()) {
        /* the old settings go to config.bak first; without that copy, nothing is overwritten */
        wchar_t path[PATH_LEN], bak[PATH_LEN + 8];
        swprintf(bak, PATH_LEN + 8, L"%ls.bak", real_path(path));
        if (!CopyFileW(path, bak, FALSE)) {
            refused("Not reset: could not keep the old settings in config.bak");
            return false;
        }
    }
    if (!write_or_report(config_default_text())) return false;
    app_reload();
    return true;
}

/* ------------------------------------------------------------------ watching */

static HANDLE watch = INVALID_HANDLE_VALUE, waiting;
static wchar_t watched[PATH_LEN];

/* On a thread of the system's pool: the rest happens on ours. */
static void CALLBACK noticed(void *data, BOOLEAN timed_out)
{
    (void)data; (void)timed_out;
    PostMessageW(ui_window(), UI_WM_FILE, 0, 0);
}

static void arm(void)
{
    if (waiting) UnregisterWait(waiting);
    waiting = NULL;
    if (watch != INVALID_HANDLE_VALUE)
        RegisterWaitForSingleObject(&waiting, watch, noticed, NULL, INFINITE, WT_EXECUTEONLYONCE);
}

/* Watches the config's folder, or while there is none, the nearest one above
 * it, so that a folder made later is noticed too. */
void store_watch(void)
{
    wchar_t dir[PATH_LEN];
    real_path(dir);
    if (!last_seen.data) last_seen = read_bytes();
    for (;;) {
        wchar_t *slash = wcsrchr(dir, L'\\');
        if (!slash) return;
        *slash = 0;
        DWORD a = GetFileAttributesW(dir);
        if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY)) break;
    }
    if (watch != INVALID_HANDLE_VALUE && !lstrcmpiW(dir, watched)) return;
    if (waiting) UnregisterWait(waiting);
    waiting = NULL;
    if (watch != INVALID_HANDLE_VALUE) FindCloseChangeNotification(watch);
    lstrcpynW(watched, dir, PATH_LEN);
    watch = FindFirstChangeNotificationW(dir, FALSE, FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                                         FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);
    arm();
}

static void reload_later(void)
{
    store_watch();                      /* the folder may have appeared */
    bytes now = read_bytes();
    bool same = (!now.data && !last_seen.data) ||
                (now.data && last_seen.data && now.len == last_seen.len && !memcmp(now.data, last_seen.data, now.len));
    if (same) {                         /* our own write, or another file in the folder */
        free(now.data);
        return;
    }
    free(last_seen.data);
    last_seen = now;
    app_reload();
}

void store_file_changed(void)
{
    if (watch != INVALID_HANDLE_VALUE) FindNextChangeNotification(watch);
    arm();
    ui_later(reload_later, RELOAD_DELAY_MS);
}
