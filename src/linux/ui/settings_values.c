/* The panes of numbers and colours: Movement, Scrolling, Hints and
 * Appearance. The C twin of MovementPane, ScrollingPane, HintsPane and
 * AppearancePane in SettingsPanes.swift. Ranges and steps are the Mac's;
 * speeds whose range spans more than a factor of ten slide logarithmically,
 * so the usual slow values are not crammed into the first few pixels. */
#include <string.h>

#include "settings_panes.h"

static void add(GtkWidget *group, GtkWidget *row) { adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row); }

static GtkWidget *page_of(GtkWidget *const *groups, int n)
{
    GtkWidget *page = adw_preferences_page_new();
    for (int i = 0; i < n; i++) adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(groups[i]));
    return page;
}

static void restore_list(settings_page *p, const model_setting *settings, int n)
{
    memcpy(p->restore, settings, sizeof *settings * (size_t)n);
    p->nrestore = n;
}

/* ---------------------------------------------------------------- Movement */

/* The starting speed says so when it is above the top speed. */
static void speed_caption_follow(gpointer data)
{
    const char *text = model_number(SETTING_SPEED) > model_number(SETTING_MAX_SPEED)
                           ? "Above the top speed, so the top speed applies."
                           : "How fast the pointer starts moving.";
    AdwActionRow *row = data;
    if (strcmp(adw_action_row_get_subtitle(row) ? adw_action_row_get_subtitle(row) : "", text))
        adw_action_row_set_subtitle(row, text);
}

void settings_movement_pane(settings_page *p)
{
    GtkWidget *motion = settings_group_new(NULL, NULL);
    GtkWidget *speed = widget_slider_row_new("Speed", NULL, SETTING_SPEED, 50, 1500, 10, " pt/s", SLIDER_LOG);
    speed_caption_follow(speed);
    model_listen_widget(speed, speed_caption_follow, speed);
    add(motion, speed);
    add(motion, widget_slider_row_new("Top speed", "The fastest it gets while a key is held.", SETTING_MAX_SPEED, 200,
                                      6000, 50, " pt/s", SLIDER_LOG));
    add(motion, widget_slider_row_new("Acceleration", "How quickly it gets from speed to top speed.",
                                      SETTING_ACCELERATION, 0, 10000, 100, " pt/s²", SLIDER_LINEAR));
    add(motion, widget_slider_row_new("Tap step", "A quick tap always moves at least this far.", SETTING_STEP, 1, 100,
                                      1, " pt", SLIDER_LINEAR));

    GtkWidget *keys = settings_group_new("Speed keys", "Hold one of these with the move keys.");
    add(keys, widget_modifier_row_new("Hold for faster", NULL, SETTING_FAST_MODIFIER));
    add(keys, widget_slider_row_new("Faster by", NULL, SETTING_FAST_MULTIPLIER, 1, 10, 0.5, "×", SLIDER_LINEAR));
    add(keys, widget_modifier_row_new("Hold for slower", NULL, SETTING_SLOW_MODIFIER));
    add(keys, widget_slider_row_new("Slower by", NULL, SETTING_SLOW_MULTIPLIER, 0.05, 1, 0.05, "×", SLIDER_LINEAR));
    add(keys, settings_caption_new("On a Corne with home-row mods, F is Shift and D is Alt."));

    GtkWidget *groups[] = {motion, keys};
    p->content = page_of(groups, G_N_ELEMENTS(groups));
    static const model_setting RESTORE[] = {
        SETTING_SPEED, SETTING_MAX_SPEED, SETTING_ACCELERATION, SETTING_STEP, SETTING_FAST_MODIFIER,
        SETTING_FAST_MULTIPLIER, SETTING_SLOW_MODIFIER, SETTING_SLOW_MULTIPLIER,
    };
    restore_list(p, RESTORE, G_N_ELEMENTS(RESTORE));
}

/* ---------------------------------------------------------------- Scrolling */

void settings_scrolling_pane(settings_page *p)
{
    GtkWidget *motion = settings_group_new(NULL, NULL);
    add(motion, widget_slider_row_new("Speed", "How fast the page moves when a scroll key goes down.",
                                      SETTING_SCROLL_SPEED, 100, 4000, 50, " pt/s", SLIDER_LOG));
    add(motion, widget_slider_row_new("Top speed", NULL, SETTING_SCROLL_MAX_SPEED, 500, 10000, 100, " pt/s",
                                      SLIDER_LOG));
    add(motion, widget_slider_row_new("Acceleration", NULL, SETTING_SCROLL_ACCELERATION, 0, 20000, 100, " pt/s²",
                                      SLIDER_LINEAR));
    add(motion, widget_slider_row_new("Tap step", "A quick tap always scrolls at least this far.", SETTING_SCROLL_STEP,
                                      5, 200, 5, " pt", SLIDER_LINEAR));

    GtkWidget *direction = settings_group_new(NULL, NULL);
    add(direction, widget_switch_row_new("Reverse direction",
                                         "Swaps the scroll directions: the key that scrolled down now scrolls up.",
                                         SETTING_SCROLL_INVERT));

    GtkWidget *groups[] = {motion, direction};
    p->content = page_of(groups, G_N_ELEMENTS(groups));
    static const model_setting RESTORE[] = {
        SETTING_SCROLL_SPEED, SETTING_SCROLL_MAX_SPEED, SETTING_SCROLL_ACCELERATION, SETTING_SCROLL_STEP,
        SETTING_SCROLL_INVERT,
    };
    restore_list(p, RESTORE, G_N_ELEMENTS(RESTORE));
}

/* ---------------------------------------------------------------- Hints */

/* The hint characters are typed into an entry and written when the entry is
 * left or Enter is pressed, never letter by letter: half a word would be
 * written, and a repeated letter would be refused while still typing. */
typedef struct {
    GtkEditable *entry;
    char         base[64];    /* the value when editing began */
    bool         editing;
} chars_row;

static void chars_commit(chars_row *c)
{
    const char *typed = gtk_editable_get_text(c->entry);
    /* only what was typed here: a restore or an edit of the file meanwhile wins */
    if (!strcmp(typed, c->base)) return;
    g_autofree char *trimmed = g_strstrip(g_utf8_strdown(typed, -1));
    snprintf(c->base, sizeof c->base, "%s", typed);
    if (trimmed[0] && strcmp(trimmed, model_text(SETTING_HINT_CHARS))) model_set_text(SETTING_HINT_CHARS, trimmed);
}

static void chars_follow(gpointer data)
{
    chars_row *c = data;
    if (c->editing) return;
    const char *v = model_text(SETTING_HINT_CHARS);
    if (strcmp(gtk_editable_get_text(c->entry), v)) gtk_editable_set_text(c->entry, v);
    snprintf(c->base, sizeof c->base, "%s", v);
}

static void chars_activated(GtkEntry *e, gpointer data)
{
    (void)e;
    chars_commit(data);
}

static void chars_focus(GtkEventControllerFocus *f, gpointer data)
{
    (void)f;
    chars_row *c = data;
    c->editing = true;
    snprintf(c->base, sizeof c->base, "%s", gtk_editable_get_text(c->entry));
}

static void chars_blur(GtkEventControllerFocus *f, gpointer data)
{
    (void)f;
    chars_row *c = data;
    c->editing = false;
    chars_commit(c);
    chars_follow(c);
}

static GtkWidget *chars_row_new(void)
{
    chars_row *c = g_new0(chars_row, 1);
    GtkWidget *row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Characters");
    adw_action_row_set_subtitle(ADW_ACTION_ROW(row),
                                "The letters hints are made of. Put the easiest keys first; each may appear once.");
    g_object_set_data_full(G_OBJECT(row), "i3m-chars", c, g_free);

    GtkWidget *entry = gtk_entry_new();
    c->entry = GTK_EDITABLE(entry);
    gtk_entry_set_max_length(GTK_ENTRY(entry), 63);
    gtk_editable_set_width_chars(c->entry, 27);
    gtk_entry_set_input_hints(GTK_ENTRY(entry), GTK_INPUT_HINT_NO_SPELLCHECK | GTK_INPUT_HINT_LOWERCASE);
    gtk_widget_add_css_class(entry, "monospace");
    gtk_widget_set_valign(entry, GTK_ALIGN_CENTER);
    gtk_accessible_update_property(GTK_ACCESSIBLE(entry), GTK_ACCESSIBLE_PROPERTY_LABEL, "Hint characters", -1);
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), entry);
    adw_action_row_set_activatable_widget(ADW_ACTION_ROW(row), entry);

    GtkEventController *focus = gtk_event_controller_focus_new();
    g_signal_connect(focus, "enter", G_CALLBACK(chars_focus), c);
    g_signal_connect(focus, "leave", G_CALLBACK(chars_blur), c);
    gtk_widget_add_controller(entry, focus);
    g_signal_connect(entry, "activate", G_CALLBACK(chars_activated), c);
    chars_follow(c);
    model_listen_widget(row, chars_follow, c);
    return row;
}

void settings_hints_pane(settings_page *p)
{
    GtkWidget *labels = settings_group_new(NULL, NULL);
    add(labels, chars_row_new());
    add(labels, widget_slider_row_new("Spacing", "Distance between hints. It grows so labels stay two letters.",
                                      SETTING_HINT_SPACING, 30, 200, 5, " pt", SLIDER_LINEAR));
    add(labels, widget_slider_row_new("Label size", NULL, SETTING_HINT_FONT_SIZE, 9, 28, 1, " pt", SLIDER_LINEAR));

    GtkWidget *preview = settings_group_new("Preview", NULL);
    add(preview, settings_hint_preview_new());

    GtkWidget *groups[] = {labels, preview};
    p->content = page_of(groups, G_N_ELEMENTS(groups));
    static const model_setting RESTORE[] = {SETTING_HINT_CHARS, SETTING_HINT_SPACING, SETTING_HINT_FONT_SIZE};
    restore_list(p, RESTORE, G_N_ELEMENTS(RESTORE));
}

/* ---------------------------------------------------------------- Appearance */

void settings_appearance_pane(settings_page *p)
{
    GtkWidget *ring = settings_group_new("Pointer ring", NULL);
    add(ring, widget_color_row_new("Ring", NULL, SETTING_COLOR_INDICATOR));
    add(ring, widget_color_row_new("Ring while dragging", NULL, SETTING_COLOR_INDICATOR_DRAG));
    add(ring, widget_slider_row_new("Ring size", NULL, SETTING_INDICATOR_SIZE, 10, 60, 1, " pt", SLIDER_LINEAR));

    GtkWidget *hints = settings_group_new("Hint labels", NULL);
    add(hints, widget_color_row_new("Hint background", NULL, SETTING_COLOR_HINT_BG));
    add(hints, widget_color_row_new("Hint text", NULL, SETTING_COLOR_HINT_FG));
    add(hints, widget_color_row_new("Typed letters", NULL, SETTING_COLOR_HINT_TYPED));

    GtkWidget *grid = settings_group_new("Grid", NULL);
    add(grid, widget_color_row_new("Grid", NULL, SETTING_COLOR_GRID));

    GtkWidget *groups[] = {ring, hints, grid};
    GtkWidget *page = page_of(groups, G_N_ELEMENTS(groups));
    gtk_widget_set_vexpand(page, TRUE);

    /* The preview stays in view while the colours below scroll. Clamped and
     * inset as AdwPreferencesPage does it, so its edges line up with the groups. */
    GtkWidget *preview = settings_appearance_preview_new();
    gtk_widget_set_margin_start(preview, 12);
    gtk_widget_set_margin_end(preview, 12);
    gtk_widget_set_margin_top(preview, 6);
    GtkWidget *clamp = adw_clamp_new();
    adw_clamp_set_child(ADW_CLAMP(clamp), preview);
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(box), clamp);
    gtk_box_append(GTK_BOX(box), page);
    p->content = box;
    static const model_setting RESTORE[] = {
        SETTING_COLOR_INDICATOR, SETTING_COLOR_INDICATOR_DRAG, SETTING_COLOR_HINT_BG, SETTING_COLOR_HINT_FG,
        SETTING_COLOR_HINT_TYPED, SETTING_COLOR_GRID, SETTING_INDICATOR_SIZE,
    };
    restore_list(p, RESTORE, G_N_ELEMENTS(RESTORE));
}
