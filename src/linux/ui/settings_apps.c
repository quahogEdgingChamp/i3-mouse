/* The Apps pane: the apps i3-mouse leaves alone, known on Linux by their
 * window class (WM_CLASS). Each shows as the desktop app of that class when
 * one is installed, with its icon and name. "Add app" offers the windows open
 * now and a field to type a class. The C twin of AppsPane in
 * SettingsMorePanes.swift. */
#include <gio/gdesktopappinfo.h>
#include <string.h>

#include "settings_panes.h"

#define MAX_OPEN 64

/* ---------------------------------------------------------------- finding the app of a class */

static char *id_without_suffix(GAppInfo *app)
{
    const char *id = g_app_info_get_id(app);
    if (!id) return NULL;
    return g_str_has_suffix(id, ".desktop") ? g_strndup(id, strlen(id) - strlen(".desktop")) : g_strdup(id);
}

/* What an app's windows may be called, from the surest guess to the
 * loosest: its StartupWMClass, its desktop file id (GTK and Qt apps use it:
 * "org.gnome.Nautilus"), the last part of a reverse-DNS id
 * ("org.mozilla.firefox" has windows of class "firefox"), its program name. */
static char *class_guess(GAppInfo *app, int pass)
{
    g_autofree char *id = id_without_suffix(app);
    const char *exe = g_app_info_get_executable(app);
    switch (pass) {
    case 0: return g_strdup(g_desktop_app_info_get_startup_wm_class(G_DESKTOP_APP_INFO(app)));
    case 1: return g_steal_pointer(&id);
    case 2: return id && strrchr(id, '.') ? g_strdup(strrchr(id, '.') + 1) : NULL;
    default: return exe ? g_path_get_basename(exe) : NULL;
    }
}

/* The installed desktop app whose windows have this class, or NULL. */
static GAppInfo *app_for_class(const char *cls)
{
    GList *all = g_app_info_get_all();
    GAppInfo *found = NULL;
    for (int pass = 0; pass < 4 && !found; pass++) {
        for (GList *l = all; l && !found; l = l->next) {
            if (!G_IS_DESKTOP_APP_INFO(l->data)) continue;
            g_autofree char *name = class_guess(l->data, pass);
            if (name && !g_ascii_strcasecmp(name, cls)) found = g_object_ref(l->data);
        }
    }
    g_list_free_full(all, g_object_unref);
    return found;
}

/* A row for a class: the app's icon and name when it is installed, with the
 * class under it; otherwise the bare class. */
static GtkWidget *app_row_new(const char *cls, GType type)
{
    GtkWidget *row = g_object_new(type, NULL);
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    g_autoptr(GAppInfo) app = app_for_class(cls);
    GIcon *gicon = app ? g_app_info_get_icon(app) : NULL;
    GtkWidget *icon = gicon ? gtk_image_new_from_gicon(gicon) : gtk_image_new_from_icon_name("application-x-executable");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 32);
    gtk_image_set_icon_size(GTK_IMAGE(icon), GTK_ICON_SIZE_LARGE);
    gtk_accessible_update_property(GTK_ACCESSIBLE(icon), GTK_ACCESSIBLE_PROPERTY_LABEL, "", -1);
    adw_action_row_add_prefix(ADW_ACTION_ROW(row), icon);
    if (app) {
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), g_app_info_get_display_name(app));
        g_autofree char *sub = g_strdup_printf("Window class %s", cls);
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), sub);
    } else {
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), cls);
        adw_action_row_set_subtitle(ADW_ACTION_ROW(row), "No installed app found for this window class");
    }
    return row;
}

/* ---------------------------------------------------------------- the list */

typedef struct {
    GtkWidget *group;
    GPtrArray *rows;        /* the rows in the group now */
    char      *shown;       /* the classes they show, to rebuild only on change */
} apps_pane;

static void apps_free(gpointer data)
{
    apps_pane *a = data;
    g_ptr_array_unref(a->rows);
    g_free(a->shown);
    g_free(a);
}

static bool listed(const char *cls)
{
    const settings_values *v = &model()->values;
    for (int i = 0; i < v->nexclude_apps; i++)
        if (!g_ascii_strcasecmp(v->exclude_apps[i], cls)) return true;
    return false;
}

/* The list with `add` added or `drop` left out. The model writes the new list
 * over the one it holds, so it gets copies. */
static void change_list(const char *add, const char *drop)
{
    const settings_values *v = &model()->values;
    GPtrArray *apps = g_ptr_array_new_with_free_func(g_free);
    for (int i = 0; i < v->nexclude_apps; i++)
        if (!drop || strcmp(v->exclude_apps[i], drop)) g_ptr_array_add(apps, g_strdup(v->exclude_apps[i]));
    if (add) g_ptr_array_add(apps, g_strdup(add));
    model_set_exclude_apps((const char *const *)apps->pdata, (int)apps->len);
    g_ptr_array_unref(apps);
}

/* Adds a class to the list. False when it is full. */
static bool add_class(const char *cls)
{
    if (listed(cls)) return true;
    if (model()->values.nexclude_apps >= MAX_EXCLUDES) return false;
    change_list(cls, NULL);
    return true;
}

static void remove_clicked(GtkButton *b, gpointer data)
{
    (void)b;
    change_list(NULL, data);
}

static GtkWidget *listed_row_new(const char *cls)
{
    GtkWidget *row = app_row_new(cls, ADW_TYPE_ACTION_ROW);
    GtkWidget *remove = gtk_button_new_from_icon_name("list-remove-symbolic");
    gtk_widget_set_valign(remove, GTK_ALIGN_CENTER);
    gtk_widget_add_css_class(remove, "flat");
    g_autofree char *label = g_strdup_printf("Remove %s", adw_preferences_row_get_title(ADW_PREFERENCES_ROW(row)));
    gtk_widget_set_tooltip_text(remove, label);
    gtk_accessible_update_property(GTK_ACCESSIBLE(remove), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    char *data = g_strdup(cls);
    g_object_set_data_full(G_OBJECT(remove), "i3m-class", data, g_free);
    g_signal_connect(remove, "clicked", G_CALLBACK(remove_clicked), data);
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), remove);
    return row;
}

static GtkWidget *empty_row_new(void)
{
    GtkWidget *row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "No apps yet");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(row), "Add games or remote desktops here, so that they get every key.");
    GtkWidget *icon = gtk_image_new_from_icon_name("preferences-desktop-apps-symbolic");
    gtk_widget_add_css_class(icon, "dim-label");
    gtk_image_set_icon_size(GTK_IMAGE(icon), GTK_ICON_SIZE_LARGE);
    adw_action_row_add_prefix(ADW_ACTION_ROW(row), icon);
    return row;
}

static void apps_follow(gpointer data)
{
    apps_pane *a = data;
    const settings_values *v = &model()->values;
    GString *now = g_string_new(NULL);
    for (int i = 0; i < v->nexclude_apps; i++) g_string_append_printf(now, "%s\n", v->exclude_apps[i]);
    if (a->shown && !strcmp(a->shown, now->str)) {
        g_string_free(now, TRUE);
        return;
    }
    g_free(a->shown);
    a->shown = g_string_free(now, FALSE);
    for (guint i = 0; i < a->rows->len; i++)
        adw_preferences_group_remove(ADW_PREFERENCES_GROUP(a->group), g_ptr_array_index(a->rows, i));
    g_ptr_array_set_size(a->rows, 0);
    for (int i = 0; i < v->nexclude_apps; i++) g_ptr_array_add(a->rows, listed_row_new(v->exclude_apps[i]));
    if (!v->nexclude_apps) g_ptr_array_add(a->rows, empty_row_new());
    for (guint i = 0; i < a->rows->len; i++)
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(a->group), g_ptr_array_index(a->rows, i));
}

/* ---------------------------------------------------------------- adding */

static void add_and_close(GtkWidget *from, const char *cls)
{
    AdwDialog *d = ADW_DIALOG(gtk_widget_get_ancestor(from, ADW_TYPE_DIALOG));
    GtkWidget *parent = d ? adw_dialog_get_child(d) : from;
    if (!add_class(cls)) settings_toast(parent, "The list is full");
    if (d) adw_dialog_close(d);
}

static void open_app_chosen(AdwActionRow *row, gpointer data)
{
    (void)data;
    add_and_close(GTK_WIDGET(row), g_object_get_data(G_OBJECT(row), "i3m-class"));
}

static void typed_class(AdwEntryRow *row, gpointer data)
{
    (void)data;
    g_autofree char *cls = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(row))));
    if (cls[0]) add_and_close(GTK_WIDGET(row), cls);
}

static GtkWidget *open_apps_group_new(void)
{
    GtkWidget *group = settings_group_new("Open now", "Choose a window's app to add it.");
    static char open[MAX_OPEN][128];
    int n = app_open_apps(open, MAX_OPEN), shown = 0;
    for (int i = 0; i < n; i++) {
        if (listed(open[i])) continue;
        GtkWidget *row = app_row_new(open[i], ADW_TYPE_ACTION_ROW);
        gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), TRUE);
        g_object_set_data_full(G_OBJECT(row), "i3m-class", g_strdup(open[i]), g_free);
        g_signal_connect(row, "activated", G_CALLBACK(open_app_chosen), NULL);
        GtkWidget *go = gtk_image_new_from_icon_name("list-add-symbolic");
        gtk_accessible_update_property(GTK_ACCESSIBLE(go), GTK_ACCESSIBLE_PROPERTY_LABEL, "Add", -1);
        adw_action_row_add_suffix(ADW_ACTION_ROW(row), go);
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row);
        shown++;
    }
    if (!shown) {
        GtkWidget *row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), n ? "Every open app is in the list already"
                                                                   : "No other windows are open");
        adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row);
    }
    return group;
}

static GtkWidget *typed_group_new(void)
{
    GtkWidget *group = settings_group_new("By window class", NULL);
    GtkWidget *entry = adw_entry_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(entry), "Window class");
    adw_entry_row_set_show_apply_button(ADW_ENTRY_ROW(entry), TRUE);
    adw_entry_row_set_input_hints(ADW_ENTRY_ROW(entry), GTK_INPUT_HINT_NO_SPELLCHECK);
    g_signal_connect(entry, "apply", G_CALLBACK(typed_class), NULL);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), entry);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(group),
                              settings_caption_new("For an app that is not open: run <tt>xprop WM_CLASS</tt> in a "
                                                   "terminal and click one of its windows. Either name works."));
    return group;
}

static void add_clicked(GtkButton *b, gpointer data)
{
    (void)data;
    AdwDialog *d = adw_dialog_new();
    adw_dialog_set_title(d, "Add an app");
    adw_dialog_set_content_width(d, 440);
    adw_dialog_set_content_height(d, 440);
    GtkWidget *page = adw_preferences_page_new();
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(open_apps_group_new()));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(typed_group_new()));
    GtkWidget *view = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), adw_header_bar_new());
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), page);
    adw_dialog_set_child(d, view);
    adw_dialog_present(d, GTK_WIDGET(b));
}

static GtkWidget *add_button_new(void)
{
    GtkWidget *b = gtk_button_new();
    GtkWidget *content = adw_button_content_new();
    adw_button_content_set_icon_name(ADW_BUTTON_CONTENT(content), "list-add-symbolic");
    adw_button_content_set_label(ADW_BUTTON_CONTENT(content), "Add app…");
    gtk_button_set_child(GTK_BUTTON(b), content);
    gtk_widget_add_css_class(b, "flat");
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    g_signal_connect(b, "clicked", G_CALLBACK(add_clicked), NULL);
    return b;
}

void settings_apps_pane(settings_page *p)
{
    apps_pane *a = g_new0(apps_pane, 1);
    a->rows = g_ptr_array_new();
    a->group = settings_group_new("Turn i3-mouse off in these apps",
                                  "While one of these apps is in front, every key goes to it, even the mouse mode "
                                  "shortcut. Useful for games and remote desktops.");
    g_object_set_data_full(G_OBJECT(a->group), "i3m-apps", a, apps_free);
    adw_preferences_group_set_header_suffix(ADW_PREFERENCES_GROUP(a->group), add_button_new());
    /* not a row: it stays under the list as the rows come and go */
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(a->group),
                              settings_caption_new("Apps are known by their window class. To find an app's class, "
                                                   "run <tt>xprop WM_CLASS</tt> in a terminal and click one of its "
                                                   "windows; either of the two names works."));
    apps_follow(a);
    model_listen_widget(a->group, apps_follow, a);
    GtkWidget *page = adw_preferences_page_new();
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(a->group));
    p->content = page;
}
