/* The tray icon: a StatusNotifierItem with a com.canonical.dbusmenu menu,
 * written straight on GDBus. libayatana-appindicator-glib exports its menu as
 * org.gtk.Menus, which snixembed and other hosts can't read; dbusmenu is what
 * they all understand. The C twin of StatusItem in src/macos/ui/App.swift.
 *
 * The item lives on a D-Bus connection of its own. Hosts drop an item when its
 * bus name goes away, and that is the only signal every host honours
 * (snixembed ignores Status "Passive"), so "Show tray icon" off closes that
 * connection, and on opens a new one. */
#include <stdio.h>
#include <string.h>

#include "../../engine.h"
#include "../describe.h"
#include "model.h"
#include "shell.h"
#include "store.h"
#include "updater.h"

#define ITEM_PATH    "/StatusNotifierItem"
#define MENU_PATH    "/MenuBar"
#define WATCHER_NAME "org.kde.StatusNotifierWatcher"

static const char INTROSPECTION[] =
    "<node>"
    " <interface name='org.kde.StatusNotifierItem'>"
    "  <property name='Category' type='s' access='read'/>"
    "  <property name='Id' type='s' access='read'/>"
    "  <property name='Title' type='s' access='read'/>"
    "  <property name='Status' type='s' access='read'/>"
    "  <property name='WindowId' type='i' access='read'/>"
    "  <property name='IconThemePath' type='s' access='read'/>"
    "  <property name='IconName' type='s' access='read'/>"
    "  <property name='IconPixmap' type='a(iiay)' access='read'/>"
    "  <property name='OverlayIconName' type='s' access='read'/>"
    "  <property name='OverlayIconPixmap' type='a(iiay)' access='read'/>"
    "  <property name='AttentionIconName' type='s' access='read'/>"
    "  <property name='AttentionIconPixmap' type='a(iiay)' access='read'/>"
    "  <property name='AttentionMovieName' type='s' access='read'/>"
    "  <property name='ToolTip' type='(sa(iiay)ss)' access='read'/>"
    "  <property name='ItemIsMenu' type='b' access='read'/>"
    "  <property name='Menu' type='o' access='read'/>"
    "  <method name='ContextMenu'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "  <method name='Activate'><arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/></method>"
    "  <method name='SecondaryActivate'>"
    "   <arg name='x' type='i' direction='in'/><arg name='y' type='i' direction='in'/>"
    "  </method>"
    "  <method name='Scroll'>"
    "   <arg name='delta' type='i' direction='in'/><arg name='orientation' type='s' direction='in'/>"
    "  </method>"
    "  <signal name='NewTitle'/>"
    "  <signal name='NewIcon'/>"
    "  <signal name='NewAttentionIcon'/>"
    "  <signal name='NewOverlayIcon'/>"
    "  <signal name='NewToolTip'/>"
    "  <signal name='NewStatus'><arg name='status' type='s'/></signal>"
    "  <signal name='NewIconThemePath'><arg name='icon_theme_path' type='s'/></signal>"
    "  <signal name='NewMenu'/>"
    " </interface>"
    " <interface name='com.canonical.dbusmenu'>"
    "  <property name='Version' type='u' access='read'/>"
    "  <property name='TextDirection' type='s' access='read'/>"
    "  <property name='Status' type='s' access='read'/>"
    "  <property name='IconThemePath' type='as' access='read'/>"
    "  <method name='GetLayout'>"
    "   <arg name='parentId' type='i' direction='in'/>"
    "   <arg name='recursionDepth' type='i' direction='in'/>"
    "   <arg name='propertyNames' type='as' direction='in'/>"
    "   <arg name='revision' type='u' direction='out'/>"
    "   <arg name='layout' type='(ia{sv}av)' direction='out'/>"
    "  </method>"
    "  <method name='GetGroupProperties'>"
    "   <arg name='ids' type='ai' direction='in'/>"
    "   <arg name='propertyNames' type='as' direction='in'/>"
    "   <arg name='properties' type='a(ia{sv})' direction='out'/>"
    "  </method>"
    "  <method name='GetProperty'>"
    "   <arg name='id' type='i' direction='in'/>"
    "   <arg name='name' type='s' direction='in'/>"
    "   <arg name='value' type='v' direction='out'/>"
    "  </method>"
    "  <method name='Event'>"
    "   <arg name='id' type='i' direction='in'/>"
    "   <arg name='eventId' type='s' direction='in'/>"
    "   <arg name='data' type='v' direction='in'/>"
    "   <arg name='timestamp' type='u' direction='in'/>"
    "  </method>"
    "  <method name='EventGroup'>"
    "   <arg name='events' type='a(isvu)' direction='in'/>"
    "   <arg name='idErrors' type='ai' direction='out'/>"
    "  </method>"
    "  <method name='AboutToShow'>"
    "   <arg name='id' type='i' direction='in'/>"
    "   <arg name='needUpdate' type='b' direction='out'/>"
    "  </method>"
    "  <method name='AboutToShowGroup'>"
    "   <arg name='ids' type='ai' direction='in'/>"
    "   <arg name='updatesNeeded' type='ai' direction='out'/>"
    "   <arg name='idErrors' type='ai' direction='out'/>"
    "  </method>"
    "  <signal name='ItemsPropertiesUpdated'>"
    "   <arg name='updatedProps' type='a(ia{sv})'/><arg name='removedProps' type='a(ias)'/>"
    "  </signal>"
    "  <signal name='LayoutUpdated'><arg name='revision' type='u'/><arg name='parent' type='i'/></signal>"
    "  <signal name='ItemActivationRequested'><arg name='id' type='i'/><arg name='timestamp' type='u'/></signal>"
    " </interface>"
    "</node>";

/* ---------------------------------------------------------------- state */

static GDBusNodeInfo *node;
static GDBusConnection *conn;          /* the item's own connection; NULL while hidden */
static guint item_reg, menu_reg, watch_id;
static guint listen_id;
static bool started, watcher_up, registered, registering, retried;
static guint generation;               /* bumps with each connection, so late replies to an old one are ignored */
static gint64 opened_at;
static guint close_timer, retry_timer;

/* snixembed fetches the layout of a new item for a moment; an item that
 * leaves the bus meanwhile crashes it (libdbusmenu). So an item stays up at
 * least this long, even when "Show tray icon" is switched off at once. */
#define MIN_UP_US (1000 * 1000)
#define RETRY_MS  1000

/* what the hosts were last told, to signal only real changes */
static draw_glyph_kind shown_glyph = (draw_glyph_kind)-1;
static char shown_status[96];
static GString *shown_menu;
static guint32 revision = 1;

/* D-Bus trouble is reported once per kind, and never stops the app. */
static void log_once(const char *what, const GError *err)
{
    static GHashTable *seen;
    if (!seen) seen = g_hash_table_new_full(g_str_hash, g_str_equal, g_free, NULL);
    g_autofree char *msg = g_strdup_printf("%s: %s", what, err ? err->message : "failed");
    if (g_hash_table_contains(seen, msg)) return;
    g_message("i3-mouse: tray icon: %s", msg);
    g_hash_table_add(seen, g_steal_pointer(&msg));
}

static draw_glyph_kind current_glyph(void)
{
    const app_model *m = model();
    if (m->problem[0]) return GLYPH_PROBLEM;
    if (m->keyboard_busy) return GLYPH_BUSY;
    if (m->paused) return GLYPH_PAUSED;
    if (strcmp(m->mode, "default")) return GLYPH_ACTIVE;
    return GLYPH_IDLE;
}

/* ---------------------------------------------------------------- the menu */

typedef enum {
    DO_NOTHING, DO_OPEN_CONFIG, DO_KEYS_PANE, DO_MOUSE, DO_HINT, DO_GRID, DO_TYPING, DO_PAUSE,
    DO_SHOW_KEYS, DO_HELP, DO_SETTINGS, DO_QUIT, DO_UPDATE,
} menu_action;

typedef struct {
    int         id;             /* stable: the same entry keeps its id across rebuilds */
    bool        separator;
    char        label[320];
    bool        enabled;
    int         toggle;         /* -1: no checkmark, else its state */
    menu_action action;
} menu_item;

enum {
    ID_ROOT = 0, ID_HEADER = 1, ID_PROBLEM, ID_BUSY, ID_CONFIG_ERROR, ID_UPDATE, ID_CONFLICT = 10,
    ID_SEP_MODES = 20, ID_MOUSE, ID_HINT, ID_GRID, ID_TYPING, ID_PAUSE, ID_SEP_WINDOWS, ID_SHOW_KEYS, ID_HELP,
    ID_SETTINGS, ID_SEP_QUIT, ID_QUIT,
};

#define MAX_ITEMS 32
#define MENU_TEXT_MAX 80   /* characters of a config error shown in the menu */
static menu_item items[MAX_ITEMS];
static int nitems;

/* dbusmenu labels mark mnemonics with "_"; a real one is written "__". A
 * label goes into a D-Bus string, which must be valid UTF-8: the text is made
 * valid first, and a long one is cut between characters. */
static void set_label(menu_item *it, const char *text)
{
    g_autofree char *valid = g_utf8_make_valid(text, -1);
    size_t o = 0;
    for (const char *p = valid; *p; p = g_utf8_next_char(p)) {
        size_t len = (size_t)(g_utf8_next_char(p) - p) + (*p == '_');
        if (o + len >= sizeof it->label) break;
        if (*p == '_') it->label[o++] = '_';
        memcpy(it->label + o, p, (size_t)(g_utf8_next_char(p) - p));
        o += (size_t)(g_utf8_next_char(p) - p);
    }
    it->label[o] = 0;
}

static menu_item *add(int id, const char *label, menu_action action, bool enabled)
{
    menu_item *it = &items[nitems++];
    *it = (menu_item){.id = id, .enabled = enabled && action != DO_NOTHING, .toggle = -1, .action = action};
    if (label) set_label(it, label);
    else it->separator = true;
    return it;
}

/* The menu is rebuilt each time it opens and on every change, so it always
 * shows the live state. Its items carry no "shortcut": snixembed's
 * libdbusmenu-gtk3 has no accel group to show one in and logs a Gtk-CRITICAL
 * per item instead; Settings and Help show the chords. */
static void build_menu(void)
{
    const app_model *m = model();
    nitems = 0;
    char text[600];
    snprintf(text, sizeof text, "i3-mouse — %s", model_status_line());
    add(ID_HEADER, text, DO_NOTHING, false);
    if (m->problem[0]) add(ID_PROBLEM, m->problem, DO_NOTHING, false);
    if (m->keyboard_busy) add(ID_BUSY, "Another program holds the keyboard", DO_NOTHING, false);
    if (m->config_error[0]) {
        /* a menu as wide as a long error would not fit the screen; the file says the rest */
        g_autofree char *start = g_utf8_substring(m->config_error, 0, MENU_TEXT_MAX);
        bool cut = g_utf8_strlen(m->config_error, -1) > MENU_TEXT_MAX;
        snprintf(text, sizeof text, "Config error: %s%s", start, cut ? "…" : "");
        add(ID_CONFIG_ERROR, text, DO_OPEN_CONFIG, true);
    }
    for (int i = 0; i < m->nconflicts; i++) {
        snprintf(text, sizeof text, "%s is taken by another program", m->conflict_labels[i]);
        add(ID_CONFLICT + i, text, DO_KEYS_PANE, true);
    }
    const updater_status *u = updater();
    if (u->version[0] && (u->state == UPDATER_AVAILABLE || u->state == UPDATER_FAILED)) {
        snprintf(text, sizeof text, "Update to %s…", u->version);
        add(ID_UPDATE, text, DO_UPDATE, true);
    } else if (u->state == UPDATER_DOWNLOADING || u->state == UPDATER_INSTALLING) {
        snprintf(text, sizeof text, "Updating to %s…", u->version);
        add(ID_UPDATE, text, DO_NOTHING, false);
    }
    add(ID_SEP_MODES, NULL, DO_NOTHING, true);

    bool ready = !m->problem[0] && !m->paused;
    if (!strcmp(m->mode, "default")) {
        add(ID_MOUSE, "Mouse Mode", DO_MOUSE, ready);
        add(ID_HINT, "Hint Mode", DO_HINT, ready);
        if (model_has_mode("grid")) add(ID_GRID, "Grid Mode", DO_GRID, ready);
    } else {
        add(ID_TYPING, "Back to Typing", DO_TYPING, true);
    }
    add(ID_PAUSE, "Pause i3-mouse", DO_PAUSE, true)->toggle = m->paused;
    add(ID_SEP_WINDOWS, NULL, DO_NOTHING, true);
    add(ID_SHOW_KEYS, "Show Keys", DO_SHOW_KEYS, true);
    add(ID_HELP, "Help…", DO_HELP, true);
    add(ID_SETTINGS, "Settings…", DO_SETTINGS, true);
    add(ID_SEP_QUIT, NULL, DO_NOTHING, true);
    add(ID_QUIT, "Quit i3-mouse", DO_QUIT, true);
}

static const menu_item *find_item(int id)
{
    for (int i = 0; i < nitems; i++)
        if (items[i].id == id) return &items[i];
    return NULL;
}

static bool wanted(const char *name, GVariant *names)
{
    if (!names || g_variant_n_children(names) == 0) return true;
    const char *n;
    GVariantIter it;
    g_variant_iter_init(&it, names);
    while (g_variant_iter_next(&it, "&s", &n))
        if (!strcmp(n, name)) return true;
    return false;
}

static GVariant *item_props(int id, GVariant *names)
{
    GVariantBuilder b;
    g_variant_builder_init(&b, G_VARIANT_TYPE("a{sv}"));
    if (id == ID_ROOT) {
        if (wanted("children-display", names))
            g_variant_builder_add(&b, "{sv}", "children-display", g_variant_new_string("submenu"));
        return g_variant_builder_end(&b);
    }
    const menu_item *it = find_item(id);
    if (!it) return g_variant_builder_end(&b);
    if (it->separator) {
        if (wanted("type", names)) g_variant_builder_add(&b, "{sv}", "type", g_variant_new_string("separator"));
        return g_variant_builder_end(&b);
    }
    if (wanted("label", names)) g_variant_builder_add(&b, "{sv}", "label", g_variant_new_string(it->label));
    if (wanted("enabled", names)) g_variant_builder_add(&b, "{sv}", "enabled", g_variant_new_boolean(it->enabled));
    if (it->toggle >= 0) {
        if (wanted("toggle-type", names))
            g_variant_builder_add(&b, "{sv}", "toggle-type", g_variant_new_string("checkmark"));
        if (wanted("toggle-state", names))
            g_variant_builder_add(&b, "{sv}", "toggle-state", g_variant_new_int32(it->toggle));
    }
    return g_variant_builder_end(&b);
}

static GVariant *layout(int id, int depth, GVariant *names)
{
    GVariantBuilder kids;
    g_variant_builder_init(&kids, G_VARIANT_TYPE("av"));
    if (id == ID_ROOT && depth != 0)
        for (int i = 0; i < nitems; i++)
            g_variant_builder_add(&kids, "v", layout(items[i].id, depth > 0 ? depth - 1 : depth, names));
    return g_variant_new("(i@a{sv}av)", id, item_props(id, names), &kids);
}

/* A fingerprint of the menu as built, to tell hosts only about real changes. */
static GString *menu_fingerprint(void)
{
    GString *s = g_string_new(NULL);
    for (int i = 0; i < nitems; i++)
        g_string_append_printf(s, "%d|%d|%s|%d|%d\n", items[i].id, items[i].separator, items[i].label,
                               items[i].enabled, items[i].toggle);
    return s;
}

/* ---------------------------------------------------------------- actions */

static gboolean run_action(gpointer data)
{
    switch ((menu_action)GPOINTER_TO_INT(data)) {
    case DO_NOTHING: break;
    case DO_OPEN_CONFIG: model_open_config(NULL, NULL); break;
    case DO_KEYS_PANE: ui_show_settings(PANE_KEYS); break;
    case DO_MOUSE: app_enter_mode("normal"); break;
    case DO_HINT: app_enter_mode("hint"); break;
    case DO_GRID: app_enter_mode("grid"); break;
    case DO_TYPING: app_enter_mode("default"); break;
    case DO_PAUSE: model_set_paused(!app_paused()); break;
    case DO_SHOW_KEYS: ui_toggle_cheat_sheet(); break;
    case DO_HELP: ui_show(UI_WINDOW_HELP); break;
    case DO_SETTINGS: ui_show(UI_WINDOW_SETTINGS); break;
    case DO_QUIT: app_quit(); break;
    case DO_UPDATE: updater_install(); break;
    }
    return G_SOURCE_REMOVE;
}

/* After the reply has gone out: a host waits for it before closing its menu. */
static void later(menu_action a) { g_idle_add(run_action, GINT_TO_POINTER(a)); }

static gboolean activate_later(gpointer data)
{
    (void)data;
    ui_activate();
    return G_SOURCE_REMOVE;
}

static bool clicked(int id)
{
    const menu_item *it = find_item(id);
    if (!it) return false;
    if (it->enabled) later(it->action);
    return true;
}

/* ---------------------------------------------------------------- D-Bus handlers */

static GVariant *item_property(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                               const char *prop, GError **err, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)err; (void)data;
    draw_glyph_kind g = current_glyph();
    if (!strcmp(prop, "Category")) return g_variant_new_string("ApplicationStatus");
    if (!strcmp(prop, "Id")) return g_variant_new_string("i3-mouse");
    if (!strcmp(prop, "Title")) return g_variant_new_string("i3-mouse");
    if (!strcmp(prop, "Status")) return g_variant_new_string("Active");
    if (!strcmp(prop, "WindowId")) return g_variant_new_int32(0);
    if (!strcmp(prop, "IconThemePath")) return g_variant_new_string(icons_install());
    if (!strcmp(prop, "IconName")) return g_variant_new_string(icons_glyph_name(g));
    if (!strcmp(prop, "IconPixmap")) return g_variant_ref(icons_glyph_pixmaps(g));
    if (!strcmp(prop, "OverlayIconName") || !strcmp(prop, "AttentionIconName") || !strcmp(prop, "AttentionMovieName"))
        return g_variant_new_string("");
    if (!strcmp(prop, "OverlayIconPixmap") || !strcmp(prop, "AttentionIconPixmap"))
        return g_variant_new_array(G_VARIANT_TYPE("(iiay)"), NULL, 0);
    if (!strcmp(prop, "ToolTip"))
        return g_variant_new("(s@a(iiay)ss)", "", g_variant_new_array(G_VARIANT_TYPE("(iiay)"), NULL, 0), "i3-mouse",
                             model_status_line());
    if (!strcmp(prop, "ItemIsMenu")) return g_variant_new_boolean(FALSE);
    if (!strcmp(prop, "Menu")) return g_variant_new_object_path(MENU_PATH);
    return NULL;
}

static void item_method(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                        const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)params; (void)data;
    if (!strcmp(method, "Activate")) g_idle_add(activate_later, NULL);           /* left click */
    else if (!strcmp(method, "SecondaryActivate")) later(DO_PAUSE);              /* middle click */
    /* ContextMenu: hosts show the dbusmenu themselves; Scroll means nothing here */
    g_dbus_method_invocation_return_value(inv, NULL);
}

static GVariant *menu_property(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                               const char *prop, GError **err, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)err; (void)data;
    if (!strcmp(prop, "Version")) return g_variant_new_uint32(3);
    if (!strcmp(prop, "TextDirection")) return g_variant_new_string("ltr");
    if (!strcmp(prop, "Status")) return g_variant_new_string("normal");
    if (!strcmp(prop, "IconThemePath")) return g_variant_new_strv(NULL, 0);
    return NULL;
}

static GVariant *ints(const int *v, int n)
{
    return g_variant_new_fixed_array(G_VARIANT_TYPE_INT32, v, (gsize)n, sizeof(int));
}

static void menu_method(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                        const char *method, GVariant *params, GDBusMethodInvocation *inv, gpointer data)
{
    (void)c; (void)sender; (void)path; (void)iface; (void)data;
    if (!strcmp(method, "GetLayout")) {
        int id, depth;
        g_autoptr(GVariant) names = NULL;
        g_variant_get(params, "(ii@as)", &id, &depth, &names);
        if (id != ID_ROOT && !find_item(id)) {
            g_dbus_method_invocation_return_dbus_error(inv, "com.canonical.dbusmenu.Error.UnknownId", "No such item");
            return;
        }
        g_dbus_method_invocation_return_value(inv, g_variant_new("(u@(ia{sv}av))", revision, layout(id, depth, names)));
    } else if (!strcmp(method, "GetGroupProperties")) {
        g_autoptr(GVariant) ids = NULL, names = NULL;
        g_variant_get(params, "(@ai@as)", &ids, &names);
        GVariantBuilder b;
        g_variant_builder_init(&b, G_VARIANT_TYPE("a(ia{sv})"));
        gsize n;
        const gint32 *v = g_variant_get_fixed_array(ids, &n, sizeof(gint32));
        if (n == 0) {   /* none asked for: all of them */
            g_variant_builder_add(&b, "(i@a{sv})", ID_ROOT, item_props(ID_ROOT, names));
            for (int i = 0; i < nitems; i++)
                g_variant_builder_add(&b, "(i@a{sv})", items[i].id, item_props(items[i].id, names));
        }
        for (gsize i = 0; i < n; i++)
            if (v[i] == ID_ROOT || find_item(v[i])) g_variant_builder_add(&b, "(i@a{sv})", v[i], item_props(v[i], names));
        g_dbus_method_invocation_return_value(inv, g_variant_new("(a(ia{sv}))", &b));
    } else if (!strcmp(method, "GetProperty")) {
        int id;
        const char *name;
        g_variant_get(params, "(i&s)", &id, &name);
        g_autoptr(GVariant) props = item_props(id, NULL);
        g_autoptr(GVariant) value = g_variant_lookup_value(props, name, NULL);
        if (!value) {
            g_dbus_method_invocation_return_dbus_error(inv, "com.canonical.dbusmenu.Error.UnknownProperty",
                                                       "No such property");
            return;
        }
        g_dbus_method_invocation_return_value(inv, g_variant_new("(v)", value));
    } else if (!strcmp(method, "Event")) {
        int id;
        const char *event;
        g_variant_get(params, "(i&svu)", &id, &event, NULL, NULL);
        if (!strcmp(event, "clicked")) clicked(id);
        g_dbus_method_invocation_return_value(inv, NULL);
    } else if (!strcmp(method, "EventGroup")) {
        g_autoptr(GVariantIter) it = NULL;
        g_variant_get(params, "(a(isvu))", &it);
        int id, errors[MAX_ITEMS], nerrors = 0;
        const char *event;
        while (g_variant_iter_next(it, "(i&svu)", &id, &event, NULL, NULL))
            if (strcmp(event, "clicked") || !clicked(id))
                if (nerrors < MAX_ITEMS && id != ID_ROOT && !find_item(id)) errors[nerrors++] = id;
        g_dbus_method_invocation_return_value(inv, g_variant_new("(@ai)", ints(errors, nerrors)));
    } else if (!strcmp(method, "AboutToShow")) {
        int id;
        g_variant_get(params, "(i)", &id);
        if (id == ID_ROOT) model_refresh();   /* rebuilds the menu through the listener */
        g_dbus_method_invocation_return_value(inv, g_variant_new("(b)", id == ID_ROOT));
    } else if (!strcmp(method, "AboutToShowGroup")) {
        g_autoptr(GVariant) ids = NULL;
        g_variant_get(params, "(@ai)", &ids);
        gsize n;
        const gint32 *v = g_variant_get_fixed_array(ids, &n, sizeof(gint32));
        int updates[1], nupdates = 0;
        for (gsize i = 0; i < n; i++)
            if (v[i] == ID_ROOT && !nupdates) updates[nupdates++] = ID_ROOT;
        if (nupdates) model_refresh();
        g_dbus_method_invocation_return_value(inv, g_variant_new("(@ai@ai)", ints(updates, nupdates), ints(NULL, 0)));
    } else {
        g_dbus_method_invocation_return_dbus_error(inv, "org.freedesktop.DBus.Error.UnknownMethod", method);
    }
}

static const GDBusInterfaceVTable ITEM_VTABLE = {item_method, item_property, NULL, {0}};
static const GDBusInterfaceVTable MENU_VTABLE = {menu_method, menu_property, NULL, {0}};

/* ---------------------------------------------------------------- the connection */

static void emit(const char *path, const char *iface, const char *signal, GVariant *args)
{
    if (!conn) {
        if (args) g_variant_unref(g_variant_ref_sink(args));
        return;
    }
    GError *err = NULL;
    if (!g_dbus_connection_emit_signal(conn, NULL, path, iface, signal, args, &err)) {
        log_once(signal, err);
        g_error_free(err);
    }
}

static void register_item(void);

static gboolean retry_register(gpointer data)
{
    (void)data;
    retry_timer = 0;
    register_item();
    return G_SOURCE_REMOVE;
}

static void registered_cb(GObject *source, GAsyncResult *res, gpointer data)
{
    GError *err = NULL;
    g_autoptr(GVariant) reply = g_dbus_connection_call_finish(G_DBUS_CONNECTION(source), res, &err);
    if (!conn || GPOINTER_TO_UINT(data) != generation) {   /* for a connection closed since */
        g_clear_error(&err);
        return;
    }
    registering = false;
    if (!reply) {
        log_once("RegisterStatusNotifierItem", err);
        g_error_free(err);
        if (!retried) {   /* a watcher that has just started may not answer yet */
            retried = true;
            retry_timer = g_timeout_add(RETRY_MS, retry_register, NULL);
        }
        return;
    }
    registered = true;
    model_set_tray_available(true);
}

static void register_item(void)
{
    if (!conn || registered || registering) return;
    registering = true;
    g_dbus_connection_call(conn, WATCHER_NAME, "/StatusNotifierWatcher", WATCHER_NAME, "RegisterStatusNotifierItem",
                           g_variant_new("(s)", g_dbus_connection_get_unique_name(conn)), NULL,
                           G_DBUS_CALL_FLAGS_NONE, -1, NULL, registered_cb, GUINT_TO_POINTER(generation));
}

static void clear_source(guint *id)
{
    if (*id) g_source_remove(*id);
    *id = 0;
}

/* Hosts drop the item as soon as its bus name is gone. */
static void close_connection(void)
{
    clear_source(&retry_timer);
    clear_source(&close_timer);
    if (conn) {
        if (item_reg) g_dbus_connection_unregister_object(conn, item_reg);
        if (menu_reg) g_dbus_connection_unregister_object(conn, menu_reg);
        item_reg = menu_reg = 0;
        g_dbus_connection_close_sync(conn, NULL, NULL);
        g_clear_object(&conn);
    }
    registered = registering = false;
    model_set_tray_available(false);
}

static bool open_connection(void)
{
    if (conn) return true;
    GError *err = NULL;
    g_autofree char *address = g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, NULL, &err);
    if (address)
        conn = g_dbus_connection_new_for_address_sync(
            address, G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
            NULL, NULL, &err);
    if (!conn) {
        log_once("connecting to the session bus", err);
        g_clear_error(&err);
        return false;
    }
    g_dbus_connection_set_exit_on_close(conn, FALSE);
    item_reg = g_dbus_connection_register_object(conn, ITEM_PATH, node->interfaces[0], &ITEM_VTABLE, NULL, NULL, &err);
    if (item_reg)
        menu_reg =
            g_dbus_connection_register_object(conn, MENU_PATH, node->interfaces[1], &MENU_VTABLE, NULL, NULL, &err);
    if (!menu_reg) {
        log_once("exporting the item", err);
        g_clear_error(&err);
        close_connection();
        return false;
    }
    generation++;
    opened_at = g_get_monotonic_time();
    retried = false;
    return true;
}

static gboolean close_later(gpointer data);

/* Brings the item in line with the model: there or not, and what it shows. */
static void sync_item(gpointer data)
{
    (void)data;
    if (!model_show_tray()) {
        gint64 up = g_get_monotonic_time() - opened_at;
        if (conn && up < MIN_UP_US) {
            if (!close_timer) close_timer = g_timeout_add((guint)((MIN_UP_US - up) / 1000) + 1, close_later, NULL);
        } else {
            close_connection();
        }
        return;
    }
    clear_source(&close_timer);
    if (watcher_up && open_connection()) register_item();

    build_menu();
    g_autoptr(GString) menu = menu_fingerprint();
    if (!shown_menu || strcmp(shown_menu->str, menu->str)) {
        if (shown_menu) g_string_free(shown_menu, TRUE);
        shown_menu = g_steal_pointer(&menu);
        revision++;
        emit(MENU_PATH, "com.canonical.dbusmenu", "LayoutUpdated", g_variant_new("(ui)", revision, ID_ROOT));
    }
    draw_glyph_kind g = current_glyph();
    if (g != shown_glyph) {
        shown_glyph = g;
        emit(ITEM_PATH, "org.kde.StatusNotifierItem", "NewIcon", NULL);
    }
    const char *status = model_status_line();
    if (strcmp(status, shown_status)) {
        snprintf(shown_status, sizeof shown_status, "%s", status);
        emit(ITEM_PATH, "org.kde.StatusNotifierItem", "NewToolTip", NULL);
    }
}

static gboolean close_later(gpointer data)
{
    (void)data;
    close_timer = 0;
    sync_item(NULL);
    return G_SOURCE_REMOVE;
}

/* The tray counts as there once a watcher has taken the item. */
static void watcher_appeared(GDBusConnection *c, const char *name, const char *owner, gpointer data)
{
    (void)c; (void)name; (void)owner; (void)data;
    watcher_up = true;
    registered = registering = false;   /* a new watcher knows nothing of us */
    retried = false;
    sync_item(NULL);
}

static void watcher_vanished(GDBusConnection *c, const char *name, gpointer data)
{
    (void)c; (void)name; (void)data;
    watcher_up = false;
    registered = false;
    model_set_tray_available(false);
}

void tray_start(void)
{
    if (started) return;
    started = true;
    GError *err = NULL;
    node = g_dbus_node_info_new_for_xml(INTROSPECTION, &err);
    if (!node) {
        log_once("introspection data", err);
        g_error_free(err);
        return;
    }
    icons_install();
    build_menu();
    listen_id = model_listen(sync_item, NULL);
    watch_id = g_bus_watch_name(G_BUS_TYPE_SESSION, WATCHER_NAME, G_BUS_NAME_WATCHER_FLAGS_NONE, watcher_appeared,
                                watcher_vanished, NULL, NULL);
}

void tray_stop(void)
{
    if (!started) return;
    started = false;
    if (watch_id) g_bus_unwatch_name(watch_id);
    watch_id = 0;
    model_unlisten(listen_id);
    close_connection();
}
