/* i3-mouse is one file that runs from anywhere. Installing copies it to
 * %LOCALAPPDATA%\Programs\i3-mouse, where programs of one user go, and adds a
 * Start menu entry, the i3-mouse command for new terminals, and an entry in
 * Windows' list of installed apps. No administrator rights; --uninstall takes
 * all of it away again and leaves the config. */
#include "ui.h"

#include <commctrl.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../update.h"

#define PATH_LEN      1024
#define UNINSTALL_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\i3-mouse"

/* ------------------------------------------------------------------ places */

static wchar_t *program(wchar_t *out)
{
    if (!GetModuleFileNameW(NULL, out, PATH_LEN)) out[0] = 0;
    return out;
}

const char *install_program(void)
{
    static char path[PATH_LEN * 3];
    wchar_t w[PATH_LEN];
    WideCharToMultiByte(CP_UTF8, 0, program(w), -1, path, sizeof path, NULL, NULL);
    return path;
}

/* A known folder with something under it. */
static wchar_t *under(const KNOWNFOLDERID *folder, const wchar_t *rest, wchar_t *out)
{
    PWSTR base = NULL;
    out[0] = 0;
    if (SUCCEEDED(SHGetKnownFolderPath(folder, KF_FLAG_CREATE, NULL, &base))) swprintf(out, PATH_LEN, L"%ls%ls", base, rest);
    CoTaskMemFree(base);
    return out;
}

static wchar_t *home(const wchar_t *rest, wchar_t *out)
{
    wchar_t r[128];
    swprintf(r, 128, L"\\i3-mouse%ls", rest);
    return under(&FOLDERID_UserProgramFiles, r, out);
}

static wchar_t *start_menu_entry(wchar_t *out) { return under(&FOLDERID_Programs, L"\\i3-mouse.lnk", out); }

bool install_done(void)
{
    wchar_t here[PATH_LEN], there[PATH_LEN];
    return !lstrcmpiW(program(here), home(L"\\i3-mouse.exe", there));
}

/* ------------------------------------------------------------------ files */

static bool write_file(const wchar_t *path, const void *data, DWORD len)
{
    DWORD put = 0;
    HANDLE h = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    bool ok = WriteFile(h, data, len, &put, NULL) && put == len;
    CloseHandle(h);
    return ok;
}

static bool copy_program(const wchar_t *to)
{
    wchar_t from[PATH_LEN], fresh[PATH_LEN], old[PATH_LEN];
    HANDLE h = CreateFileW(program(from), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD size = GetFileSize(h, NULL), got = 0;
    void *data = malloc(size ? size : 1);
    bool ok = data && ReadFile(h, data, size, &got, NULL) && got == size;
    CloseHandle(h);
    swprintf(fresh, PATH_LEN, L"%ls.new", to);
    swprintf(old, PATH_LEN, L"%ls.old", to);
    ok = ok && write_file(fresh, data, size);
    free(data);
    if (!ok) return false;
    /* a program that still runs can't be overwritten, but it can be renamed */
    DeleteFileW(old);
    if (MoveFileExW(fresh, to, MOVEFILE_REPLACE_EXISTING)) return true;
    return MoveFileExW(to, old, 0) && MoveFileExW(fresh, to, 0);
}

static bool make_shortcut(const wchar_t *target)
{
    wchar_t link[PATH_LEN];
    IShellLinkW *s = NULL;
    IPersistFile *f = NULL;
    HRESULT r = CoCreateInstance(&CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, &IID_IShellLinkW, (void **)&s);
    if (FAILED(r)) return false;
    s->lpVtbl->SetPath(s, target);
    s->lpVtbl->SetDescription(s, L"Move the pointer, click and scroll from the keyboard");
    r = s->lpVtbl->QueryInterface(s, &IID_IPersistFile, (void **)&f);
    if (SUCCEEDED(r)) {
        r = f->lpVtbl->Save(f, start_menu_entry(link), TRUE);
        f->lpVtbl->Release(f);
    }
    s->lpVtbl->Release(s);
    return SUCCEEDED(r);
}

/* ------------------------------------------------------------------ the registry */

static void set_text(HKEY key, const wchar_t *sub, const wchar_t *name, const wchar_t *value)
{
    RegSetKeyValueW(key, sub, name, REG_SZ, value, (DWORD)((wcslen(value) + 1) * sizeof *value));
}

static void set_number(HKEY key, const wchar_t *sub, const wchar_t *name, DWORD value)
{
    RegSetKeyValueW(key, sub, name, REG_DWORD, &value, sizeof value);
}

/* Where `dir` stands in a list of folders, or NULL. */
static wchar_t *entry_in(wchar_t *list, const wchar_t *dir)
{
    size_t len = wcslen(dir);
    for (wchar_t *s = list; *s;) {
        size_t n = wcscspn(s, L";");
        if (n == len && !_wcsnicmp(s, dir, n)) return s;
        s += n + (s[n] == L';');
    }
    return NULL;
}

/* Puts `dir` at the end of the user's Path, or takes it out again, and leaves
 * every other character of it alone: a list that ended in ";" does so again
 * afterwards. New terminals see the change. */
static void in_path(const wchar_t *dir, bool wanted)
{
    static const DWORD TEXT = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
    DWORD type = REG_EXPAND_SZ, size = 0;
    LSTATUS r = RegGetValueW(HKEY_CURRENT_USER, L"Environment", L"Path", TEXT, &type, NULL, &size);
    if (r && r != ERROR_FILE_NOT_FOUND) return;     /* there, but not text: not ours to touch */
    size_t len = wcslen(dir);
    size += 16;                                     /* the size asked for may be a little short */
    wchar_t *list = calloc(size / sizeof *list + len + 4, sizeof *list);
    if (!list || (!r && RegGetValueW(HKEY_CURRENT_USER, L"Environment", L"Path", TEXT, &type, list, &size))) {
        free(list);
        return;
    }
    wchar_t *at = entry_in(list, dir);
    if ((at != NULL) == wanted) {
        free(list);
        return;
    }
    if (wanted) {
        size_t n = wcslen(list);
        bool closed = n && list[n - 1] == L';';
        if (n && !closed) wcscat(list, L";");
        wcscat(list, dir);
        if (closed) wcscat(list, L";");
    } else {
        wchar_t *end = at + len;
        if (*end) end++;                            /* with the ";" behind it, or the one before */
        else if (at > list) at--;
        memmove(at, end, (wcslen(end) + 1) * sizeof *end);
    }
    if (!RegSetKeyValueW(HKEY_CURRENT_USER, L"Environment", L"Path", type, list, (DWORD)((wcslen(list) + 1) * sizeof *list)))
        SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"Environment", SMTO_ABORTIFHUNG, 1000, NULL);
    free(list);
}

/* ------------------------------------------------------------------ install */

static const char *place_everything(wchar_t *target)
{
    wchar_t dir[PATH_LEN], bin[PATH_LEN], file[PATH_LEN], line[PATH_LEN + 32], version[32];
    static const char COMMAND[] = "@\"%~dp0..\\i3-mouse.exe\" %*\r\n";
    CreateDirectoryW(home(L"", dir), NULL);
    CreateDirectoryW(home(L"\\bin", bin), NULL);
    home(L"\\i3-mouse.exe", target);
    if (!copy_program(target)) return "Windows didn't let i3-mouse copy itself to your Programs folder";
    /* a terminal doesn't wait for a program without a console, but it does for a
     * script; in a folder of its own, since .exe is found before .cmd */
    write_file(home(L"\\bin\\i3-mouse.cmd", file), COMMAND, sizeof COMMAND - 1);
    in_path(bin, true);
    make_shortcut(target);

    swprintf(line, PATH_LEN + 32, L"\"%ls\" --uninstall", target);
    set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"DisplayName", L"i3-mouse");
    set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"DisplayVersion", view_wide(app_version(), version, 32));
    set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"DisplayIcon", target);
    set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"Publisher", L"i3-mouse");
    set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"InstallLocation", dir);
    set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"UninstallString", line);
    set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"QuietUninstallString", line);
    set_number(HKEY_CURRENT_USER, UNINSTALL_KEY, L"NoModify", 1);
    set_number(HKEY_CURRENT_USER, UNINSTALL_KEY, L"NoRepair", 1);

    if (model_open_at_login()) {        /* it names the program: the new one from now on */
        swprintf(line, PATH_LEN + 32, L"\"%ls\"", target);
        set_text(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", L"i3-mouse", line);
    }
    return NULL;
}

bool install_restart(const char *path, bool admin)
{
    wchar_t file[PATH_LEN], arguments[64];
    if (path) view_wide(path, file, PATH_LEN);
    else program(file);
    swprintf(arguments, 64, L"--after %lu", GetCurrentProcessId());
    SHELLEXECUTEINFOW e = {.cbSize = sizeof e, .fMask = SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI, .hwnd = GetActiveWindow(),
                           .lpVerb = admin ? L"runas" : NULL, .lpFile = file, .lpParameters = arguments,
                           .nShow = SW_SHOWNORMAL};
    if (!ShellExecuteExW(&e)) {
        ui_log("i3-mouse: could not start %s (error %lu)\n", path ? path : "itself", GetLastError());
        return false;
    }
    app_quit();
    return true;
}

void ui_wait_for(const char *pid)
{
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, (DWORD)strtoul(pid, NULL, 10));
    if (!p) return;                     /* gone already */
    WaitForSingleObject(p, 10000);
    CloseHandle(p);
}

const char *install_now(bool start)
{
    wchar_t target[PATH_LEN];
    char path[PATH_LEN * 3];
    const char *no = place_everything(target);
    if (no || !start) return no;
    WideCharToMultiByte(CP_UTF8, 0, target, -1, path, sizeof path, NULL, NULL);
    return install_restart(path, false) ? NULL : "Installed. Open i3-mouse from the Start menu";
}

void install_version_of(const wchar_t *path, char *out, size_t len)
{
    DWORD zero, n = GetFileVersionInfoSizeW(path, &zero);
    void *data = n ? malloc(n) : NULL;
    VS_FIXEDFILEINFO *v = NULL;
    UINT size;
    out[0] = 0;
    if (data && GetFileVersionInfoW(path, 0, n, data) && VerQueryValueW(data, L"\\", (void **)&v, &size) && v)
        snprintf(out, len, "%u.%u.%u", (unsigned)(v->dwFileVersionMS >> 16), (unsigned)(v->dwFileVersionMS & 0xffff),
                 (unsigned)(v->dwFileVersionLS >> 16));
    free(data);
}

void install_refresh(void)
{
    wchar_t version[32];
    if (install_done())
        set_text(HKEY_CURRENT_USER, UNINSTALL_KEY, L"DisplayVersion", view_wide(app_version(), version, 32));
}

/* ------------------------------------------------------------------ from the command line, or by a second copy */

/* Asks the copy that runs to quit and waits until it has. False when one still runs. */
static bool stop_running_copy(void)
{
    int r = ui_remote("quit", NULL);
    for (int i = 0; r != 2 && i < 50; i++) {
        if (!FindWindowW(L"" APP_ID, NULL)) {
            Sleep(300);                 /* the window goes before the program does */
            return true;
        }
        Sleep(100);
    }
    return false;
}

bool install_replaces(bool *go_on)
{
    wchar_t theirs[PATH_LEN] = L"", target[PATH_LEN], text[300];
    char version[64];
    DWORD pid = 0, n = PATH_LEN;
    HWND w = FindWindowW(L"" APP_ID, NULL);
    if (w) GetWindowThreadProcessId(w, &pid);
    HANDLE p = pid ? OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid) : NULL;
    if (p) {
        QueryFullProcessImageNameW(p, 0, theirs, &n);
        CloseHandle(p);
    }
    install_version_of(theirs, version, sizeof version);
    if (!version[0] || update_compare(app_version(), version) <= 0) return false;

    bool installed = !lstrcmpiW(theirs, home(L"\\i3-mouse.exe", target));
    static const TASKDIALOG_BUTTON YES = {100, L"Update"};
    swprintf(text, 300, L"i3-mouse %hs runs on this PC now. This is %hs. Your settings stay as they are.", version, app_version());
    TASKDIALOGCONFIG d = {.cbSize = sizeof d, .dwCommonButtons = TDCBF_CANCEL_BUTTON,
                          .dwFlags = TDF_ALLOW_DIALOG_CANCELLATION, .pszWindowTitle = L"i3-mouse",
                          .pszMainInstruction = L"Update i3-mouse?", .pszContent = text, .cButtons = 1, .pButtons = &YES,
                          .nDefaultButton = 100};
    int picked = 0;
    if (FAILED(TaskDialogIndirect(&d, &picked, NULL, NULL)) || picked != 100 || !stop_running_copy()) return false;
    *go_on = !installed || place_everything(target) != NULL;
    if (!*go_on) ShellExecuteW(NULL, NULL, target, NULL, NULL, SW_SHOWNORMAL);
    return true;
}

int ui_install(void)
{
    wchar_t target[PATH_LEN];
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (install_done()) {
        printf("i3-mouse runs from %s already.\n", install_program());
        return 0;
    }
    if (!stop_running_copy()) {
        fprintf(stderr, "i3-mouse: the copy that runs didn't quit; quit it from its tray menu first\n");
        return 1;
    }
    const char *no = place_everything(target);
    if (no) {
        fprintf(stderr, "i3-mouse: %s\n", no);
        return 1;
    }
    printf("Installed %ls\nOpen i3-mouse from the Start menu, or run i3-mouse in a new terminal.\n", target);
    fflush(stdout);
    ShellExecuteW(NULL, NULL, target, NULL, NULL, SW_SHOWNORMAL);
    return 0;
}

int ui_uninstall(void)
{
    wchar_t p[PATH_LEN], trash[PATH_LEN], temp[PATH_LEN];
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    if (!stop_running_copy()) {
        fprintf(stderr, "i3-mouse: the copy that runs didn't quit; quit it from its tray menu first\n");
        return 1;
    }
    DeleteFileW(start_menu_entry(p));
    model_set_open_at_login(false);
    in_path(home(L"\\bin", p), false);
    RegDeleteKeyW(HKEY_CURRENT_USER, UNINSTALL_KEY);
    DeleteFileW(home(L"\\bin\\i3-mouse.cmd", p));
    RemoveDirectoryW(home(L"\\bin", p));
    DeleteFileW(home(L"\\i3-mouse.exe.old", p));
    /* this may be the very program: it can't delete itself, but it can move out,
     * to the folder that Windows cleans up */
    if (!DeleteFileW(home(L"\\i3-mouse.exe", p)) && GetTempPathW(PATH_LEN, temp)) {
        swprintf(trash, PATH_LEN, L"%lsi3-mouse-removed-%lu.exe", temp, GetCurrentProcessId());
        MoveFileExW(p, trash, MOVEFILE_REPLACE_EXISTING);
    }
    static const wchar_t *const LOGS[] = {L"\\i3-mouse\\i3-mouse.log", L"\\i3-mouse\\i3-mouse.log.1", L"\\i3-mouse"};
    for (int i = 0; i < 3; i++)
        if (!DeleteFileW(under(&FOLDERID_LocalAppData, LOGS[i], trash))) RemoveDirectoryW(trash);
    bool gone = GetFileAttributesW(p) == INVALID_FILE_ATTRIBUTES;
    RemoveDirectoryW(home(L"", p));
    if (gone) printf("Removed i3-mouse. Your settings stay in %s.\n", store_path());
    else fprintf(stderr, "i3-mouse: could not remove %ls\n", p);
    return gone ? 0 : 1;
}
