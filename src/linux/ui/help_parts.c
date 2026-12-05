/* The building blocks of the Help pages and the Welcome window: see
 * help_parts.h. Live parts keep a small state struct on the widget and a model
 * listener for as long as the widget lives. */
#include "help_parts.h"

#include <string.h>

#include "../describe.h"

static const char CSS[] =
    ".help-body { line-height: 1.3; }\n"
    ".help-card { padding: 14px; }\n"
    ".help-badge {\n"
    "  min-width: 36px; min-height: 36px; border-radius: 9px;\n"
    "  background-color: alpha(var(--accent-bg-color), 0.16); color: var(--accent-color);\n"
    "}\n"
    ".help-code {\n"
    "  border-radius: 8px;\n"
    "  background-color: alpha(currentColor, 0.06); box-shadow: inset 0 0 0 1px alpha(currentColor, 0.1);\n"
    "}\n"
    ".help-code label { padding: 10px 12px; font-family: monospace; font-size: 0.92em; }\n"
    ".help-group { color: var(--accent-color); font-size: 0.78em; font-weight: 700; letter-spacing: 0.5px; }\n"
    ".help-glyph {\n"
    "  min-width: 36px; min-height: 28px; border-radius: 6px; background-color: alpha(currentColor, 0.07);\n"
    "}\n"
    ".help-ref-name { font-size: 0.92em; font-weight: 500; }\n";

void parts_init(void)
{
    static bool done;
    GdkDisplay *display = gdk_display_get_default();
    if (done || !display) return;
    done = true;
    g_autoptr(GtkCssProvider) css = gtk_css_provider_new();
    gtk_css_provider_load_from_string(css, CSS);
    gtk_style_context_add_provider_for_display(display, GTK_STYLE_PROVIDER(css), GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

/* ---------------------------------------------------------------- text */

static GtkWidget *label_new(const char *markup, bool dim)
{
    GtkWidget *l = gtk_label_new(NULL);
    if (markup) gtk_label_set_markup(GTK_LABEL(l), markup);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_hexpand(l, TRUE);
    gtk_widget_add_css_class(l, "help-body");
    if (dim) gtk_widget_add_css_class(l, "dim-label");
    return l;
}

GtkWidget *part_text(const char *markup) { return label_new(markup, false); }
GtkWidget *part_note(const char *markup) { return label_new(markup, true); }

typedef struct {
    part_text_fn fn;
    GtkWidget   *target;     /* the label, or the box that holds the keys */
    char        *shown;      /* what was built last, to leave the widget alone when nothing changed */
} live;

static void live_free(gpointer data)
{
    live *l = data;
    g_free(l->shown);
    g_free(l);
}

static void live_text_follow(gpointer data)
{
    live *l = data;
    char *text = l->fn();
    if (g_strcmp0(text, l->shown)) gtk_label_set_markup(GTK_LABEL(l->target), text);
    gtk_widget_set_visible(l->target, text[0] != 0);
    g_free(l->shown);
    l->shown = text;
}

static void live_keys_follow(gpointer data)
{
    live *l = data;
    char *spec = l->fn();
    if (g_strcmp0(spec, l->shown)) {
        GtkWidget *old = gtk_widget_get_first_child(l->target);
        if (old) gtk_box_remove(GTK_BOX(l->target), old);
        gtk_box_append(GTK_BOX(l->target), part_keys(spec));
    }
    g_free(l->shown);
    l->shown = spec;
}

static GtkWidget *live_new(GtkWidget *target, part_text_fn fn, model_listener follow)
{
    live *l = g_new0(live, 1);
    *l = (live){.fn = fn, .target = target};
    g_object_set_data_full(G_OBJECT(target), "i3m-live", l, live_free);
    follow(l);
    model_listen_widget(target, follow, l);
    return target;
}

GtkWidget *part_live_text(part_text_fn fn, bool dim) { return live_new(label_new(NULL, dim), fn, live_text_follow); }

static void live_warning_follow(gpointer data)
{
    live *l = data;
    char *text = l->fn();
    widget_callout_set_markup(l->target, text);
    gtk_widget_set_visible(l->target, text[0] != 0);
    g_free(l->shown);
    l->shown = text;
}

GtkWidget *part_live_warning(const char *title, part_text_fn fn)
{
    return live_new(widget_warning_new(title, ""), fn, live_warning_follow);
}

GtkWidget *part_keys(const char *spec)
{
    g_auto(GStrv) chords = g_strsplit(spec, " ", -1);
    GtkWidget *keys = widget_chords_new((const char *const *)chords, (int)g_strv_length(chords));
    gtk_widget_set_valign(keys, GTK_ALIGN_START);
    return keys;
}

GtkWidget *part_live_keys(part_text_fn spec)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_valign(box, GTK_ALIGN_START);
    return live_new(box, spec, live_keys_follow);
}

/* ---------------------------------------------------------------- layout */

void part_add(GtkWidget *parent, GtkWidget *child) { gtk_box_append(GTK_BOX(parent), child); }

static GtkWidget *column_new(int spacing)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, spacing);
    gtk_widget_set_hexpand(box, TRUE);
    return box;
}

GtkWidget *part_page_new(const char *icon, const char *title)
{
    GtkWidget *page = column_new(20);
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *badge = gtk_image_new_from_icon_name(icon);
    gtk_image_set_pixel_size(GTK_IMAGE(badge), 18);
    gtk_widget_add_css_class(badge, "help-badge");
    GtkWidget *name = gtk_label_new(title);
    gtk_widget_add_css_class(name, "title-1");
    gtk_accessible_update_property(GTK_ACCESSIBLE(badge), GTK_ACCESSIBLE_PROPERTY_LABEL, "", -1);
    gtk_box_append(GTK_BOX(head), badge);
    gtk_box_append(GTK_BOX(head), name);
    gtk_box_append(GTK_BOX(page), head);
    return page;
}

GtkWidget *part_section(GtkWidget *parent, const char *title)
{
    GtkWidget *section = column_new(10);
    GtkWidget *heading = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(heading), 0);
    gtk_label_set_wrap(GTK_LABEL(heading), TRUE);
    gtk_widget_add_css_class(heading, "title-3");
    gtk_widget_set_margin_top(heading, 6);
    gtk_box_append(GTK_BOX(section), heading);
    part_add(parent, section);
    return section;
}

GtkWidget *part_card(GtkWidget *parent, int spacing)
{
    GtkWidget *card = column_new(spacing);
    gtk_widget_add_css_class(card, "card");
    gtk_widget_add_css_class(card, "help-card");
    part_add(parent, card);
    return card;
}

/* The rows of one parent line up on the widest of their first columns. */
static GtkSizeGroup *column_group(GtkWidget *parent, const char *name)
{
    GtkWidget *owner = g_object_get_data(G_OBJECT(parent), "i3m-column-owner");
    if (owner) parent = owner;
    GtkSizeGroup *group = g_object_get_data(G_OBJECT(parent), name);
    if (!group) {
        group = gtk_size_group_new(GTK_SIZE_GROUP_HORIZONTAL);
        g_object_set_data_full(G_OBJECT(parent), name, group, g_object_unref);
    }
    return group;
}

void part_share_columns(GtkWidget *parent, GtkWidget *owner)
{
    g_object_set_data(G_OBJECT(parent), "i3m-column-owner", owner);
}

static GtkWidget *row_new(GtkWidget *parent, GtkWidget *first, GtkWidget *second, const char *group)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_widget_set_halign(first, GTK_ALIGN_START);
    gtk_widget_set_valign(first, GTK_ALIGN_START);
    gtk_widget_set_valign(second, GTK_ALIGN_START);
    gtk_size_group_add_widget(column_group(parent, group), first);
    gtk_box_append(GTK_BOX(row), first);
    gtk_box_append(GTK_BOX(row), second);
    part_add(parent, row);
    return row;
}

GtkWidget *part_key_row(GtkWidget *parent, GtkWidget *keys, GtkWidget *text)
{
    gtk_widget_set_margin_top(keys, 2);   /* the caps centre on the first line of text */
    return row_new(parent, keys, text, "i3m-key-column");
}

GtkWidget *part_ref_row(GtkWidget *parent, const char *name, const char *markup, bool mono)
{
    GtkWidget *label = gtk_label_new(name);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_selectable(GTK_LABEL(label), FALSE);
    gtk_widget_add_css_class(label, mono ? "help-ref-name" : "heading");
    if (mono) gtk_widget_add_css_class(label, "monospace");
    return row_new(parent, label, part_text(markup), "i3m-ref-column");
}

GtkWidget *part_group_label(GtkWidget *parent, const char *text)
{
    g_autofree char *upper = g_utf8_strup(text, -1);
    GtkWidget *l = gtk_label_new(upper);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_add_css_class(l, "help-group");
    part_add(parent, l);
    return l;
}

GtkWidget *part_step_live(GtkWidget *parent, int number, const char *title, GtkWidget *keys, part_text_fn text)
{
    GtkWidget *step = widget_step_new(number, title, keys, NULL);
    GtkWidget *column = gtk_widget_get_last_child(step);
    /* the plain lines of a step are set tighter than body text */
    GtkWidget *line = part_live_text(text, true);
    gtk_widget_remove_css_class(line, "help-body");
    gtk_box_append(GTK_BOX(column), line);
    part_add(parent, step);
    return step;
}

GtkWidget *part_code(GtkWidget *parent, const char *text)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_label_set_selectable(GTK_LABEL(l), TRUE);
    /* a long line scrolls instead of widening the window */
    GtkWidget *box = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(box), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(box), TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(box), l);
    gtk_widget_add_css_class(box, "help-code");
    gtk_widget_set_hexpand(box, TRUE);
    gtk_widget_set_overflow(box, GTK_OVERFLOW_HIDDEN);
    part_add(parent, box);
    return box;
}

static GtkLabel *code_label(GtkWidget *code)
{
    GtkWidget *viewport = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(code));
    return GTK_LABEL(gtk_viewport_get_child(GTK_VIEWPORT(viewport)));
}

void part_code_set(GtkWidget *code, const char *text)
{
    if (strcmp(gtk_label_get_text(code_label(code)), text)) gtk_label_set_text(code_label(code), text);
}

static void live_code_follow(gpointer data)
{
    live *l = data;
    g_autofree char *text = l->fn();
    part_code_set(l->target, text);
}

GtkWidget *part_live_code(GtkWidget *parent, part_text_fn fn)
{
    return live_new(part_code(parent, ""), fn, live_code_follow);
}

static void copied(gpointer data)
{
    GtkButton *b = data;
    gtk_button_set_label(b, "Copy");
    g_object_unref(b);
}

static void copy_code(GtkButton *b, gpointer code)
{
    gdk_clipboard_set_text(gtk_widget_get_clipboard(GTK_WIDGET(b)), gtk_label_get_text(code_label(code)));
    gtk_button_set_label(b, "Copied");
    g_timeout_add_seconds_once(2, copied, g_object_ref(b));
}

GtkWidget *part_copy_button(GtkWidget *code)
{
    GtkWidget *b = gtk_button_new_with_label("Copy");
    gtk_widget_set_halign(b, GTK_ALIGN_START);
    g_signal_connect(b, "clicked", G_CALLBACK(copy_code), code);
    return b;
}

GtkWidget *part_tray_row(GtkWidget *parent, draw_glyph_kind glyph, const char *name, const char *markup)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    GtkWidget *plate = gtk_center_box_new();
    gtk_widget_add_css_class(plate, "help-glyph");
    gtk_center_box_set_center_widget(GTK_CENTER_BOX(plate), widget_glyph_new(glyph, 18));
    gtk_widget_set_valign(plate, GTK_ALIGN_CENTER);
    g_autofree char *text = g_strdup_printf("<b>%s.</b> %s", name, markup);
    GtkWidget *label = part_text(text);
    gtk_widget_set_valign(label, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(row), plate);
    gtk_box_append(GTK_BOX(row), label);
    part_add(parent, row);
    return row;
}

char *part_activation_chord(const char *mode)
{
    keyid key;
    unsigned mods;
    char chord[64];
    if (!model_activation(mode, &key, &mods)) return g_strdup(!strcmp(mode, "hint") ? "Super+Shift+M" : "Super+M");
    describe_chord(key, mods, chord, sizeof chord);
    return g_strdup(chord);
}

/* ---------------------------------------------------------------- buttons */

GtkWidget *part_buttons(GtkWidget *parent)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_margin_top(row, 2);
    part_add(parent, row);
    return row;
}

GtkWidget *part_button(GtkWidget *row, const char *label, bool suggested, GCallback callback, gpointer data)
{
    GtkWidget *b = gtk_button_new_with_label(label);
    if (suggested) gtk_widget_add_css_class(b, "suggested-action");
    g_signal_connect(b, "clicked", callback, data);
    gtk_box_append(GTK_BOX(row), b);
    return b;
}

static void open_settings(GtkButton *b, gpointer pane)
{
    (void)b;
    ui_show_settings((settings_pane)GPOINTER_TO_INT(pane));
}

GtkWidget *part_settings_button(GtkWidget *row, const char *label, settings_pane pane)
{
    return part_button(row, label, false, G_CALLBACK(open_settings), GINT_TO_POINTER(pane));
}

/* ---------------------------------------------------------------- search */

static void collect(GtkWidget *w, GString *text)
{
    if (GTK_IS_LABEL(w)) g_string_append(text, gtk_label_get_text(GTK_LABEL(w)));
    else if (GTK_IS_BUTTON(w) && gtk_button_get_label(GTK_BUTTON(w))) g_string_append(text, gtk_button_get_label(GTK_BUTTON(w)));
    g_string_append_c(text, ' ');
    for (GtkWidget *c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c)) collect(c, text);
}

char *part_collect_text(GtkWidget *root)
{
    GString *text = g_string_new(NULL);
    collect(root, text);
    return g_string_free(text, FALSE);
}
