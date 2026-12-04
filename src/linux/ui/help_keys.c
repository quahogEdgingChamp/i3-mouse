/* The "All keys" topic: every mode of the running config with its keys, grouped
 * like the cheat sheet. It is built from describe_rows, so it always shows the
 * bindings in use, and built again when they change. */
#include <string.h>

#include "../../engine.h"
#include "../describe.h"
#include "help_pages.h"

#define HINT_SAMPLE 3          /* letters shown for "type a label": A S D … */

typedef struct {
    GtkWidget *holder;
    char      *shown;          /* what the holder was built from */
} keys_page;

static void keys_page_free(gpointer data)
{
    keys_page *p = data;
    g_free(p->shown);
    g_free(p);
}

/* ---------------------------------------------------------------- one mode */

static GtkWidget *row_keys(const describe_row *row)
{
    const char *chords[DESCRIBE_MAX_KEYS];
    for (int i = 0; i < row->nkeys; i++) chords[i] = row->keys[i];
    GtkWidget *keys = widget_chords_new(chords, row->nkeys);
    if (row->nmore > 0) {
        g_autofree char *more = g_strdup_printf("+%d", row->nmore);
        GtkWidget *l = gtk_label_new(more);
        gtk_widget_add_css_class(l, "dim-label");
        gtk_widget_set_valign(l, GTK_ALIGN_CENTER);
        gtk_box_append(GTK_BOX(keys), l);
    }
    return keys;
}

static void add_row(GtkWidget *card, GtkWidget *keys, const char *action)
{
    g_autofree char *markup = g_markup_escape_text(action, -1);
    part_key_row(card, keys, part_text(markup));
}

static void add_group(GtkWidget *card, const char *group, bool first)
{
    GtkWidget *label = part_group_label(card, group);
    if (!first) gtk_widget_set_margin_top(label, 8);
}

/* The hint letters are not bindings; a hint mode lists them as one row. */
static void add_hint_letters(GtkWidget *card)
{
    const char *letters = model()->values.hint_chars;
    const char *tokens[HINT_SAMPLE + 1];
    char sample[HINT_SAMPLE][2] = {{0}};
    int n = 0;
    for (; n < HINT_SAMPLE && letters[n]; n++) {
        sample[n][0] = g_ascii_toupper(letters[n]);
        tokens[n] = sample[n];
    }
    tokens[n++] = "…";
    add_row(card, widget_chords_new(tokens, n), "Type a label");
}

static void add_mode(GtkWidget *holder, const config *c, int mode, describe_row *rows)
{
    bool is_default = mode == MODE_DEFAULT, is_hint = !strcmp(c->modes[mode], "hint");
    char title[64];
    describe_mode_title(c->modes[mode], title, sizeof title);
    GtkWidget *section = part_section(holder, is_default ? "Global (while typing)" : title);
    if (is_default) part_add(section, part_note("These work in every app, when no mode is on."));
    GtkWidget *card = part_card(section, 6);
    part_share_columns(card, holder);       /* one keys column for the whole page */

    int n = describe_rows(c, mode, rows, MAX_BINDS);
    const char *group = NULL;
    if (is_hint) {
        add_group(card, "Hints", true);
        add_hint_letters(card);
        group = "Hints";
    }
    for (int i = 0; i < n; i++) {
        if (!group || strcmp(group, rows[i].group)) {
            group = rows[i].group;
            add_group(card, group, i == 0 && !is_hint);
        }
        add_row(card, row_keys(&rows[i]), rows[i].action);
    }
    if (!n && !is_hint) part_add(card, part_text("No keys are bound in this mode."));
}

/* ---------------------------------------------------------------- the page */

/* Everything the page shows, as one string: when it is the same, the page is. */
static char *signature(const config *c, describe_row *rows)
{
    GString *s = g_string_new(model()->values.hint_chars);
    for (int mode = 0; mode < c->nmodes; mode++) {
        g_string_append_printf(s, "\n%s", c->modes[mode]);
        int n = describe_rows(c, mode, rows, MAX_BINDS);
        for (int i = 0; i < n; i++) {
            g_string_append_printf(s, "\n%s|%s|%d", rows[i].group, rows[i].action, rows[i].nmore);
            for (int k = 0; k < rows[i].nkeys; k++) g_string_append_printf(s, "|%s", rows[i].keys[k]);
        }
    }
    return g_string_free(s, FALSE);
}

static void rebuild(gpointer data)
{
    keys_page *p = data;
    const config *c = engine_config();
    if (!c) return;
    describe_row *rows = g_new(describe_row, MAX_BINDS);
    g_autofree char *now = signature(c, rows);
    if (g_strcmp0(now, p->shown)) {
        for (GtkWidget *w; (w = gtk_widget_get_first_child(p->holder));) gtk_box_remove(GTK_BOX(p->holder), w);
        for (int mode = 0; mode < c->nmodes; mode++)
            if (c->mode_defined[mode] || mode == MODE_DEFAULT) add_mode(p->holder, c, mode, rows);
        g_free(p->shown);
        p->shown = g_steal_pointer(&now);
    }
    g_free(rows);
}

void help_build_all_keys(GtkWidget *page)
{
    part_add(page, part_text("Every mode and every key in it, read from your config as it is now. Press <b>?</b> in a "
                             "mode to see the same list on screen."));
    keys_page *p = g_new0(keys_page, 1);
    p->holder = gtk_box_new(GTK_ORIENTATION_VERTICAL, 20);
    g_object_set_data_full(G_OBJECT(p->holder), "i3m-keys-page", p, keys_page_free);
    part_add(page, p->holder);
    rebuild(p);
    model_listen_widget(p->holder, rebuild, p);
}
