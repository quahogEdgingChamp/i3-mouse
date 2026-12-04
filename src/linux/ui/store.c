/* The config file as the settings store: see store.h. A port of ConfigStore
 * in src/macos/ui/Model.swift, with GFileMonitor in place of dispatch sources. */
#include "store.h"

#include <errno.h>
#include <glib/gstdio.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "../../engine.h"
#include "model.h"

#define FLUSH_DELAY_MS   350   /* a slider sends dozens of values; write once it rests */
#define RELOAD_DELAY_MS  250   /* editors touch the file several times per save */

typedef struct {
    char  *key;
    char **values;
    int    nvalues;
} pending_edit;

static GPtrArray *pending;       /* pending_edit, oldest first */
static guint flush_timer;
static GFileMonitor *dir_monitor, *file_monitor;
static char *watched_dir;
static char *last_seen;          /* the file as we last wrote or read it, to ignore our own writes */
static guint reload_timer;

static void free_edit(gpointer p)
{
    pending_edit *e = p;
    g_free(e->key);
    g_strfreev(e->values);
    g_free(e);
}

static GPtrArray *edits(void)
{
    if (!pending) pending = g_ptr_array_new_with_free_func(free_edit);
    return pending;
}

const char *store_path(void)
{
    static char path[PATH_MAX];
    const char *in_use = engine_config_path();
    const char *env = getenv("I3MOUSE_CONFIG");
    if (in_use[0]) snprintf(path, sizeof path, "%s", in_use);
    else if (env && env[0]) snprintf(path, sizeof path, "%s", env);
    else snprintf(path, sizeof path, "%s/i3-mouse/config", g_get_user_config_dir());
    return path;
}

bool store_file_exists(void) { return g_file_test(store_path(), G_FILE_TEST_EXISTS); }

/* The file itself: a config kept in a dotfiles repo is often a symlink, and
 * writing through the link keeps it one. */
static char *real_path(void)
{
    char buf[PATH_MAX];
    return realpath(store_path(), buf) ? g_strdup(buf) : g_strdup(store_path());
}

char *store_read_text(void)
{
    if (!store_file_exists()) return g_strdup(config_default_text());
    g_autofree char *real = real_path();
    char *text = NULL;
    if (!g_file_get_contents(real, &text, NULL, NULL)) return NULL;
    if (!g_utf8_validate(text, -1, NULL)) {
        g_free(text);
        return NULL;
    }
    return text;
}

bool store_get(const char *key, char *out, int outlen)
{
    g_autofree char *text = store_read_text();
    return config_get(text ? text : config_default_text(), key, out, outlen);
}

void store_format_number(double d, char *out, size_t len)
{
    if (d == round(d) && fabs(d) < 1e9) snprintf(out, len, "%lld", (long long)d);
    else g_ascii_formatd(out, (int)len, "%.3g", d);   /* a dot, whatever the locale */
}

static gboolean flush_later(gpointer data)
{
    (void)data;
    flush_timer = 0;
    store_flush();
    return G_SOURCE_REMOVE;
}

void store_set(const char *key, const char *const *values, int nvalues, bool now)
{
    GPtrArray *list = edits();
    for (guint i = 0; i < list->len; i++) {
        if (!strcmp(((pending_edit *)list->pdata[i])->key, key)) {
            g_ptr_array_remove_index(list, i);
            break;
        }
    }
    pending_edit *e = g_new0(pending_edit, 1);
    e->key = g_strdup(key);
    e->values = g_new0(char *, nvalues + 1);
    for (int i = 0; i < nvalues; i++) e->values[i] = g_strdup(values[i]);
    e->nvalues = nvalues;
    g_ptr_array_add(list, e);

    if (flush_timer) g_source_remove(flush_timer);
    flush_timer = g_timeout_add(now ? 0 : FLUSH_DELAY_MS, flush_later, NULL);
}

bool store_has_pending(void) { return pending && pending->len > 0; }

/* Writes atomically through a symlink, keeping the file's permissions. */
static bool write_text(const char *text, GError **err)
{
    g_autofree char *real = real_path();
    g_autofree char *dir = g_path_get_dirname(real);
    if (g_mkdir_with_parents(dir, 0755) != 0) {
        g_set_error(err, G_FILE_ERROR, g_file_error_from_errno(errno), "%s", g_strerror(errno));
        return false;
    }
    GStatBuf st;
    bool existed = g_stat(real, &st) == 0;
    g_free(last_seen);
    last_seen = g_strdup(text);
    int mode = existed ? (int)(st.st_mode & 07777) : 0666;
    if (!g_file_set_contents_full(real, text, -1, G_FILE_SET_CONTENTS_CONSISTENT, mode, err))
        return false;
    /* the umask may have taken bits away from the old mode */
    if (existed) g_chmod(real, mode);
    store_watch();
    return true;
}

bool store_flush(void)
{
    if (flush_timer) g_source_remove(flush_timer);
    flush_timer = 0;
    if (!store_has_pending()) return true;

    char *text = store_read_text();
    if (!text) {
        g_ptr_array_set_size(pending, 0);
        model_set_write_error("Not saved: the config file is not UTF-8 text. Edit it by hand, or save it as UTF-8.");
        model_refresh();
        return false;
    }
    for (guint i = 0; i < pending->len; i++) {
        pending_edit *e = pending->pdata[i];
        char *out = config_edit(text, e->key, (const char *const *)e->values, e->nvalues);
        if (!out) continue;
        g_free(text);
        text = g_strdup(out);
        free(out);
    }
    g_ptr_array_set_size(pending, 0);

    static config parsed;   /* large: not on the stack */
    char err[256];
    if (!config_parse(text, &parsed, err, sizeof err)) {
        char msg[300];
        snprintf(msg, sizeof msg, "Not saved: %s", err);
        model_set_write_error(msg);
        model_refresh();
        g_free(text);
        return false;
    }
    GError *werr = NULL;
    bool ok = write_text(text, &werr);
    g_free(text);
    if (!ok) {
        char msg[PATH_MAX + 200];
        snprintf(msg, sizeof msg, "Could not write %s: %s", store_path(), werr->message);
        g_error_free(werr);
        model_set_write_error(msg);
        return false;
    }
    model_set_write_error("");
    engine_reload();
    return true;
}

static void write_or_report(const char *text)
{
    GError *err = NULL;
    if (write_text(text, &err)) return;
    char msg[PATH_MAX + 200];
    snprintf(msg, sizeof msg, "Could not write %s: %s", store_path(), err->message);
    g_error_free(err);
    model_set_write_error(msg);
}

void store_ensure_file(void)
{
    if (store_file_exists()) return;
    write_or_report(config_default_text());
    engine_reload();
}

void store_reset_to_defaults(void)
{
    if (pending) g_ptr_array_set_size(pending, 0);
    if (flush_timer) g_source_remove(flush_timer);
    flush_timer = 0;
    if (store_file_exists()) {
        g_autofree char *real = real_path();
        g_autofree char *bak = g_strconcat(real, ".bak", NULL);
        g_autoptr(GFile) from = g_file_new_for_path(real);
        g_autoptr(GFile) to = g_file_new_for_path(bak);
        GError *err = NULL;
        if (!g_file_copy(from, to, G_FILE_COPY_OVERWRITE, NULL, NULL, NULL, &err)) {
            g_warning("i3-mouse: could not keep %s: %s", bak, err->message);
            g_error_free(err);
        }
    }
    write_or_report(config_default_text());
    engine_reload();
}

/* ---------------------------------------------------------------- watching */

static void arm_file_monitor(void);

static gboolean reload_later(gpointer data)
{
    (void)data;
    reload_timer = 0;
    arm_file_monitor();   /* an atomic save replaced the file */
    g_autofree char *real = real_path();
    char *now = NULL;
    g_file_get_contents(real, &now, NULL, NULL);
    if (now && last_seen && !strcmp(now, last_seen)) {   /* our own write, or nothing new */
        g_free(now);
        return G_SOURCE_REMOVE;
    }
    g_free(last_seen);
    last_seen = now;
    engine_reload();
    return G_SOURCE_REMOVE;
}

static bool names_file(GFile *f, const char *name)
{
    if (!f) return false;
    g_autofree char *base = g_file_get_basename(f);
    return base && !strcmp(base, name);
}

static void on_change(GFileMonitor *m, GFile *file, GFile *other, GFileMonitorEvent ev, gpointer data)
{
    (void)ev; (void)data;
    if (m == dir_monitor) {
        /* the folder also holds app.ini and editors' swap files */
        g_autofree char *real = real_path();
        g_autofree char *name = g_path_get_basename(real);
        if (!names_file(file, name) && !names_file(other, name)) return;
    }
    if (reload_timer) g_source_remove(reload_timer);
    reload_timer = g_timeout_add(RELOAD_DELAY_MS, reload_later, NULL);
}

static GFileMonitor *monitor(const char *path, bool dir)
{
    g_autoptr(GFile) f = g_file_new_for_path(path);
    GError *err = NULL;
    GFileMonitor *m = dir ? g_file_monitor_directory(f, G_FILE_MONITOR_WATCH_MOVES, NULL, &err)
                          : g_file_monitor_file(f, G_FILE_MONITOR_NONE, NULL, &err);
    if (!m) {
        g_warning("i3-mouse: can't watch %s: %s", path, err->message);
        g_error_free(err);
        return NULL;
    }
    g_signal_connect(m, "changed", G_CALLBACK(on_change), NULL);
    return m;
}

static void arm_file_monitor(void)
{
    g_clear_object(&file_monitor);
    g_autofree char *real = real_path();
    if (g_file_test(real, G_FILE_TEST_EXISTS)) file_monitor = monitor(real, false);
}

void store_watch(void)
{
    g_autofree char *real = real_path();
    g_autofree char *dir = g_path_get_dirname(real);
    if ((!dir_monitor || g_strcmp0(watched_dir, dir)) && g_file_test(dir, G_FILE_TEST_IS_DIR)) {
        g_clear_object(&dir_monitor);
        dir_monitor = monitor(dir, true);
        g_free(watched_dir);
        watched_dir = g_strdup(dir);
    }
    if (!last_seen) g_file_get_contents(real, &last_seen, NULL, NULL);
    arm_file_monitor();
}
