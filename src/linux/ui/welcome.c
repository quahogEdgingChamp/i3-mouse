/* The Welcome window: shown on the first run and whenever setup is needed. One
 * card checks the desktop (welcome_checks.c), one shows the keys to try, and
 * the footer has Open at login, Show Help and Done. The C twin of Welcome.swift. */
#include <string.h>

#include "welcome_checks.h"

typedef struct {
    GtkWidget *login, *exec_note, *exec_line, *try_it, *done;
    bool       updating;      /* the model is setting the switch, not the user */
} welcome;

/* ---------------------------------------------------------------- cards */

/* A rounded card with a numbered title, like StepCard in Welcome.swift. */
static GtkWidget *card_new(int number, const char *title, GtkWidget *content)
{
    GtkWidget *card = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_add_css_class(card, "help-card");
    char n[16];
    snprintf(n, sizeof n, "%d", number);
    GtkWidget *num = gtk_label_new(n);
    gtk_widget_add_css_class(num, "step-number");
    gtk_widget_set_valign(num, GTK_ALIGN_START);
    GtkWidget *heading = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(heading), 0);
    gtk_widget_add_css_class(heading, "title-4");
    GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_set_hexpand(column, TRUE);
    gtk_box_append(GTK_BOX(column), heading);
    gtk_box_append(GTK_BOX(column), content);
    gtk_box_append(GTK_BOX(card), num);
    gtk_box_append(GTK_BOX(card), column);
    return card;
}

static char *toggle_chord(void) { return part_activation_chord("normal"); }

/* "move it; hold Shift for faster, Alt for slower", with the modifiers of the config. */
static char *move_text(void)
{
    const settings_values *v = &model()->values;
    GString *s = g_string_new("move it");
    const char *sep = "; hold ";
    if (v->fast_modifier) {
        g_string_append_printf(s, "%s%s for faster", sep, model_modifier_name(v->fast_modifier));
        sep = ", ";
    }
    if (v->slow_modifier) g_string_append_printf(s, "%s%s for slower", !strcmp(sep, ", ") ? ", " : sep,
                                                model_modifier_name(v->slow_modifier));
    return g_string_free(s, FALSE);
}

static GtkWidget *try_new(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    part_key_row(box, part_live_keys(toggle_chord), part_note("mouse mode: a ring circles the pointer"));
    part_key_row(box, part_keys("H J K L"), part_live_text(move_text, true));
    part_key_row(box, part_keys("Space"), part_note("click; F shows labels to jump anywhere"));
    part_key_row(box, part_keys("?"), part_note("every key of the mode you are in"));
    part_key_row(box, part_keys("Esc"), part_note("back to typing"));
    return box;
}

/* ---------------------------------------------------------------- footer */

static void login_toggled(GtkCheckButton *button, gpointer data)
{
    welcome *w = data;
    bool on = gtk_check_button_get_active(button);
    /* follow() putting back what a refused change kept: no new change, and
     * setting it again would clear the error that says why */
    if (!w->updating && on != model_open_at_login()) model_set_open_at_login(on);
}

static void show_help(GtkButton *b, gpointer data)
{
    (void)b; (void)data;
    ui_show(UI_WINDOW_HELP);
}

static void done(GtkButton *b, gpointer data)
{
    (void)data;
    gtk_window_close(GTK_WINDOW(gtk_widget_get_root(GTK_WIDGET(b))));
}

static void follow(gpointer data)
{
    welcome *w = data;
    w->updating = true;
    gtk_check_button_set_active(GTK_CHECK_BUTTON(w->login), model_open_at_login());
    w->updating = false;
    gtk_widget_set_visible(w->exec_note, model_open_at_login() && model_autostart_needs_exec());
    part_code_set(w->exec_line, model_exec_line());
    gtk_button_set_label(GTK_BUTTON(w->done), welcome_checks_blocking() ? "Later" : "Done");
    gtk_widget_set_opacity(w->try_it, model()->problem[0] ? 0.72 : 1);
}

/* i3 does not start login items by itself: say what to add to its config. */
static GtkWidget *exec_note_new(welcome *w)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_box_append(GTK_BOX(box), part_note("i3 does not start login items by itself. Add this line to your i3 "
                                           "config:"));
    w->exec_line = part_code(box, "");
    part_add(box, part_copy_button(w->exec_line));
    return box;
}

static GtkWidget *footer_new(welcome *w)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    w->login = gtk_check_button_new_with_label("Open at login");
    gtk_widget_set_hexpand(w->login, TRUE);
    gtk_widget_set_halign(w->login, GTK_ALIGN_START);
    g_signal_connect(w->login, "toggled", G_CALLBACK(login_toggled), w);
    GtkWidget *help = gtk_button_new_with_label("Show Help");
    g_signal_connect(help, "clicked", G_CALLBACK(show_help), NULL);
    w->done = gtk_button_new_with_label("Done");
    gtk_widget_add_css_class(w->done, "suggested-action");
    g_signal_connect(w->done, "clicked", G_CALLBACK(done), NULL);
    gtk_box_append(GTK_BOX(bar), w->login);
    gtk_box_append(GTK_BOX(bar), help);
    gtk_box_append(GTK_BOX(bar), w->done);
    return bar;
}

/* ---------------------------------------------------------------- the window */

/* The most the cards may take before they scroll: most of the screen, which
 * leaves room for the header bar, the exec note and the footer. */
static int max_content_height(void)
{
    GdkDisplay *d = gdk_display_get_default();
    GListModel *monitors = d ? gdk_display_get_monitors(d) : NULL;
    g_autoptr(GdkMonitor) m = monitors && g_list_model_get_n_items(monitors) ? g_list_model_get_item(monitors, 0) : NULL;
    GdkRectangle r = {.height = 1000};
    if (m) gdk_monitor_get_geometry(m, &r);
    return r.height * 3 / 4;
}

static GtkWidget *header_new(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    GtkWidget *title = gtk_label_new("Welcome to i3-mouse");
    gtk_widget_add_css_class(title, "title-1");
    GtkWidget *subtitle = gtk_label_new("Move the pointer, click, scroll and drag without leaving the keyboard.");
    gtk_label_set_wrap(GTK_LABEL(subtitle), TRUE);
    gtk_label_set_justify(GTK_LABEL(subtitle), GTK_JUSTIFY_CENTER);
    gtk_widget_add_css_class(subtitle, "dim-label");
    gtk_widget_set_margin_bottom(box, 8);
    gtk_box_append(GTK_BOX(box), widget_logo_new(60));
    gtk_box_append(GTK_BOX(box), title);
    gtk_box_append(GTK_BOX(box), subtitle);
    return box;
}

GtkWindow *welcome_window_new(GtkApplication *app)
{
    parts_init();
    welcome *w = g_new0(welcome, 1);
    GtkWindow *window = GTK_WINDOW(adw_application_window_new(app));
    g_object_set_data_full(G_OBJECT(window), "i3m-welcome", w, g_free);
    gtk_window_set_title(window, "Welcome to i3-mouse");
    /* the height the cards need in the state they open in (no compositor and
     * no tray add lines, so does a taken shortcut); ui_set_fixed_size measures it */
    gtk_window_set_default_size(window, 560, -1);

    GtkWidget *content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(content, 28);
    gtk_widget_set_margin_end(content, 28);
    gtk_widget_set_margin_bottom(content, 2);   /* the card's shadow */
    gtk_box_append(GTK_BOX(content), header_new());
    gtk_box_append(GTK_BOX(content), card_new(1, "Check your desktop", welcome_checks_new(window)));
    w->try_it = try_new();
    gtk_box_append(GTK_BOX(content), card_new(2, "Try it", w->try_it));
    w->exec_note = exec_note_new(w);
    gtk_widget_set_margin_start(w->exec_note, 28);
    gtk_widget_set_margin_end(w->exec_note, 28);
    gtk_widget_set_margin_top(w->exec_note, 8);

    /* lines added later (a shortcut taken meanwhile) scroll rather than grow the window */
    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroller), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(scroller), max_content_height());
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), content);
    gtk_widget_set_vexpand(scroller, TRUE);

    GtkWidget *footer = footer_new(w);
    gtk_widget_set_margin_start(footer, 28);
    gtk_widget_set_margin_end(footer, 28);
    gtk_widget_set_margin_top(footer, 12);
    gtk_widget_set_margin_bottom(footer, 22);
    GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(column), scroller);
    gtk_box_append(GTK_BOX(column), w->exec_note);   /* outside the scroller, so it is always in view */
    gtk_box_append(GTK_BOX(column), footer);

    GtkWidget *bar = adw_header_bar_new();
    adw_header_bar_set_show_title(ADW_HEADER_BAR(bar), FALSE);
    GtkWidget *view = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), bar);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), column);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), view);

    follow(w);
    model_listen_widget(GTK_WIDGET(window), follow, w);
    gtk_window_set_default_widget(window, w->done);
    return window;
}
