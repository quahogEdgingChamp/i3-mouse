/* Updates on Linux: see updater.h. The network goes through curl (it is on
 * every Fedora, and GLib has no HTTP client), so no library is added; GitHub
 * wants a User-Agent and allows 60 unauthenticated requests an hour. An RPM
 * is installed as root, so it must carry a signature by the release key; a
 * git clone is trusted as much as its own remote, as with a pull by hand. */
#include <glib/gstdio.h>
#include <gtk/gtk.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <sys/utsname.h>
#include <unistd.h>

#include "../../update.h"
#include "../../version.h"
#include "../app.h"
#include "model.h"
#include "updater.h"

#define FIRST_CHECK_SECONDS 60          /* after the start, so the desktop can settle */
#define CHECK_EVERY_SECONDS (24 * 3600)
#define DUE_EVERY_SECONDS   3600        /* a sleeping machine stretches long timers: look often */

/* The release RPMs are signed with `ssh-keygen -Y sign` (make rpm, with
 * ~/.ssh/i3-mouse-release on the machine that makes releases); this is the
 * public half. A new key means one release people install by hand. */
#define RELEASE_SIGNER    "i3-mouse-release"
#define RELEASE_NAMESPACE "i3-mouse-update"
#define RELEASE_KEY       "ssh-ed25519 AAAAC3NzaC1lZDI1NTE5AAAAIG+hZnNEYYHIs0U4mheAgR8C4OryzmzzmzhcV19DkJyQ"

static updater_status U;
static update_release latest;           /* the release the last check read */
static bool install_when_known;         /* i3-mouse --update: install once the check finds one */
static gint64 last_check_started;       /* monotonic µs */
static char *work_dir;                  /* the download of an RPM update */
static char rpm_path[768];              /* short enough for U.command to hold the command */

const updater_status *updater(void) { return &U; }

bool updater_busy(void)
{
    return U.state == UPDATER_CHECKING || U.state == UPDATER_DOWNLOADING || U.state == UPDATER_INSTALLING;
}

bool updater_auto(void) { return model()->prefs.check_updates; }
void updater_set_auto(bool on) { model_set_check_updates(on); }

static void set_state(updater_state s)
{
    U.state = s;
    if (s != UPDATER_CHECK_FAILED && s != UPDATER_FAILED) U.error[0] = 0;
    model_changed();
}

static void G_GNUC_PRINTF(2, 3) fail(updater_state s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(U.error, sizeof U.error, fmt, ap);
    va_end(ap);
    fprintf(stderr, "i3-mouse: %s: %s\n", s == UPDATER_CHECK_FAILED ? "update check" : "update", U.error);
    install_when_known = false;
    U.state = s;
    model_changed();
    if (s == UPDATER_FAILED) ui_show_settings(PANE_ABOUT);   /* someone asked for it: say why it didn't happen */
}

/* ---------------------------------------------------------------- commands */

typedef void (*ran_fn)(int status, const char *out, const char *err);
typedef struct { ran_fn fn; } ran_then;

/* Output as a string: GLib gives empty output as NULL data. */
static char *text_of(GBytes *b, const char *otherwise)
{
    gsize n = 0;
    const char *data = b ? g_bytes_get_data(b, &n) : NULL;
    return data ? g_strndup(data, n) : g_strdup(otherwise);
}

static void ran(GObject *source, GAsyncResult *res, gpointer data)
{
    GSubprocess *sp = G_SUBPROCESS(source);
    g_autofree ran_then *then = data;
    g_autoptr(GBytes) out = NULL, err = NULL;
    g_autoptr(GError) e = NULL;
    int status = -1;
    if (g_subprocess_communicate_finish(sp, res, &out, &err, &e) && g_subprocess_get_if_exited(sp))
        status = g_subprocess_get_exit_status(sp);
    g_autofree char *o = text_of(out, "");
    g_autofree char *x = text_of(err, e ? e->message : "");
    g_strstrip(x);
    then->fn(status, o, x);
    g_object_unref(sp);
}

/* Runs argv without a shell; stdin from a file when given. When it can't
 * start, why says so and fn is not called. */
static bool run(const char *const *argv, const char *stdin_path, ran_fn fn, char *why, size_t len)
{
    g_autoptr(GSubprocessLauncher) l =
        g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE);
    g_subprocess_launcher_setenv(l, "LC_ALL", "C", TRUE);   /* messages to read, in one language */
    if (stdin_path) g_subprocess_launcher_set_stdin_file_path(l, stdin_path);
    g_autoptr(GError) e = NULL;
    GSubprocess *sp = g_subprocess_launcher_spawnv(l, argv, &e);
    if (!sp) {
        bool missing = g_error_matches(e, G_SPAWN_ERROR, G_SPAWN_ERROR_NOENT);
        snprintf(why, len, missing ? "%s is not installed" : "%s did not start", argv[0]);
        return false;
    }
    ran_then *then = g_new(ran_then, 1);
    then->fn = fn;
    g_subprocess_communicate_async(sp, NULL, NULL, ran, then);
    return true;
}

/* "curl: (6) Could not resolve host: x" → "Could not resolve host: x" */
static const char *curl_reason(const char *err)
{
    const char *p = strstr(err, ") ");
    return g_str_has_prefix(err, "curl: (") && p ? p + 2 : err[0] ? err : "curl failed";
}

static const char *feed(const char **proto)
{
    const char *test = getenv("I3M_UPDATE_URL");
    *proto = test && test[0] ? "=http,https" : "=https";   /* tests serve a copy over plain http */
    return test && test[0] ? test : I3M_UPDATE_URL;
}

static const char *agent(void)
{
    static char a[64];
    snprintf(a, sizeof a, "i3-mouse/%s", app_version());
    return a;
}

/* ---------------------------------------------------------------- checking */

/* A failed check of a version already found keeps offering it. */
static void G_GNUC_PRINTF(1, 2) check_failed(const char *fmt, ...)
{
    char why[sizeof U.error];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(why, sizeof why, fmt, ap);
    va_end(ap);
    if (!U.version[0]) {
        fail(UPDATER_CHECK_FAILED, "%s", why);
        return;
    }
    fprintf(stderr, "i3-mouse: update check: %s\n", why);
    install_when_known = false;
    set_state(UPDATER_AVAILABLE);
}

static void checked(int status, const char *out, const char *err)
{
    if (status != 0) {
        check_failed("%s", curl_reason(err));
        return;
    }
    /* the body, then the status code on a line of its own (-w) */
    const char *nl = strrchr(out, '\n');
    int code = nl ? atoi(nl + 1) : 0;
    g_autofree char *body = g_strndup(out, nl ? (gsize)(nl - out) : strlen(out));
    model_set_last_update_check(g_get_real_time() / G_USEC_PER_SEC);
    if (code == 403 || code == 429) {
        check_failed("GitHub allows only so many checks an hour; try again later");
    } else if (code == 404) {
        check_failed("no release was found");
    } else if (code != 200) {
        check_failed("the server answered %d", code);
    } else if (!update_parse(body, &latest)) {
        check_failed("the answer was not a release");
    } else if (update_compare(latest.version, app_version()) > 0) {
        snprintf(U.version, sizeof U.version, "%s", latest.version);
        snprintf(U.page, sizeof U.page, "%s", latest.page);
        fprintf(stderr, "i3-mouse: version %s is available\n", U.version);
        set_state(UPDATER_AVAILABLE);
        if (install_when_known) updater_install();
    } else {
        U.version[0] = 0;
        set_state(UPDATER_CURRENT);
    }
    install_when_known = false;
}

void updater_check(void)
{
    if (updater_busy()) return;
    const char *proto, *url = feed(&proto);
    const char *argv[] = {"curl", "-sS", "-L", "--max-time", "20", "--proto", proto, "--proto-redir", proto,
                          "-H", "Accept: application/vnd.github+json", "-H", "X-GitHub-Api-Version: 2022-11-28",
                          "-A", agent(), "-w", "\n%{http_code}", "--url", url, NULL};
    char why[128];
    last_check_started = g_get_monotonic_time();
    set_state(UPDATER_CHECKING);
    if (!run(argv, NULL, checked, why, sizeof why)) check_failed("%s", why);
}

void updater_update_now(void)
{
    if (U.state == UPDATER_AVAILABLE || U.state == UPDATER_FAILED) {
        updater_install();
    } else {
        install_when_known = true;
        updater_check();
    }
}

/* ---------------------------------------------------------------- how this copy was installed */

static char *running_binary(void)
{
    char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe && g_str_has_suffix(exe, " (deleted)")) exe[strlen(exe) - strlen(" (deleted)")] = 0;
    return exe;
}

/* A copy built from a git clone knows where (the Makefile tells it); a copy
 * in /usr came from the package, if rpm says so. I3M_UPDATE_METHOD (source,
 * package or hand) decides instead, for tests. */
static updater_method detect(void)
{
    const char *test = getenv("I3M_UPDATE_METHOD");
    if (test && !strcmp(test, "package")) return UPDATER_BY_PACKAGE;
    if (test && !strcmp(test, "hand")) return UPDATER_BY_HAND;
    g_autofree char *exe = running_binary();
    if (!exe) return UPDATER_BY_HAND;
    bool system = g_str_has_prefix(exe, "/usr/");
#ifdef I3M_SOURCE_DIR
    g_autofree char *git = g_build_filename(I3M_SOURCE_DIR, ".git", NULL);
    g_autofree char *make = g_build_filename(I3M_SOURCE_DIR, "Makefile", NULL);
    if (!system && g_file_test(git, G_FILE_TEST_EXISTS) && g_file_test(make, G_FILE_TEST_IS_REGULAR))
        return UPDATER_BY_SOURCE;
#endif
    if (system) {
        const char *argv[] = {"rpm", "-qf", "--qf", "%{NAME}", exe, NULL};
        g_autofree char *out = NULL;
        int status = 0;
        if (g_spawn_sync(NULL, (char **)argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL,
                         &out, NULL, &status, NULL) &&
            g_spawn_check_wait_status(status, NULL) && !strcmp(out, "i3-mouse"))
            return UPDATER_BY_PACKAGE;
    }
    return UPDATER_BY_HAND;
}

/* ---------------------------------------------------------------- a git clone */

static char *update_log(void)
{
    g_autofree char *dir = g_build_filename(g_get_user_state_dir(), "i3-mouse", NULL);
    g_mkdir_with_parents(dir, 0700);
    return g_build_filename(dir, "update.log", NULL);
}

static void built(GObject *source, GAsyncResult *res, gpointer data)
{
    (void)data;
    GSubprocess *sp = G_SUBPROCESS(source);
    bool ok = g_subprocess_wait_check_finish(sp, res, NULL);
    g_object_unref(sp);
    g_autofree char *log = update_log();
    /* on success make install has quit this copy and started the new one */
    if (ok) set_state(UPDATER_CURRENT);
    else fail(UPDATER_FAILED, "pulling or building failed; the details are in %s", log);
}

#ifdef I3M_SOURCE_DIR
static void install_source(void)
{
    const char *src = I3M_SOURCE_DIR;
    const char *status_argv[] = {"git", "-C", src, "status", "--porcelain", "--untracked-files=no", NULL};
    g_autofree char *changes = NULL;
    int status = 0;
    if (!g_spawn_sync(NULL, (char **)status_argv, NULL, G_SPAWN_SEARCH_PATH | G_SPAWN_STDERR_TO_DEV_NULL, NULL,
                      NULL, &changes, NULL, &status, NULL) ||
        !g_spawn_check_wait_status(status, NULL)) {
        fail(UPDATER_FAILED, "git can't read %s", src);
        return;
    }
    if (changes[0]) {
        fail(UPDATER_FAILED, "%s has changes that aren't committed; commit or stash them first", src);
        return;
    }
    /* one log for both steps; the folder goes in as an argument, never into the script */
    g_autofree char *log = update_log();
    g_autoptr(GSubprocessLauncher) l = g_subprocess_launcher_new(G_SUBPROCESS_FLAGS_STDERR_MERGE);
    g_subprocess_launcher_set_stdout_file_path(l, log);
    g_subprocess_launcher_setenv(l, "GIT_TERMINAL_PROMPT", "0", TRUE);
    const char *argv[] = {"sh", "-c", "git -C \"$1\" pull --ff-only && make -C \"$1\" install", "sh", src, NULL};
    g_autoptr(GError) e = NULL;
    GSubprocess *sp = g_subprocess_launcher_spawnv(l, argv, &e);
    if (!sp) {
        fail(UPDATER_FAILED, "%s", e->message);
        return;
    }
    fprintf(stderr, "i3-mouse: updating %s to %s; the build goes to %s\n", src, U.version, log);
    set_state(UPDATER_INSTALLING);
    g_subprocess_wait_check_async(sp, NULL, built, NULL);
}
#endif

/* ---------------------------------------------------------------- the RPM */

/* The new copy starts once this one is gone and has let go of its bus name. */
static void relaunch(void)
{
    g_autofree char *exe = running_binary();
    g_autofree char *pid = g_strdup_printf("%d", (int)getpid());
    const char *argv[] = {"setsid", "-f", "sh", "-c", "while kill -0 \"$1\" 2>/dev/null; do sleep 0.2; done; exec \"$2\"",
                          "sh", pid, exe, NULL};
    g_autoptr(GError) e = NULL;
    if (!exe || !g_spawn_async(NULL, (char **)argv, NULL,
                               G_SPAWN_SEARCH_PATH | G_SPAWN_STDOUT_TO_DEV_NULL | G_SPAWN_STDERR_TO_DEV_NULL, NULL,
                               NULL, NULL, &e)) {
        fail(UPDATER_FAILED, "installed, but i3-mouse could not restart itself: start it again");
        return;
    }
    app_quit();
}

static void drop_download(void)
{
    if (!work_dir) return;
    g_autoptr(GDir) d = g_dir_open(work_dir, 0, NULL);
    for (const char *n; d && (n = g_dir_read_name(d));) {
        g_autofree char *p = g_build_filename(work_dir, n, NULL);
        g_unlink(p);
    }
    g_rmdir(work_dir);
    g_clear_pointer(&work_dir, g_free);
}

static void installed(int status, const char *out, const char *err)
{
    (void)out;
    if (status == 0) {
        drop_download();
        fprintf(stderr, "i3-mouse: installed %s; restarting\n", U.version);
        relaunch();
        return;
    }
    if (status == 126) {
        drop_download();
        fail(UPDATER_FAILED, "the password prompt was closed; nothing was installed");
        return;
    }
    fprintf(stderr, "i3-mouse: pkexec dnf install: %s\n", err);
    snprintf(U.command, sizeof U.command, "sudo dnf install %s", rpm_path);
    if (status == 127)   /* no password prompt could be shown: no polkit agent runs */
        fail(UPDATER_FAILED, "it needs your password and no password prompt could be shown; "
                             "run the command below in a terminal");
    else
        fail(UPDATER_FAILED, "dnf could not install it (the log has why); "
                             "run the command below in a terminal to see more");
}

static void install_rpm(void)
{
    const char *argv[] = {"pkexec", "dnf", "install", "-y", rpm_path, NULL};
    char why[128];
    set_state(UPDATER_INSTALLING);
    if (!run(argv, NULL, installed, why, sizeof why)) {
        snprintf(U.command, sizeof U.command, "sudo dnf install %s", rpm_path);
        fail(UPDATER_FAILED, "%s; run the command below in a terminal", why);
    }
}

static void queried(int status, const char *out, const char *err)
{
    (void)err;
    g_autofree char *want = g_strdup_printf("i3-mouse %s", U.version);
    if (status != 0 || strcmp(out, want)) {
        drop_download();
        fail(UPDATER_FAILED, "the download is not i3-mouse %s; nothing was installed", U.version);
        return;
    }
    install_rpm();
}

static void verified(int status, const char *out, const char *err)
{
    (void)out;
    if (status != 0) {
        fprintf(stderr, "i3-mouse: ssh-keygen -Y verify: %s\n", err);
        drop_download();
        fail(UPDATER_FAILED, "the package's signature did not check out; nothing was installed");
        return;
    }
    const char *argv[] = {"rpm", "-qp", "--qf", "%{NAME} %{VERSION}", rpm_path, NULL};
    char why[128];
    if (!run(argv, NULL, queried, why, sizeof why)) {
        drop_download();
        fail(UPDATER_FAILED, "%s", why);
    }
}

static void downloaded(int status, const char *out, const char *err)
{
    (void)out;
    if (status != 0) {
        drop_download();
        fail(UPDATER_FAILED, "the download failed: %s", curl_reason(err));
        return;
    }
    g_autofree char *signers = g_build_filename(work_dir, "allowed_signers", NULL);
    g_autofree char *sig = g_strdup_printf("%s.sig", rpm_path);
    const char *line = RELEASE_SIGNER " namespaces=\"" RELEASE_NAMESPACE "\" " RELEASE_KEY "\n";
    char why[128] = "the signature could not be checked";
    const char *argv[] = {"ssh-keygen", "-Y", "verify", "-f", signers, "-I", RELEASE_SIGNER,
                          "-n", RELEASE_NAMESPACE, "-s", sig, NULL};
    if (!g_file_set_contents(signers, line, -1, NULL) || !run(argv, rpm_path, verified, why, sizeof why)) {
        drop_download();
        fail(UPDATER_FAILED, "%s", why);
    }
}

static bool plain_name(const char *name) { return name[0] && name[0] != '.' && !strchr(name, '/'); }

static void install_package(void)
{
    struct utsname u;
    uname(&u);
    g_autofree char *prefix = g_strdup_printf("i3-mouse-%s-", U.version);
    g_autofree char *suffix = g_strdup_printf(".%s.rpm", u.machine);
    const update_asset *rpm = NULL, *sig = NULL;
    for (int i = 0; i < latest.nassets; i++)
        if (g_str_has_prefix(latest.assets[i].name, prefix) && g_str_has_suffix(latest.assets[i].name, suffix))
            rpm = &latest.assets[i];
    if (rpm) {
        g_autofree char *signame = g_strdup_printf("%s.sig", rpm->name);
        sig = update_asset_named(&latest, signame);
    }
    if (!rpm || !sig || !plain_name(rpm->name)) {
        U.method = UPDATER_BY_HAND;   /* the button opens the release page from now on */
        fail(UPDATER_FAILED, "this release has no signed package for %s; it is on the release page", u.machine);
        return;
    }
    drop_download();
    g_autoptr(GError) e = NULL;
    work_dir = g_dir_make_tmp("i3-mouse-update-XXXXXX", &e);
    if (!work_dir) {
        fail(UPDATER_FAILED, "%s", e->message);
        return;
    }
    g_autofree char *path = g_build_filename(work_dir, rpm->name, NULL);
    g_autofree char *sig_path = g_strdup_printf("%s.sig", path);
    snprintf(rpm_path, sizeof rpm_path, "%s", path);
    const char *proto;
    feed(&proto);
    const char *argv[] = {"curl", "-fsSL", "--max-time", "600", "--proto", proto, "--proto-redir", proto,
                          "-A", agent(), "-o", rpm_path, "--url", rpm->url, "-o", sig_path, "--url", sig->url, NULL};
    char why[128];
    set_state(UPDATER_DOWNLOADING);
    if (!run(argv, NULL, downloaded, why, sizeof why)) {
        drop_download();
        fail(UPDATER_FAILED, "%s", why);
    }
}

/* ---------------------------------------------------------------- the rest */

static void launched(GObject *source, GAsyncResult *res, gpointer data)
{
    (void)data;
    g_autoptr(GError) e = NULL;
    if (!gtk_uri_launcher_launch_finish(GTK_URI_LAUNCHER(source), res, &e))
        fprintf(stderr, "i3-mouse: can't open %s: %s\n", U.page, e->message);
}

static void open_page(void)
{
    if (!U.page[0]) return;
    g_autoptr(GtkUriLauncher) l = gtk_uri_launcher_new(U.page);
    gtk_uri_launcher_launch(l, NULL, NULL, launched, NULL);
}

void updater_install(void)
{
    if (updater_busy() || !U.version[0]) return;
    U.command[0] = 0;
    switch (U.method) {
    case UPDATER_BY_HAND: open_page(); break;
    case UPDATER_BY_PACKAGE: install_package(); break;
    case UPDATER_BY_SOURCE:
#ifdef I3M_SOURCE_DIR
        install_source();
#endif
        break;
    }
}

static gboolean due(gpointer data)
{
    (void)data;
    gint64 since = g_get_monotonic_time() - last_check_started;
    bool stale = !last_check_started || since >= (gint64)CHECK_EVERY_SECONDS * G_USEC_PER_SEC;
    if (updater_auto() && !updater_busy() && stale) updater_check();
    return G_SOURCE_CONTINUE;
}

static gboolean first_check(gpointer data)
{
    due(data);
    g_timeout_add_seconds(DUE_EVERY_SECONDS, due, NULL);
    return G_SOURCE_REMOVE;
}

void updater_start(void)
{
    U.method = detect();
    g_timeout_add_seconds(FIRST_CHECK_SECONDS, first_check, NULL);
}

const char *updater_status_line(void)
{
    static char line[640];
    switch (U.state) {
    case UPDATER_IDLE: {
        int64_t last = model()->prefs.last_update_check;
        if (!last) return "Not checked yet.";
        g_autoptr(GDateTime) t = g_date_time_new_from_unix_local(last);
        g_autofree char *when = t ? g_date_time_format(t, "%-d %B %Y, %H:%M") : NULL;
        snprintf(line, sizeof line, "Last checked %s.", when ? when : "before");
        return line;
    }
    case UPDATER_CHECKING: return "Checking for updates…";
    case UPDATER_CURRENT: return "i3-mouse is up to date.";
    case UPDATER_AVAILABLE: snprintf(line, sizeof line, "Version %s is available.", U.version); return line;
    case UPDATER_DOWNLOADING: snprintf(line, sizeof line, "Downloading %s…", U.version); return line;
    case UPDATER_INSTALLING: snprintf(line, sizeof line, "Installing %s…", U.version); return line;
    case UPDATER_CHECK_FAILED: snprintf(line, sizeof line, "Couldn't check for updates: %s.", U.error); return line;
    case UPDATER_FAILED: snprintf(line, sizeof line, "Update failed: %s.", U.error); return line;
    }
    return "";
}
