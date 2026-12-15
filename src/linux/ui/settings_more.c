/* The panes that show and manage things: Keys, Advanced and About. The C
 * twin of KeysPane, AdvancedPane and AboutPane in SettingsMorePanes.swift. */
#include <stdio.h>
#include <string.h>

#include "../../engine.h"
#include "../describe.h"
#include "settings_panes.h"
#include "store.h"
#include "updater.h"

#define MAX_ROWS 160

static void add(GtkWidget *group, GtkWidget *row) { adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row); }

static void open_config(GtkButton *b, gpointer data)
{
    (void)data;
    model_open_config(GTK_WIDGET(b), settings_toast);
}

static void reveal_config(GtkButton *b, gpointer data)
{
    (void)data;
    model_reveal_config(GTK_WIDGET(b), settings_toast);
}

static void reload_config(GtkButton *b, gpointer data)
{
    (void)data;
    settings_reload_config();
    settings_toast(GTK_WIDGET(b), model()->config_error[0] ? "The config has an error" : "Config read again");
}

/* ---------------------------------------------------------------- Keys */

/* The keys of one mode, chosen at the top, grouped as the cheat sheet groups them. */
typedef struct {
    GtkWidget  *page;
    GtkWidget  *picker_box;     /* holds the mode picker, made again when the modes change */
    GPtrArray  *groups;         /* the AdwPreferencesGroups on the page now */
    char        mode[32];       /* the mode shown */
    char       *modes_shown;    /* the modes in the picker, to remake it only on change */
    char       *rows_shown;     /* what the page shows, to rebuild it only on change */
} keys_pane;

static void keys_free(gpointer data)
{
    keys_pane *k = data;
    g_ptr_array_unref(k->groups);
    g_free(k->modes_shown);
    g_free(k->rows_shown);
    g_free(k);
}

static void mode_title(const char *mode, char *out, size_t len)
{
    if (!strcmp(mode, "default")) snprintf(out, len, "Global");
    else describe_mode_title(mode, out, len);
}

static GtkWidget *binding_row_new(const describe_row *r)
{
    GtkWidget *row = adw_action_row_new();
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), r->action);
    const char *keys[DESCRIBE_MAX_KEYS];
    for (int i = 0; i < r->nkeys; i++) keys[i] = r->keys[i];
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_valign(box, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), widget_chords_new(keys, r->nkeys));
    if (r->nmore) {
        char more[32];
        snprintf(more, sizeof more, "+%d more", r->nmore);
        GtkWidget *l = gtk_label_new(more);
        gtk_widget_add_css_class(l, "dim-label");
        gtk_widget_add_css_class(l, "caption");
        gtk_box_append(GTK_BOX(box), l);
    }
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), box);
    return row;
}

static void keys_fill(keys_pane *k, const describe_row *rows, int n)
{
    for (guint i = 0; i < k->groups->len; i++)
        adw_preferences_page_remove(ADW_PREFERENCES_PAGE(k->page), g_ptr_array_index(k->groups, i));
    g_ptr_array_set_size(k->groups, 0);

    GtkWidget *group = NULL;
    const char *current = NULL;
    for (int i = 0; i < n; i++) {
        if (!current || strcmp(current, rows[i].group)) {
            current = rows[i].group;
            group = settings_group_new(current, NULL);
            g_ptr_array_add(k->groups, group);
        }
        add(group, binding_row_new(&rows[i]));
    }
    if (!n) {
        group = settings_group_new(NULL, NULL);
        GtkWidget *row = adw_action_row_new();
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "No keys are bound in this mode.");
        add(group, row);
        g_ptr_array_add(k->groups, group);
    }
    for (guint i = 0; i < k->groups->len; i++)
        adw_preferences_page_add(ADW_PREFERENCES_PAGE(k->page), g_ptr_array_index(k->groups, i));
}

/* Rows of the chosen mode, made again only when what they say changed: a
 * reload, a new mode chosen. Everything else would reset the scrolling. */
static void keys_rows_follow(keys_pane *k)
{
    const config *c = engine_config();
    int mode = c ? config_mode_index(c, k->mode) : -1;
    static describe_row rows[MAX_ROWS];
    int n = mode >= 0 ? describe_rows(c, mode, rows, MAX_ROWS) : 0;
    GString *sig = g_string_new(k->mode);
    for (int i = 0; i < n; i++) {
        g_string_append_printf(sig, "\n%s|%s|%d", rows[i].group, rows[i].action, rows[i].nmore);
        for (int j = 0; j < rows[i].nkeys; j++) g_string_append_printf(sig, "|%s", rows[i].keys[j]);
    }
    if (k->rows_shown && !strcmp(k->rows_shown, sig->str)) {
        g_string_free(sig, TRUE);
        return;
    }
    g_free(k->rows_shown);
    k->rows_shown = g_string_free(sig, FALSE);
    keys_fill(k, rows, n);
}

static void mode_toggled(GObject *o, GParamSpec *p, gpointer data)
{
    (void)p;
    keys_pane *k = data;
    const char *name = adw_toggle_group_get_active_name(ADW_TOGGLE_GROUP(o));
    if (!name || !strcmp(name, k->mode)) return;
    snprintf(k->mode, sizeof k->mode, "%s", name);
    keys_rows_follow(k);
}

static void mode_dropped(GObject *o, GParamSpec *p, gpointer data)
{
    (void)p;
    keys_pane *k = data;
    GtkStringObject *item = gtk_drop_down_get_selected_item(GTK_DROP_DOWN(o));
    const char *name = item ? g_object_get_data(G_OBJECT(item), "i3m-mode") : NULL;
    if (!name || !strcmp(name, k->mode)) return;
    snprintf(k->mode, sizeof k->mode, "%s", name);
    keys_rows_follow(k);
}

/* Segments while the modes fit, a drop-down when someone has made many. */
static GtkWidget *mode_picker_new(keys_pane *k, const config *c)
{
    char title[48];
    if (c->nmodes <= 5) {
        GtkWidget *group = adw_toggle_group_new();
        for (int i = 0; i < c->nmodes; i++) {
            AdwToggle *t = adw_toggle_new();
            mode_title(c->modes[i], title, sizeof title);
            adw_toggle_set_label(t, title);
            adw_toggle_set_name(t, c->modes[i]);
            adw_toggle_group_add(ADW_TOGGLE_GROUP(group), t);
        }
        adw_toggle_group_set_active_name(ADW_TOGGLE_GROUP(group), k->mode);
        gtk_accessible_update_property(GTK_ACCESSIBLE(group), GTK_ACCESSIBLE_PROPERTY_LABEL, "Mode", -1);
        g_signal_connect(group, "notify::active-name", G_CALLBACK(mode_toggled), k);
        return group;
    }
    GtkStringList *list = gtk_string_list_new(NULL);
    guint selected = 0;
    for (int i = 0; i < c->nmodes; i++) {
        mode_title(c->modes[i], title, sizeof title);
        gtk_string_list_append(list, title);
        GObject *item = g_list_model_get_item(G_LIST_MODEL(list), (guint)i);
        g_object_set_data_full(item, "i3m-mode", g_strdup(c->modes[i]), g_free);
        g_object_unref(item);
        if (!strcmp(c->modes[i], k->mode)) selected = (guint)i;
    }
    GtkWidget *drop = gtk_drop_down_new(G_LIST_MODEL(list), NULL);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(drop), selected);
    gtk_accessible_update_property(GTK_ACCESSIBLE(drop), GTK_ACCESSIBLE_PROPERTY_LABEL, "Mode", -1);
    g_signal_connect(drop, "notify::selected-item", G_CALLBACK(mode_dropped), k);
    return drop;
}

static void keys_follow(gpointer data)
{
    keys_pane *k = data;
    const config *c = engine_config();
    if (!c) return;
    if (config_mode_index(c, k->mode) < 0) snprintf(k->mode, sizeof k->mode, "%s", c->modes[0]);
    GString *modes = g_string_new(NULL);
    for (int i = 0; i < c->nmodes; i++) g_string_append_printf(modes, "%s\n", c->modes[i]);
    if (!k->modes_shown || strcmp(k->modes_shown, modes->str)) {
        g_free(k->modes_shown);
        k->modes_shown = g_string_free(modes, FALSE);
        GtkWidget *old = gtk_widget_get_first_child(k->picker_box);
        if (old) gtk_box_remove(GTK_BOX(k->picker_box), old);
        gtk_box_append(GTK_BOX(k->picker_box), mode_picker_new(k, c));
    } else {
        g_string_free(modes, TRUE);
    }
    keys_rows_follow(k);
}

static void open_customizing(GtkButton *b, gpointer data)
{
    (void)b; (void)data;
    ui_show_help("customizing");
}

static GtkWidget *keys_bottom_new(void)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(bar, 12);
    gtk_widget_set_margin_end(bar, 12);
    gtk_widget_set_margin_top(bar, 10);
    gtk_widget_set_margin_bottom(bar, 10);
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    GtkWidget *caption = settings_caption_new("Key bindings live in the config file, in i3 syntax.");
    gtk_widget_set_margin_top(caption, 0);
    gtk_label_set_wrap(GTK_LABEL(caption), FALSE);
    gtk_widget_set_hexpand(caption, FALSE);
    gtk_box_append(GTK_BOX(line), caption);
    GtkWidget *help = gtk_button_new_with_label("Customizing in Help");
    gtk_widget_add_css_class(help, "link");
    gtk_widget_add_css_class(help, "caption");
    gtk_widget_set_valign(help, GTK_ALIGN_BASELINE_CENTER);
    g_signal_connect(help, "clicked", G_CALLBACK(open_customizing), NULL);
    gtk_box_append(GTK_BOX(line), help);
    gtk_box_append(GTK_BOX(bar), line);

    GtkWidget *buttons = settings_button_box_new();
    gtk_widget_set_margin_top(buttons, 0);
    settings_button_new(buttons, "Edit config file", G_CALLBACK(open_config), NULL);
    settings_button_new(buttons, "Show in folder", G_CALLBACK(reveal_config), NULL);
    settings_button_new(buttons, "Reload", G_CALLBACK(reload_config), NULL);
    gtk_box_append(GTK_BOX(bar), buttons);
    return bar;
}

void settings_keys_pane(settings_page *p)
{
    keys_pane *k = g_new0(keys_pane, 1);
    k->groups = g_ptr_array_new();
    snprintf(k->mode, sizeof k->mode, "normal");
    k->page = adw_preferences_page_new();
    g_object_set_data_full(G_OBJECT(k->page), "i3m-keys", k, keys_free);

    k->picker_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_halign(k->picker_box, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_bottom(k->picker_box, 4);
    keys_follow(k);
    model_listen_widget(k->page, keys_follow, k);

    p->top = k->picker_box;
    p->content = k->page;
    p->bottom = keys_bottom_new();
}

/* ---------------------------------------------------------------- Advanced: config file */

typedef struct {
    AdwActionRow *path;
    GtkWidget    *error;        /* a callout, made again when the error changes */
    GtkWidget    *error_box;
    char          error_shown[512];
} config_group;

static void config_follow(gpointer data)
{
    config_group *g = data;
    const app_model *m = model();
    if (m->config_path[0]) {
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g->path), m->config_path);
        adw_action_row_set_subtitle(g->path, "The settings and every key binding, in i3 syntax.");
    } else {
        adw_preferences_row_set_title(ADW_PREFERENCES_ROW(g->path), "Built-in (no file yet)");
        g_autofree char *where = g_strdup_printf("The first change here creates %s.", store_path());
        adw_action_row_set_subtitle(g->path, where);
    }
    gtk_widget_set_visible(g->error_box, m->config_error[0] != 0);
    if (!strcmp(g->error_shown, m->config_error)) return;
    snprintf(g->error_shown, sizeof g->error_shown, "%s", m->config_error);
    if (g->error) gtk_box_remove(GTK_BOX(g->error_box), g->error);
    g->error = NULL;
    if (!m->config_error[0]) return;
    g_autofree char *escaped = g_markup_escape_text(m->config_error, -1);
    g_autofree char *text =
        g_strdup_printf("%s\ni3-mouse keeps the settings that last loaded until it is fixed.", escaped);
    g->error = widget_warning_new("Your config has an error", text);
    gtk_box_append(GTK_BOX(g->error_box), g->error);
}

static void reset_chosen(AdwAlertDialog *d, const char *response, gpointer data)
{
    (void)d;
    if (strcmp(response, "reset")) return;
    bool reset = store_reset_to_defaults();
    model_refresh();
    /* a refusal shows in the error banner already */
    if (reset) settings_toast(data, "Back to the built-in settings; the old file is config.bak");
}

static void reset_clicked(GtkWidget *b, gpointer data)
{
    (void)data;
    AdwDialog *d = adw_alert_dialog_new("Reset all settings?",
                                        "i3-mouse goes back to its built-in settings, including the key bindings. "
                                        "Your current file is kept next to it as config.bak.");
    adw_alert_dialog_add_responses(ADW_ALERT_DIALOG(d), "cancel", "Cancel", "reset", "Reset", NULL);
    adw_alert_dialog_set_response_appearance(ADW_ALERT_DIALOG(d), "reset", ADW_RESPONSE_DESTRUCTIVE);
    adw_alert_dialog_set_default_response(ADW_ALERT_DIALOG(d), "cancel");
    adw_alert_dialog_set_close_response(ADW_ALERT_DIALOG(d), "cancel");
    g_signal_connect(d, "response", G_CALLBACK(reset_chosen), b);
    adw_dialog_present(d, b);
}

static GtkWidget *config_group_new(void)
{
    config_group *g = g_new0(config_group, 1);
    GtkWidget *group = settings_group_new("Config file", NULL);
    g_object_set_data_full(G_OBJECT(group), "i3m-config", g, g_free);

    GtkWidget *path = adw_action_row_new();
    g->path = ADW_ACTION_ROW(path);
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(path), FALSE);
    adw_preferences_row_set_title_selectable(ADW_PREFERENCES_ROW(path), TRUE);
    add(group, path);

    g->error_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_top(g->error_box, 12);
    add(group, g->error_box);

    GtkWidget *buttons = settings_button_box_new();
    settings_button_new(buttons, "Open", G_CALLBACK(open_config), NULL);
    settings_button_new(buttons, "Show in folder", G_CALLBACK(reveal_config), NULL);
    settings_button_new(buttons, "Reload", G_CALLBACK(reload_config), NULL);
    add(group, buttons);

    config_follow(g);
    model_listen_widget(group, config_follow, g);
    return group;
}

/* ---------------------------------------------------------------- Advanced: key viewer */

#define VIEWER_LINES 6

typedef struct {
    AdwSwitchRow *toggle;
    GtkWidget    *list;            /* the recent events, under the switch while viewing */
    GtkLabel     *cells[VIEWER_LINES][3];
    GtkLabel     *empty;
    bool          updating;
} key_viewer;

static void viewer_follow(gpointer data)
{
    key_viewer *v = data;
    bool viewing = model_capture_purpose() == CAPTURE_VIEWING;
    if (adw_switch_row_get_active(v->toggle) != viewing) {
        v->updating = true;
        adw_switch_row_set_active(v->toggle, viewing);
        v->updating = false;
    }
    gtk_widget_set_visible(v->list, viewing);
    if (!viewing) return;
    const capture_event *events;
    int n = model_capture_events(&events);
    gtk_widget_set_visible(GTK_WIDGET(v->empty), n == 0);
    for (int i = 0; i < VIEWER_LINES; i++) {
        char code[32];
        const capture_event *e = i < n ? &events[i] : NULL;
        if (e) snprintf(code, sizeof code, "keycode %d", e->native);
        gtk_label_set_text(v->cells[i][0], e ? e->label : "");
        gtk_label_set_text(v->cells[i][1], e ? (e->down ? "down" : "up") : "");
        gtk_label_set_text(v->cells[i][2], e ? code : "");
        for (int j = 0; j < 3; j++) {
            if (e && !e->down) gtk_widget_add_css_class(GTK_WIDGET(v->cells[i][j]), "dim-label");
            else gtk_widget_remove_css_class(GTK_WIDGET(v->cells[i][j]), "dim-label");
        }
    }
}

static void viewer_switched(GObject *o, GParamSpec *p, gpointer data)
{
    (void)p;
    key_viewer *v = data;
    if (v->updating) return;
    if (adw_switch_row_get_active(ADW_SWITCH_ROW(o))) model_capture_view(GTK_WIDGET(o));
    else model_capture_stop();
}

static GtkLabel *cell_new(GtkWidget *grid, int col, int row, int width)
{
    GtkWidget *l = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_width_chars(GTK_LABEL(l), width);
    gtk_widget_add_css_class(l, "numeric");
    gtk_grid_attach(GTK_GRID(grid), l, col, row, 1, 1);
    return GTK_LABEL(l);
}

static GtkWidget *viewer_list_new(key_viewer *v)
{
    GtkWidget *row = adw_preferences_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Keys pressed, newest first");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);
    gtk_widget_set_margin_top(box, 10);
    gtk_widget_set_margin_bottom(box, 10);
    gtk_widget_set_size_request(box, -1, VIEWER_LINES * 22);
    v->empty = GTK_LABEL(gtk_label_new("Press a key…"));
    gtk_label_set_xalign(v->empty, 0);
    gtk_widget_add_css_class(GTK_WIDGET(v->empty), "dim-label");
    gtk_box_append(GTK_BOX(box), GTK_WIDGET(v->empty));
    GtkWidget *grid = gtk_grid_new();
    gtk_grid_set_column_spacing(GTK_GRID(grid), 16);
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    for (int i = 0; i < VIEWER_LINES; i++) {
        v->cells[i][0] = cell_new(grid, 0, i, 14);
        v->cells[i][1] = cell_new(grid, 1, i, 5);
        v->cells[i][2] = cell_new(grid, 2, i, 12);
        gtk_widget_add_css_class(GTK_WIDGET(v->cells[i][0]), "heading");
    }
    gtk_box_append(GTK_BOX(box), grid);
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    return row;
}

static GtkWidget *viewer_group_new(void)
{
    key_viewer *v = g_new0(key_viewer, 1);
    GtkWidget *group = settings_group_new("Key viewer", NULL);
    g_object_set_data_full(G_OBJECT(group), "i3m-viewer", v, g_free);
    GtkWidget *toggle = adw_switch_row_new();
    v->toggle = ADW_SWITCH_ROW(toggle);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(toggle), "Show keys as you press them");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(toggle), "To find out what your keyboard sends: modifiers, home-row "
                                                        "mods and layers. i3-mouse itself is off while this is on.");
    g_signal_connect(toggle, "notify::active", G_CALLBACK(viewer_switched), v);
    add(group, toggle);
    v->list = viewer_list_new(v);
    add(group, v->list);
    add(group, settings_caption_new("Hold J on a home-row-mods keyboard: Right Shift means holding J, K and L "
                                    "moves the pointer."));
    viewer_follow(v);
    model_listen_widget(group, viewer_follow, v);
    return group;
}

/* ---------------------------------------------------------------- Advanced: diagnostics */

static void copy_diagnostics(GtkButton *b, gpointer data)
{
    (void)data;
    model_copy_diagnostics();
    settings_toast(GTK_WIDGET(b), "Diagnostics copied to the clipboard");
}

static void open_log(GtkButton *b, gpointer data)
{
    (void)data;
    model_open_log(GTK_WIDGET(b), settings_toast);
}

static GtkWidget *diagnostics_group_new(void)
{
    GtkWidget *group = settings_group_new("Diagnostics", NULL);
    GtkWidget *buttons = settings_button_box_new();
    gtk_widget_set_margin_top(buttons, 0);
    settings_button_new(buttons, "Copy diagnostics", G_CALLBACK(copy_diagnostics), NULL);
    GtkWidget *log = settings_button_new(buttons, "Open log", G_CALLBACK(open_log), NULL);
    add(group, buttons);
    const char *path = app_log_path();
    if (!path[0]) {
        gtk_widget_set_sensitive(log, FALSE);
        add(group, settings_caption_new("i3-mouse was started from a terminal, so it writes its log there."));
    } else {
        g_autofree char *escaped = g_markup_escape_text(path, -1);
        g_autofree char *text = g_strdup_printf("The log is <tt>%s</tt>.", escaped);
        add(group, settings_caption_new(text));
    }
    return group;
}

static GtkWidget *reset_group_new(void)
{
    GtkWidget *group = settings_group_new(NULL, NULL);
    GtkWidget *reset = adw_button_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(reset), "Reset all settings…");
    gtk_widget_add_css_class(reset, "destructive-action");
    g_signal_connect(reset, "activated", G_CALLBACK(reset_clicked), NULL);
    add(group, reset);
    return group;
}

void settings_advanced_pane(settings_page *p)
{
    GtkWidget *page = adw_preferences_page_new();
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(config_group_new()));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(viewer_group_new()));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(diagnostics_group_new()));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(reset_group_new()));
    p->content = page;
}

/* ---------------------------------------------------------------- About */

static GtkWidget *label_new(const char *text, const char *css_class)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_justify(GTK_LABEL(l), GTK_JUSTIFY_CENTER);
    if (css_class) gtk_widget_add_css_class(l, css_class);
    return l;
}

/* Updates: what the last check found, and the buttons for it. */
typedef struct {
    GtkWidget *status, *check, *update, *command_box, *command, *automatic;
} update_box;

static void update_follow(gpointer data)
{
    update_box *u = data;
    const updater_status *s = updater();
    gtk_label_set_text(GTK_LABEL(u->status), updater_status_line());
    gtk_widget_set_sensitive(u->check, !updater_busy());
    bool offer = s->version[0] && (s->state == UPDATER_AVAILABLE || s->state == UPDATER_FAILED);
    if (offer) {
        g_autofree char *label = g_strdup_printf(s->method == UPDATER_BY_HAND ? "Get %s" : "Update to %s", s->version);
        gtk_button_set_label(GTK_BUTTON(u->update), label);
    }
    gtk_widget_set_visible(u->update, offer);
    gtk_widget_set_visible(u->command_box, s->command[0] != 0);
    gtk_label_set_text(GTK_LABEL(u->command), s->command);
    if (gtk_check_button_get_active(GTK_CHECK_BUTTON(u->automatic)) != updater_auto())
        gtk_check_button_set_active(GTK_CHECK_BUTTON(u->automatic), updater_auto());
}

static void check_now(GtkButton *b, gpointer data) { (void)b; (void)data; updater_check(); }
static void update_now(GtkButton *b, gpointer data) { (void)b; (void)data; updater_install(); }

static void copy_command(GtkButton *b, gpointer data)
{
    (void)data;
    gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(b)), updater()->command);
    settings_toast(GTK_WIDGET(b), "Copied");
}

static void automatic_toggled(GtkCheckButton *c, gpointer data)
{
    (void)data;
    updater_set_auto(gtk_check_button_get_active(c));
}

static GtkWidget *update_box_new(void)
{
    update_box *u = g_new0(update_box, 1);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    g_object_set_data_full(G_OBJECT(box), "i3m-update", u, g_free);
    gtk_widget_set_margin_top(box, 18);

    u->status = label_new("", "dim-label");
    gtk_label_set_selectable(GTK_LABEL(u->status), TRUE);
    gtk_box_append(GTK_BOX(box), u->status);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_halign(buttons, GTK_ALIGN_CENTER);
    u->check = settings_button_new(buttons, "Check for Updates", G_CALLBACK(check_now), NULL);
    u->update = settings_button_new(buttons, "Update", G_CALLBACK(update_now), NULL);
    gtk_widget_add_css_class(u->update, "suggested-action");
    gtk_box_append(GTK_BOX(box), buttons);

    /* when only a terminal can finish: the command, to copy */
    u->command_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(u->command_box, GTK_ALIGN_CENTER);
    u->command = gtk_label_new("");
    gtk_label_set_selectable(GTK_LABEL(u->command), TRUE);
    gtk_label_set_wrap(GTK_LABEL(u->command), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(u->command), PANGO_WRAP_CHAR);
    gtk_widget_add_css_class(u->command, "monospace");
    gtk_box_append(GTK_BOX(u->command_box), u->command);
    settings_button_new(u->command_box, "Copy", G_CALLBACK(copy_command), NULL);
    gtk_box_append(GTK_BOX(box), u->command_box);

    u->automatic = gtk_check_button_new_with_label("Check for updates automatically");
    gtk_widget_set_halign(u->automatic, GTK_ALIGN_CENTER);
    gtk_check_button_set_active(GTK_CHECK_BUTTON(u->automatic), updater_auto());
    g_signal_connect(u->automatic, "toggled", G_CALLBACK(automatic_toggled), NULL);
    gtk_box_append(GTK_BOX(box), u->automatic);

    update_follow(u);
    model_listen_widget(box, update_follow, u);
    return box;
}

void settings_about_pane(settings_page *p)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(box, 24);
    gtk_widget_set_margin_end(box, 24);
    gtk_widget_set_margin_bottom(box, 24);

    GtkWidget *top = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_vexpand(top, TRUE);
    gtk_widget_set_valign(top, GTK_ALIGN_CENTER);
    GtkWidget *logo = widget_logo_new(96);
    gtk_widget_set_margin_bottom(logo, 8);
    gtk_box_append(GTK_BOX(top), logo);
    gtk_box_append(GTK_BOX(top), label_new("i3-mouse", "title-1"));
    g_autofree char *version = g_strdup_printf("Version %s", app_version());
    GtkWidget *v = label_new(version, "dim-label");
    gtk_label_set_selectable(GTK_LABEL(v), TRUE);
    gtk_box_append(GTK_BOX(top), v);
    GtkWidget *what = label_new("Keyboard control of the pointer, the i3 way.", NULL);
    gtk_widget_set_margin_top(what, 8);
    gtk_box_append(GTK_BOX(top), what);

    GtkWidget *buttons = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_halign(buttons, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(buttons, 14);
    settings_button_new(buttons, "Help", G_CALLBACK(settings_open_help), NULL);
    settings_button_new(buttons, "Welcome window", G_CALLBACK(settings_open_welcome), NULL);
    gtk_box_append(GTK_BOX(top), buttons);
    gtk_box_append(GTK_BOX(top), update_box_new());
    gtk_box_append(GTK_BOX(box), top);

    gtk_box_append(GTK_BOX(box), label_new("Ideas from warpd, keynav and Vimium.", "caption"));
    GtkWidget *license = label_new("Free software under the MIT license.", "caption");
    gtk_widget_add_css_class(license, "dim-label");
    gtk_box_append(GTK_BOX(box), license);
    p->content = box;
}
