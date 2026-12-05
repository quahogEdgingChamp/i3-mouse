/* The Settings window: a sidebar of the nine panes, and the pane itself under
 * a header bar with its name, usually an AdwPreferencesPage, with "Restore
 * defaults" at the bottom where the pane has settings to restore. The C twin
 * of SettingsView.swift and PaneFrame in SettingsComponents.swift; the panes
 * are in settings_general.c, settings_values.c, settings_apps.c and
 * settings_more.c. */
#include <string.h>

#include "../../engine.h"
#include "settings_panes.h"
#include "store.h"

static const struct {
    const char *title, *icon;
    void (*build)(settings_page *p);
} PANES[PANE_COUNT] = {
    [PANE_GENERAL] = {"General", "emblem-system-symbolic", settings_general_pane},
    [PANE_MOVEMENT] = {"Movement", "input-mouse-symbolic", settings_movement_pane},
    [PANE_SCROLLING] = {"Scrolling", "object-flip-vertical-symbolic", settings_scrolling_pane},
    [PANE_HINTS] = {"Hints", "insert-text-symbolic", settings_hints_pane},
    [PANE_APPEARANCE] = {"Appearance", "preferences-desktop-appearance-symbolic", settings_appearance_pane},
    [PANE_KEYS] = {"Keys", "input-keyboard-symbolic", settings_keys_pane},
    [PANE_APPS] = {"Apps", "preferences-desktop-apps-symbolic", settings_apps_pane},
    [PANE_ADVANCED] = {"Advanced", "preferences-system-symbolic", settings_advanced_pane},
    [PANE_ABOUT] = {"About", "help-about-symbolic", settings_about_pane},
};

/* The window's own state, kept on the window. */
typedef struct {
    GtkWidget         *sidebar;
    GtkStack          *stack;
    AdwNavigationPage *content;
    AdwToastOverlay   *toasts;
    GtkWidget         *panes[PANE_COUNT];   /* built when first shown */
    settings_pane      current;             /* PANE_COUNT before the first */
} settings_win;

static settings_win *win_of(GtkWindow *w) { return g_object_get_data(G_OBJECT(w), "i3m-settings"); }

/* ---------------------------------------------------------------- the frame around a pane */

static void restore_clicked(GtkButton *b, gpointer data)
{
    (void)b;
    const settings_page *p = data;
    model_restore(p->restore, p->nrestore);
}

static GtkWidget *restore_bar_new(settings_page *p)
{
    GtkWidget *bar = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_margin_start(bar, 12);
    gtk_widget_set_margin_end(bar, 12);
    gtk_widget_set_margin_top(bar, 8);
    gtk_widget_set_margin_bottom(bar, 8);
    GtkWidget *button = gtk_button_new_with_label("Restore defaults");
    gtk_widget_set_hexpand(button, TRUE);
    gtk_widget_set_halign(button, GTK_ALIGN_END);
    gtk_widget_set_tooltip_text(button, "Puts this pane's settings back to the built-in values");
    settings_page *copy = g_memdup2(p, sizeof *p);
    g_object_set_data_full(G_OBJECT(button), "i3m-page", copy, g_free);
    g_signal_connect(button, "clicked", G_CALLBACK(restore_clicked), copy);
    gtk_box_append(GTK_BOX(bar), button);
    return bar;
}

/* A refused save (the result would not parse, the file is not writable) shows
 * in a banner over the pane until the next change succeeds or it is dismissed. */
static void banner_follow(gpointer data)
{
    AdwBanner *banner = data;
    const char *error = model()->write_error;
    if (error[0]) adw_banner_set_title(banner, error);
    adw_banner_set_revealed(banner, error[0] != 0);
}

static void banner_dismissed(AdwBanner *banner, gpointer data)
{
    (void)banner; (void)data;
    model_set_write_error("");
}

static GtkWidget *error_banner_new(void)
{
    GtkWidget *banner = adw_banner_new("");
    adw_banner_set_use_markup(ADW_BANNER(banner), FALSE);
    adw_banner_set_button_label(ADW_BANNER(banner), "Dismiss");
    gtk_widget_add_css_class(banner, "i3m-error-banner");
    g_signal_connect(banner, "button-clicked", G_CALLBACK(banner_dismissed), NULL);
    banner_follow(banner);
    model_listen_widget(banner, banner_follow, banner);
    return banner;
}

static GtkWidget *pane_new(settings_pane pane)
{
    settings_page p = {0};
    PANES[pane].build(&p);

    GtkWidget *view = adw_toolbar_view_new();
    GtkWidget *header = adw_header_bar_new();
    adw_header_bar_set_title_widget(ADW_HEADER_BAR(header), adw_window_title_new(PANES[pane].title, NULL));
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), header);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), error_banner_new());
    if (p.top) adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), p.top);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), p.content);
    GtkWidget *bottom = p.bottom ? p.bottom : p.nrestore ? restore_bar_new(&p) : NULL;
    if (bottom) {
        adw_toolbar_view_add_bottom_bar(ADW_TOOLBAR_VIEW(view), bottom);
        adw_toolbar_view_set_bottom_bar_style(ADW_TOOLBAR_VIEW(view), ADW_TOOLBAR_RAISED_BORDER);
    }
    return view;
}

/* ---------------------------------------------------------------- choosing a pane */

static void show_pane(settings_win *s, settings_pane pane)
{
    if (!s->panes[pane]) {
        s->panes[pane] = pane_new(pane);
        gtk_stack_add_named(s->stack, s->panes[pane], model_pane_name(pane));
    }
    gtk_stack_set_visible_child(s->stack, s->panes[pane]);
    adw_navigation_page_set_title(s->content, PANES[pane].title);
    if (s->current != PANE_COUNT && s->current != pane) {
        /* a recording or the key viewer belongs to the pane that started it,
         * and so does the message of a refused change */
        model_capture_stop();
        model_set_write_error("");
    }
    s->current = pane;
    model_set_settings_pane(pane);
}

static void sidebar_chose(const char *id, gpointer data)
{
    settings_pane pane = model_pane_from_name(id);
    if (pane != PANE_COUNT) show_pane(data, pane);
}

static GtkWidget *sidebar_page_new(settings_win *s)
{
    s->sidebar = widget_sidebar_new(sidebar_chose, s);
    for (int i = 0; i < PANE_COUNT; i++)
        widget_sidebar_add(s->sidebar, model_pane_name((settings_pane)i), PANES[i].icon, PANES[i].title);
    gtk_accessible_update_property(GTK_ACCESSIBLE(s->sidebar), GTK_ACCESSIBLE_PROPERTY_LABEL, "Settings panes", -1);

    GtkWidget *scroll = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll), s->sidebar);
    GtkWidget *view = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), adw_header_bar_new());
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), scroll);
    return GTK_WIDGET(adw_navigation_page_new(view, "i3-mouse"));
}

/* The look of the parts only this window has, next to resources/style.css. */
static const char CSS[] =
    ".i3m-copy-line { padding: 6px 6px 6px 12px; border-radius: 8px;"
    "  background-color: alpha(currentColor, 0.06); box-shadow: inset 0 0 0 1px alpha(currentColor, 0.1); }"
    ".i3m-error-banner > revealer > widget {"
    "  background-color: color-mix(in srgb, var(--error-bg-color) 22%, var(--window-bg-color)); }";

static void load_css(void)
{
    static bool done;
    GdkDisplay *display = gdk_display_get_default();
    if (done || !display) return;
    done = true;
    GtkCssProvider *css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, CSS);
    gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(css),
                                               GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(css);
}

GtkWindow *settings_window_new(GtkApplication *app)
{
    load_css();
    GtkWindow *w = GTK_WINDOW(adw_application_window_new(app));
    gtk_window_set_title(w, "i3-mouse Settings");
    gtk_window_set_default_size(w, 780, 560);
    settings_win *s = g_new0(settings_win, 1);
    s->current = PANE_COUNT;
    g_object_set_data_full(G_OBJECT(w), "i3m-settings", s, g_free);

    s->stack = GTK_STACK(gtk_stack_new());
    s->content = adw_navigation_page_new(GTK_WIDGET(s->stack), "General");
    GtkWidget *split = adw_navigation_split_view_new();
    AdwNavigationSplitView *sv = ADW_NAVIGATION_SPLIT_VIEW(split);
    adw_navigation_split_view_set_sidebar(sv, ADW_NAVIGATION_PAGE(sidebar_page_new(s)));
    adw_navigation_split_view_set_content(sv, s->content);
    adw_navigation_split_view_set_min_sidebar_width(sv, 200);
    adw_navigation_split_view_set_max_sidebar_width(sv, 200);

    s->toasts = ADW_TOAST_OVERLAY(adw_toast_overlay_new());
    adw_toast_overlay_set_child(s->toasts, split);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(w), GTK_WIDGET(s->toasts));
    settings_window_select(w, model()->prefs.settings_pane);
    return w;
}

void settings_window_select(GtkWindow *settings, settings_pane pane)
{
    settings_win *s = win_of(settings);
    if (!s || pane >= PANE_COUNT) return;
    widget_sidebar_select(s->sidebar, model_pane_name(pane));
}

/* ---------------------------------------------------------------- parts the panes share */

GtkWidget *settings_group_new(const char *title, const char *description)
{
    GtkWidget *g = adw_preferences_group_new();
    if (title) adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(g), title);
    if (description) adw_preferences_group_set_description(ADW_PREFERENCES_GROUP(g), description);
    return g;
}

GtkWidget *settings_caption_new(const char *markup)
{
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), markup);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_add_css_class(l, "caption");
    gtk_widget_add_css_class(l, "dim-label");
    gtk_widget_set_margin_top(l, 8);
    gtk_widget_set_margin_start(l, 2);
    return l;
}

GtkWindow *settings_window_of(GtkWidget *w)
{
    GtkRoot *root = gtk_widget_get_root(w);
    return GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : NULL;
}

void settings_toast(GtkWidget *any, const char *text)
{
    GtkWindow *w = settings_window_of(any);
    settings_win *s = w ? win_of(w) : NULL;
    if (s) adw_toast_overlay_add_toast(s->toasts, adw_toast_new(text));
}

static void copy_clicked(GtkButton *b, gpointer data)
{
    GtkLabel *label = data;
    gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(b)), gtk_label_get_text(label));
    settings_toast(GTK_WIDGET(b), "Copied to the clipboard");
}

GtkWidget *settings_copy_line_new(const char *text)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(box, "i3m-copy-line");
    GtkWidget *label = gtk_label_new(text);
    gtk_label_set_selectable(GTK_LABEL(label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_widget_add_css_class(label, "monospace");
    /* a command broken over two lines reads as two: a long one scrolls instead */
    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(scroller), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), label);
    gtk_widget_set_hexpand(scroller, TRUE);
    gtk_widget_set_valign(scroller, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(box), scroller);

    GtkWidget *button = gtk_button_new_with_label("Copy");
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(button, "Copies the line to the clipboard");
    g_signal_connect(button, "clicked", G_CALLBACK(copy_clicked), label);
    gtk_box_append(GTK_BOX(box), button);
    g_object_set_data(G_OBJECT(box), "i3m-label", label);
    return box;
}

void settings_copy_line_set(GtkWidget *line, const char *text)
{
    GtkLabel *label = g_object_get_data(G_OBJECT(line), "i3m-label");
    if (label && strcmp(gtk_label_get_text(label), text)) gtk_label_set_text(label, text);
}

GtkWidget *settings_button_box_new(void)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_top(box, 12);
    return box;
}

GtkWidget *settings_button_new(GtkWidget *box, const char *label, GCallback clicked, gpointer data)
{
    GtkWidget *b = gtk_button_new_with_label(label);
    g_signal_connect(b, "clicked", clicked, data);
    gtk_box_append(GTK_BOX(box), b);
    return b;
}

void settings_reload_config(void)
{
    /* what was just changed goes first, or reading the file would undo it */
    store_flush();
    engine_reload();
    model_refresh();
}

void settings_open_help(GtkButton *b, gpointer data)
{
    (void)b; (void)data;
    ui_show(UI_WINDOW_HELP);
}

void settings_open_welcome(GtkButton *b, gpointer data)
{
    (void)b; (void)data;
    ui_show(UI_WINDOW_WELCOME);
}
