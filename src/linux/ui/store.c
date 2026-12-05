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
#define MAX_LINKS        32    /* symlinks followed before giving up, as the kernel does */

typedef struct {
    char  *key;
    char **values;
    int    nvalues;
} pending_edit;

static GPtrArray *pending;       /* pending_edit, oldest first */
static guint flush_timer;
static GFileMonitor *dir_monitor, *file_monitor;
static GFileMonitor *parent_monitor;   /* the nearest folder that exists, while the config's does not */
static char *watched_dir, *watched_parent;
static GBytes *last_seen;        /* the file as we last wrote or read it, to ignore our own writes */
static guint reload_timer;

static void arm_monitors(void);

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
 * writing through the link keeps it one, even while its target does not
 * exist yet. */
static char *real_path(void)
{
    char buf[PATH_MAX];
    if (realpath(store_path(), buf)) return g_strdup(buf);
    char *path = g_strdup(store_path());
    for (int i = 0; i < MAX_LINKS && g_file_test(path, G_FILE_TEST_IS_SYMLINK); i++) {
        char *target = g_file_read_link(path, NULL);
        if (!target) break;
        if (!g_path_is_absolute(target)) {
            g_autofree char *dir = g_path_get_dirname(path);
            char *full = g_build_filename(dir, target, NULL);
            g_free(target);
            target = full;
        }
        g_free(path);
        path = target;
    }
    return path;
}

/* The file's bytes, or NULL with a sentence for people in err. */
static GBytes *read_file(const char *path, char **err)
{
    char *data = NULL;
    gsize len = 0;
    GError *e = NULL;
    if (!g_file_get_contents(path, &data, &len, &e)) {
        *err = g_strdup_printf("can't read %s: %s", path, e->message);
        g_error_free(e);
        return NULL;
    }
    return g_bytes_new_take(data, len);
}

/* The config as text, or NULL with the reason in err (g_free it). */
static char *read_text(char **err)
{
    if (!store_file_exists()) return g_strdup(config_default_text());
    g_autofree char *real = real_path();
    g_autoptr(GBytes) bytes = read_file(real, err);
    if (!bytes) return NULL;
    gsize len;
    const char *data = g_bytes_get_data(bytes, &len);
    /* config_edit and the parser stop at a NUL, so whatever follows would be lost */
    if (memchr(data, 0, len)) {
        *err = g_strdup("the config file contains a NUL byte. Edit it by hand and remove it.");
        return NULL;
    }
    if (!g_utf8_validate_len(data, len, NULL)) {
        *err = g_strdup("the config file is not UTF-8 text. Edit it by hand, or save it as UTF-8.");
        return NULL;
    }
    return g_strndup(data, len);
}

char *store_read_text(void)
{
    g_autofree char *err = NULL;
    return read_text(&err);
}

bool store_get(const char *key, char *out, int outlen)
{
    g_autofree char *text = store_read_text();
    return config_get(text ? text : config_default_text(), key, out, outlen);
}

/* Up to three decimals, trailing zeros dropped, never an exponent: a file
 * people read and edit says 1234.5, not 1.23e+03. */
void store_format_number(double d, char *out, size_t len)
{
    g_ascii_formatd(out, (int)len, d == round(d) ? "%.0f" : "%.3f", d);   /* a dot, whatever the locale */
    if (strchr(out, '.')) {
        char *end = out + strlen(out) - 1;
        while (*end == '0') *end-- = 0;
        if (*end == '.') *end = 0;
    }
    if (!strcmp(out, "-0")) snprintf(out, len, "0");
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

static void drop_pending(void)
{
    if (pending) g_ptr_array_set_size(pending, 0);
    if (flush_timer) g_source_remove(flush_timer);
    flush_timer = 0;
}

/* The change is not in the file: say why, and show the values that are. */
static void refused(const char *message)
{
    model_set_write_error(message);
    model_refresh();
}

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
    int mode = existed ? (int)(st.st_mode & 07777) : 0666;
    if (!g_file_set_contents_full(real, text, -1, G_FILE_SET_CONTENTS_CONSISTENT, mode, err)) return false;
    /* the umask may have taken bits away from the old mode */
    if (existed) g_chmod(real, mode);
    g_clear_pointer(&last_seen, g_bytes_unref);
    last_seen = g_bytes_new(text, strlen(text));
    arm_monitors();
    return true;
}

/* Writes text, and says so in the model when that fails. */
static bool write_or_report(const char *text)
{
    GError *err = NULL;
    if (write_text(text, &err)) {
        model_set_write_error("");
        return true;
    }
    g_autofree char *msg = g_strdup_printf("Could not write %s: %s", store_path(), err->message);
    g_error_free(err);
    refused(msg);
    return false;
}

bool store_flush(void)
{
    if (flush_timer) g_source_remove(flush_timer);
    flush_timer = 0;
    if (!store_has_pending()) return true;

    g_autofree char *why = NULL;
    char *text = read_text(&why);
    if (!text) {
        drop_pending();
        g_autofree char *msg = g_strdup_printf("Not saved: %s", why);
        refused(msg);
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
    drop_pending();

    static config parsed;   /* large: not on the stack */
    char err[256];
    if (!config_parse(text, &parsed, err, sizeof err)) {
        g_autofree char *msg = g_strdup_printf("Not saved: %s", err);
        refused(msg);
        g_free(text);
        return false;
    }
    bool ok = write_or_report(text);
    g_free(text);
    if (ok) engine_reload();
    return ok;
}

void store_ensure_file(void)
{
    if (store_file_exists()) return;
    if (write_or_report(config_default_text())) engine_reload();
}

bool store_reset_to_defaults(void)
{
    drop_pending();
    if (store_file_exists()) {
        /* the old settings go to config.bak first; without that copy, nothing is overwritten */
        g_autofree char *real = real_path();
        g_autofree char *bak = g_strconcat(real, ".bak", NULL);
        g_autoptr(GFile) from = g_file_new_for_path(real);
        g_autoptr(GFile) to = g_file_new_for_path(bak);
        GError *err = NULL;
        bool removed = g_remove(bak) == 0 || errno == ENOENT;
        if (!removed || !g_file_copy(from, to, G_FILE_COPY_NONE, NULL, NULL, NULL, &err)) {
            g_autofree char *msg = g_strdup_printf("Not reset: could not keep the old settings in %s: %s", bak,
                                                   err ? err->message : g_strerror(errno));
            g_clear_error(&err);
            refused(msg);
            return false;
        }
    }
    if (!write_or_report(config_default_text())) return false;
    engine_reload();
    return true;
}

/* ---------------------------------------------------------------- watching */

static gboolean reload_later(gpointer data)
{
    (void)data;
    reload_timer = 0;
    arm_monitors();   /* an atomic save replaced the file, or its folder appeared */
    g_autofree char *real = real_path();
    g_autofree char *ignored = NULL;
    GBytes *now = g_file_test(real, G_FILE_TEST_EXISTS) ? read_file(real, &ignored) : NULL;
    bool same = now && last_seen ? g_bytes_equal(now, last_seen) : now == last_seen;
    if (same) {   /* our own write, or nothing new */
        if (now) g_bytes_unref(now);
        return G_SOURCE_REMOVE;
    }
    g_clear_pointer(&last_seen, g_bytes_unref);
    last_seen = now;
    engine_reload();
    return G_SOURCE_REMOVE;
}

static void reload_soon(void)
{
    if (reload_timer) g_source_remove(reload_timer);
    reload_timer = g_timeout_add(RELOAD_DELAY_MS, reload_later, NULL);
}

/* Whether f or other names `path`, or a folder on the way to it. */
static bool on_the_way(GFile *f, GFile *other, const char *path)
{
    GFile *files[] = {f, other};
    for (size_t i = 0; i < G_N_ELEMENTS(files); i++) {
        if (!files[i]) continue;
        g_autofree char *p = g_file_get_path(files[i]);
        size_t n = p ? strlen(p) : 0;
        if (n && !strncmp(path, p, n) && (path[n] == 0 || path[n] == '/')) return true;
    }
    return false;
}

static void on_change(GFileMonitor *m, GFile *file, GFile *other, GFileMonitorEvent ev, gpointer data)
{
    (void)ev; (void)data;
    /* the config's folder also holds app.ini and editors' swap files; the
     * parent folder (~/.config) holds everything else */
    g_autofree char *real = real_path();
    if (m != file_monitor && !on_the_way(file, other, real)) return;
    reload_soon();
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

/* While the config's folder does not exist, its nearest existing parent is
 * watched instead, so a folder made later (mkdir, a dotfiles checkout) is
 * noticed and watched in turn. */
static void watch_parent(const char *dir)
{
    char *parent = g_path_get_dirname(dir);
    while (!g_file_test(parent, G_FILE_TEST_IS_DIR) && strcmp(parent, "/") && strcmp(parent, ".")) {
        char *up = g_path_get_dirname(parent);
        g_free(parent);
        parent = up;
    }
    if (!g_strcmp0(watched_parent, parent)) {
        g_free(parent);
        return;
    }
    g_clear_object(&parent_monitor);
    parent_monitor = monitor(parent, true);
    g_free(watched_parent);
    watched_parent = parent;
}

static void arm_monitors(void)
{
    g_autofree char *real = real_path();
    g_autofree char *dir = g_path_get_dirname(real);
    if (!g_file_test(dir, G_FILE_TEST_IS_DIR)) {
        watch_parent(dir);
        return;
    }
    g_clear_object(&parent_monitor);
    g_clear_pointer(&watched_parent, g_free);
    if (!dir_monitor || g_strcmp0(watched_dir, dir)) {
        g_clear_object(&dir_monitor);
        dir_monitor = monitor(dir, true);
        g_free(watched_dir);
        watched_dir = g_strdup(dir);
    }
    arm_file_monitor();
}

void store_watch(void)
{
    g_autofree char *real = real_path();
    if (!last_seen && g_file_test(real, G_FILE_TEST_EXISTS)) {
        g_autofree char *ignored = NULL;
        last_seen = read_file(real, &ignored);
    }
    arm_monitors();
}
