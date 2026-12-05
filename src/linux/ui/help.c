/* The Help window: a sidebar of topics with a search field above it, and a
 * readable page for each topic. The pages are in help_pages.c, help_keys.c and
 * help_guides.c, the parts they are made of in help_parts.c. The C twin of
 * HelpView.swift. */
#include <string.h>

#include "help_pages.h"

#define PAGE_WIDTH   676     /* a 620 point column and 28 points around it, as on the Mac */
#define MIN_WIDTH    640
#define MIN_HEIGHT   460

typedef struct {
    GtkWidget         *search, *list, *sidebar_stack, *empty_label, *pages;
    AdwNavigationPage *content;
    GtkWidget         *scroller[HELP_TOPIC_COUNT];
    GtkWidget         *page[HELP_TOPIC_COUNT];
} help;

/* The topic on show the next time the window opens: Help keeps it while the app runs. */
static const char *last_topic = "getting-started";

static int topic_index(const char *id)
{
    for (int i = 0; id && i < HELP_TOPIC_COUNT; i++)
        if (!strcmp(HELP_TOPICS[i].id, id)) return i;
    return -1;
}

/* ---------------------------------------------------------------- showing a topic */

static void show_topic(const char *id, gpointer data)
{
    help *h = data;
    int i = topic_index(id);
    if (i < 0) return;
    last_topic = HELP_TOPICS[i].id;
    gtk_stack_set_visible_child(GTK_STACK(h->pages), h->scroller[i]);
    adw_navigation_page_set_title(h->content, HELP_TOPICS[i].title);
    GtkAdjustment *top = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(h->scroller[i]));
    gtk_adjustment_set_value(top, gtk_adjustment_get_lower(top));
}

static GtkWidget *scroller_new(GtkWidget *page)
{
    gtk_widget_set_margin_top(page, 8);
    gtk_widget_set_margin_bottom(page, 28);
    gtk_widget_set_margin_start(page, 28);
    gtk_widget_set_margin_end(page, 28);
    AdwClamp *clamp = ADW_CLAMP(adw_clamp_new());
    adw_clamp_set_maximum_size(clamp, PAGE_WIDTH);
    adw_clamp_set_tightening_threshold(clamp, MIN_WIDTH / 2);
    adw_clamp_set_child(clamp, page);
    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), GTK_WIDGET(clamp));
    return scroller;
}

/* ---------------------------------------------------------------- search */

/* Every word typed must be somewhere in the title, the keywords or the page,
 * whatever the case. */
static bool matches(const help *h, int topic, char **words)
{
    g_autofree char *page = part_collect_text(h->page[topic]);
    g_autofree char *all = g_strjoin(" ", HELP_TOPICS[topic].title, HELP_TOPICS[topic].keywords, page, NULL);
    g_autofree char *hay = g_utf8_casefold(all, -1);
    for (int i = 0; words[i]; i++)
        if (!strstr(hay, words[i])) return false;
    return true;
}

static bool row_visible(const help *h, int topic)
{
    return gtk_widget_get_visible(GTK_WIDGET(gtk_list_box_get_row_at_index(GTK_LIST_BOX(h->list), topic)));
}

static void search_changed(GtkSearchEntry *entry, gpointer data)
{
    help *h = data;
    g_autofree char *typed = g_strstrip(g_strdup(gtk_editable_get_text(GTK_EDITABLE(entry))));
    g_autofree char *query = g_utf8_casefold(typed, -1);
    g_auto(GStrv) words = g_strsplit_set(query, " \t", -1);
    int first = -1;
    for (int i = 0; i < HELP_TOPIC_COUNT; i++) {
        bool match = !query[0] || matches(h, i, words);
        widget_sidebar_set_row_visible(h->list, HELP_TOPICS[i].id, match);
        if (match && first < 0) first = i;
    }
    gtk_stack_set_visible_child_name(GTK_STACK(h->sidebar_stack), first < 0 ? "empty" : "list");
    if (first < 0) {
        g_autofree char *text = g_strdup_printf("No topics match “%s”.", gtk_editable_get_text(GTK_EDITABLE(entry)));
        gtk_label_set_text(GTK_LABEL(h->empty_label), text);
        return;
    }
    int shown = topic_index(widget_sidebar_selected(h->list));
    if (shown < 0 || !row_visible(h, shown)) widget_sidebar_select(h->list, HELP_TOPICS[first].id);
}

/* The arrow keys in the search field move through the matches. */
static void step_match(help *h, int step)
{
    for (int i = topic_index(widget_sidebar_selected(h->list)) + step; i >= 0 && i < HELP_TOPIC_COUNT; i += step) {
        if (!row_visible(h, i)) continue;
        widget_sidebar_select(h->list, HELP_TOPICS[i].id);
        return;
    }
}

static void next_match(GtkSearchEntry *e, gpointer data) { (void)e; step_match(data, 1); }
static void previous_match(GtkSearchEntry *e, gpointer data) { (void)e; step_match(data, -1); }

/* Enter takes you to the topics, to move on with the arrow keys. */
static void search_activated(GtkSearchEntry *e, gpointer data)
{
    (void)e;
    gtk_widget_grab_focus(((help *)data)->list);
}

static void search_stopped(GtkSearchEntry *e, gpointer data)
{
    (void)data;
    gtk_editable_set_text(GTK_EDITABLE(e), "");
}

static gboolean focus_search(GtkWidget *widget, GVariant *args, gpointer data)
{
    (void)widget; (void)args;
    gtk_widget_grab_focus(((help *)data)->search);
    return TRUE;
}

/* ---------------------------------------------------------------- the window */

static GtkWidget *sidebar_new(help *h)
{
    h->search = gtk_search_entry_new();
    gtk_search_entry_set_placeholder_text(GTK_SEARCH_ENTRY(h->search), "Search help");
    gtk_widget_set_margin_start(h->search, 10);
    gtk_widget_set_margin_end(h->search, 10);
    gtk_widget_set_margin_bottom(h->search, 6);
    g_signal_connect(h->search, "search-changed", G_CALLBACK(search_changed), h);
    g_signal_connect(h->search, "next-match", G_CALLBACK(next_match), h);
    g_signal_connect(h->search, "previous-match", G_CALLBACK(previous_match), h);
    g_signal_connect(h->search, "activate", G_CALLBACK(search_activated), h);
    g_signal_connect(h->search, "stop-search", G_CALLBACK(search_stopped), h);

    h->list = widget_sidebar_new(show_topic, h);
    gtk_widget_set_margin_start(h->list, 6);
    gtk_widget_set_margin_end(h->list, 6);
    gtk_widget_set_margin_bottom(h->list, 6);
    for (int i = 0; i < HELP_TOPIC_COUNT; i++)
        widget_sidebar_add(h->list, HELP_TOPICS[i].id, HELP_TOPICS[i].icon, HELP_TOPICS[i].title);
    GtkWidget *scroller = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroller), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroller), h->list);

    GtkWidget *empty = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_valign(empty, GTK_ALIGN_CENTER);
    GtkWidget *icon = gtk_image_new_from_icon_name("system-search-symbolic");
    gtk_image_set_pixel_size(GTK_IMAGE(icon), 24);
    gtk_widget_add_css_class(icon, "dim-label");
    h->empty_label = gtk_label_new(NULL);
    gtk_label_set_wrap(GTK_LABEL(h->empty_label), TRUE);
    gtk_label_set_justify(GTK_LABEL(h->empty_label), GTK_JUSTIFY_CENTER);
    gtk_widget_add_css_class(h->empty_label, "dim-label");
    gtk_widget_set_margin_start(h->empty_label, 16);
    gtk_widget_set_margin_end(h->empty_label, 16);
    gtk_box_append(GTK_BOX(empty), icon);
    gtk_box_append(GTK_BOX(empty), h->empty_label);

    h->sidebar_stack = gtk_stack_new();
    gtk_stack_add_named(GTK_STACK(h->sidebar_stack), scroller, "list");
    gtk_stack_add_named(GTK_STACK(h->sidebar_stack), empty, "empty");
    gtk_widget_set_vexpand(h->sidebar_stack, TRUE);

    GtkWidget *column = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(column), h->search);
    gtk_box_append(GTK_BOX(column), h->sidebar_stack);
    GtkWidget *view = adw_toolbar_view_new();
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), adw_header_bar_new());
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), column);
    return GTK_WIDGET(adw_navigation_page_new(view, "Help"));
}

static GtkWidget *content_new(help *h)
{
    h->pages = gtk_stack_new();
    gtk_stack_set_transition_type(GTK_STACK(h->pages), GTK_STACK_TRANSITION_TYPE_CROSSFADE);
    gtk_stack_set_transition_duration(GTK_STACK(h->pages), 120);
    /* the window is as wide as the page on show needs, not the widest page */
    gtk_stack_set_hhomogeneous(GTK_STACK(h->pages), FALSE);
    gtk_stack_set_vhomogeneous(GTK_STACK(h->pages), FALSE);
    for (int i = 0; i < HELP_TOPIC_COUNT; i++) {
        h->page[i] = part_page_new(HELP_TOPICS[i].icon, HELP_TOPICS[i].title);
        HELP_TOPICS[i].build(h->page[i]);
        h->scroller[i] = scroller_new(h->page[i]);
        gtk_stack_add_named(GTK_STACK(h->pages), h->scroller[i], HELP_TOPICS[i].id);
    }
    GtkWidget *view = adw_toolbar_view_new();
    GtkWidget *bar = adw_header_bar_new();
    adw_header_bar_set_show_title(ADW_HEADER_BAR(bar), FALSE);
    adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), bar);
    adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), h->pages);
    h->content = adw_navigation_page_new(view, HELP_TOPICS[0].title);
    return GTK_WIDGET(h->content);
}

GtkWindow *help_window_new(GtkApplication *app)
{
    parts_init();
    help *h = g_new0(help, 1);
    GtkWindow *w = GTK_WINDOW(adw_application_window_new(app));
    g_object_set_data_full(G_OBJECT(w), "i3m-help", h, g_free);
    gtk_window_set_title(w, "i3-mouse Help");
    gtk_window_set_default_size(w, 820, 620);
    gtk_widget_set_size_request(GTK_WIDGET(w), MIN_WIDTH, MIN_HEIGHT);

    AdwNavigationPage *sidebar = ADW_NAVIGATION_PAGE(sidebar_new(h));
    AdwNavigationPage *content = ADW_NAVIGATION_PAGE(content_new(h));
    AdwNavigationSplitView *split = ADW_NAVIGATION_SPLIT_VIEW(adw_navigation_split_view_new());
    adw_navigation_split_view_set_sidebar(split, sidebar);
    adw_navigation_split_view_set_content(split, content);
    adw_navigation_split_view_set_min_sidebar_width(split, 200);
    adw_navigation_split_view_set_max_sidebar_width(split, 260);
    adw_navigation_split_view_set_sidebar_width_fraction(split, 0.26);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(w), GTK_WIDGET(split));

    GtkShortcutController *keys = GTK_SHORTCUT_CONTROLLER(gtk_shortcut_controller_new());
    gtk_shortcut_controller_add_shortcut(keys, gtk_shortcut_new(gtk_keyval_trigger_new(GDK_KEY_f, GDK_CONTROL_MASK),
                                                                gtk_callback_action_new(focus_search, h, NULL)));
    gtk_widget_add_controller(GTK_WIDGET(w), GTK_EVENT_CONTROLLER(keys));

    widget_sidebar_select(h->list, last_topic);
    gtk_window_set_focus(w, h->list);
    return w;
}

void help_window_select(GtkWindow *w, const char *topic)
{
    help *h = g_object_get_data(G_OBJECT(w), "i3m-help");
    int i = topic_index(topic);
    if (!h || i < 0) return;
    /* a topic the search hides would not show: end the search first */
    if (!row_visible(h, i)) gtk_editable_set_text(GTK_EDITABLE(h->search), "");
    widget_sidebar_select(h->list, HELP_TOPICS[i].id);
}
