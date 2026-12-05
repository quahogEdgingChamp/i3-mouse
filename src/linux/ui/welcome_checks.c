/* The checks of the Welcome window: see welcome_checks.h. */
#include "welcome_checks.h"

#include <stdio.h>
#include <string.h>

#include "../describe.h"

typedef struct {
    GtkWidget *dot, *title, *detail;
} check_row;

typedef struct {
    GtkWindow *window;
    check_row  session, shortcut, overlay, tray;
    GtkWidget *taken;            /* what the shortcut row adds while the shortcut is taken */
    GtkWidget *record, *message, *i3_line;
    char       problem[160];     /* why the last recorded shortcut was refused */
} checks;

bool welcome_checks_blocking(void) { return model()->problem[0] || model_activation_taken(); }

/* ---------------------------------------------------------------- the shortcut to record */

static const keyid RESERVED_WITH_CTRL[] = {KEY_Q, KEY_W, KEY_TAB, KEY_SPACE, KEY_C, KEY_V, KEY_X, KEY_Z, KEY_A};

/* The mode shortcut works everywhere, so it must not type text, take a
 * shortcut every app uses or clash with the other mode shortcut; and it must
 * be one nobody else has grabbed. The rules of the Settings window. */
static const char *shortcut_problem(keyid key, unsigned mods, char *buffer, size_t len)
{
    char chord[64];
    describe_chord(key, mods, chord, sizeof chord);
    bool function_key = key >= KEY_F1 && key <= KEY_F12;
    if (!(mods & (MOD_SUPER | MOD_CTRL)) && !function_key)
        return "Use Super or Ctrl in it (Alt and Shift alone type characters), or an F key.";
    for (size_t i = 0; i < G_N_ELEMENTS(RESERVED_WITH_CTRL); i++) {
        if (mods != MOD_CTRL || key != RESERVED_WITH_CTRL[i]) continue;
        snprintf(buffer, len, "%s belongs to every app. Pick another.", chord);
        return buffer;
    }
    keyid hint_key;
    unsigned hint_mods;
    if (model_activation("hint", &hint_key, &hint_mods) && hint_key == key && hint_mods == mods) {
        snprintf(buffer, len, "%s already starts hint mode.", chord);
        return buffer;
    }
    if (!app_chord_free(key, mods)) {
        snprintf(buffer, len, "%s is used by another program too.", chord);
        return buffer;
    }
    return NULL;
}

static void recorded(keyid key, unsigned mods, gpointer data)
{
    checks *c = data;
    char buffer[sizeof c->problem];
    const char *problem = shortcut_problem(key, mods, buffer, sizeof buffer);
    snprintf(c->problem, sizeof c->problem, "%s", problem ? problem : "");
    if (problem) model_changed();
    else model_set_shortcut("$toggle", key, mods);
}

static void record_clicked(GtkButton *button, gpointer data)
{
    (void)button;
    checks *c = data;
    if (model_capture_purpose() == CAPTURE_RECORDING) {
        model_capture_stop();
        return;
    }
    c->problem[0] = 0;
    model_capture_record(GTK_WIDGET(c->window), recorded, c);
}

/* What to put in the i3 config so that i3 starts mouse mode with the same keys. */
static char *i3_binding(void)
{
    keyid key;
    unsigned mods;
    if (!model_activation("normal", &key, &mods)) return g_strdup("bindsym $mod+m exec --no-startup-id i3-mouse --mode normal");
    GString *chord = g_string_new(NULL);
    if (mods & MOD_SUPER) g_string_append(chord, "$mod+");
    if (mods & MOD_CTRL) g_string_append(chord, "Ctrl+");
    if (mods & MOD_ALT) g_string_append(chord, "Mod1+");
    if (mods & MOD_SHIFT) g_string_append(chord, "Shift+");
    g_string_append(chord, key_name(key));
    char *line = g_strdup_printf("bindsym %s exec --no-startup-id i3-mouse --mode normal", chord->str);
    g_string_free(chord, TRUE);
    return line;
}

/* ---------------------------------------------------------------- rows */

static GtkWidget *row_new(check_row *r)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    r->dot = widget_status_dot_new(MODEL_READY);
    gtk_widget_set_valign(r->dot, GTK_ALIGN_START);
    gtk_widget_set_margin_top(r->dot, 6);
    GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 1);
    gtk_widget_set_hexpand(column, TRUE);
    r->title = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(r->title), 0);
    gtk_label_set_wrap(GTK_LABEL(r->title), TRUE);
    gtk_widget_add_css_class(r->title, "heading");
    r->detail = part_note(NULL);
    gtk_widget_remove_css_class(r->detail, "help-body");
    gtk_box_append(GTK_BOX(column), r->title);
    gtk_box_append(GTK_BOX(column), r->detail);
    gtk_box_append(GTK_BOX(row), r->dot);
    gtk_box_append(GTK_BOX(row), column);
    return row;
}

static void show_row(check_row *r, model_status_kind kind, const char *title, const char *detail)
{
    widget_status_dot_set(r->dot, kind);
    gtk_label_set_text(GTK_LABEL(r->title), title);
    gtk_label_set_markup(GTK_LABEL(r->detail), detail);
}

/* ---------------------------------------------------------------- following the model */

static void follow_session(checks *c)
{
    const char *problem = model()->problem;
    if (!problem[0]) {
        show_row(&c->session, MODEL_READY, "X11 session", "i3-mouse can read your keys and move the pointer.");
        return;
    }
    show_row(&c->session, MODEL_PROBLEM, problem,
             strstr(problem, "Wayland") ? "Log out and choose an X11 session, such as i3, at the login screen."
                                        : "Run <tt>i3-mouse --doctor</tt> in a terminal to see what is wrong.");
}

static void follow_shortcut(checks *c)
{
    g_autofree char *chord = part_activation_chord("normal");
    bool blocked = model()->problem[0], taken = !blocked && model_activation_taken();
    g_autofree char *title = NULL;
    if (blocked) {
        show_row(&c->shortcut, MODEL_PAUSED, "Mouse mode shortcut", "It is checked as soon as i3-mouse can run.");
    } else if (!taken) {
        title = g_strdup_printf("%s is free", chord);
        show_row(&c->shortcut, MODEL_READY, title, "Press it to start mouse mode.");
    } else {
        title = g_strdup_printf("%s is used by another program", chord);
        bool editable = model_can_edit_shortcut("$toggle");
        show_row(&c->shortcut, MODEL_ATTENTION, title,
                 editable ? "Probably an i3 binding. Record another shortcut, or leave i3's binding and let it start "
                            "mouse mode:"
                          : "Probably an i3 binding. Change the shortcut in your config file, or leave i3's binding and "
                            "let it start mouse mode:");
        gtk_widget_set_visible(c->record, editable);
    }
    gtk_widget_set_visible(c->taken, taken);
    gtk_button_set_label(GTK_BUTTON(c->record), model_capture_purpose() == CAPTURE_RECORDING
                                                    ? "Press the new shortcut… (Esc cancels)" : "Record another shortcut");
    gtk_label_set_text(GTK_LABEL(c->message), c->problem);
    gtk_widget_set_visible(c->message, c->problem[0] != 0);
    g_autofree char *line = i3_binding();
    part_code_set(c->i3_line, line);
}

static void follow_overlay(checks *c)
{
    if (model()->compositor)
        show_row(&c->overlay, MODEL_READY, "A compositor is running",
                 "The ring, the hints and the grid are drawn see-through.");
    else
        show_row(&c->overlay, MODEL_ATTENTION, "No compositor is running",
                 "The overlay works, but it is cut to shape and the grid is not dimmed. Start a compositor such as "
                 "<b>picom</b> for the full look.");
}

static void follow_tray(checks *c)
{
    if (!model()->prefs.show_tray)
        show_row(&c->tray, MODEL_PAUSED, "The tray icon is turned off",
                 "You can turn it on in Settings. i3-mouse works without it.");
    else if (model()->tray_available)
        show_row(&c->tray, MODEL_READY, "The tray icon is visible", "Click it for the mode, Settings and Help.");
    else
        show_row(&c->tray, MODEL_ATTENTION, "No tray was found",
                 "i3bar needs a bridge such as <b>snixembed</b>, and GNOME needs the AppIndicator extension. "
                 "i3-mouse works without it.");
}

static void follow(gpointer data)
{
    checks *c = data;
    follow_session(c);
    follow_shortcut(c);
    follow_overlay(c);
    follow_tray(c);
}

/* ---------------------------------------------------------------- the card */

static GtkWidget *taken_new(checks *c)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    c->record = gtk_button_new_with_label("Record another shortcut");
    gtk_widget_set_halign(c->record, GTK_ALIGN_START);
    g_signal_connect(c->record, "clicked", G_CALLBACK(record_clicked), c);
    c->message = part_note(NULL);
    gtk_widget_add_css_class(c->message, "warning");
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    c->i3_line = part_code(line, "");
    part_code_wrap(c->i3_line);
    gtk_box_append(GTK_BOX(line), part_copy_button(c->i3_line));
    gtk_box_append(GTK_BOX(box), c->record);
    gtk_box_append(GTK_BOX(box), c->message);
    gtk_box_append(GTK_BOX(box), part_note("Add the line to your i3 config instead:"));
    gtk_box_append(GTK_BOX(box), line);
    return box;
}

GtkWidget *welcome_checks_new(GtkWindow *window)
{
    checks *c = g_new0(checks, 1);
    c->window = window;
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 9);
    g_object_set_data_full(G_OBJECT(box), "i3m-checks", c, g_free);
    gtk_box_append(GTK_BOX(box), row_new(&c->session));
    GtkWidget *shortcut = row_new(&c->shortcut);
    c->taken = taken_new(c);
    gtk_widget_set_margin_start(c->taken, 21);   /* under the text, not under the dot */
    gtk_box_append(GTK_BOX(box), shortcut);
    gtk_box_append(GTK_BOX(box), c->taken);
    gtk_box_append(GTK_BOX(box), row_new(&c->overlay));
    gtk_box_append(GTK_BOX(box), row_new(&c->tray));
    follow(c);
    model_listen_widget(box, follow, c);
    return box;
}
