/* The General pane: status, the two mode shortcuts with their recorder,
 * behaviour after a hint and when idle, and the app's own preferences. The C
 * twin of GeneralPane and ShortcutRow in SettingsPanes.swift. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../describe.h"
#include "settings_panes.h"

/* ---------------------------------------------------------------- status */

typedef struct {
    AdwActionRow *row;
    GtkWidget    *dot;
} status_row;

static const char *status_detail(model_status_kind kind)
{
    const app_model *m = model();
    if (kind == MODEL_PROBLEM) return "i3-mouse can't move the pointer until this is fixed.";
    if (m->keyboard_busy && !m->problem[0])
        return "A screen locker, a password prompt or a game has it, so keys can't reach i3-mouse. "
               "It works again once that program lets go.";
    if (kind == MODEL_ATTENTION) return "Pick another shortcut under Shortcuts, or let i3 start mouse mode.";
    return NULL;
}

static void status_follow(gpointer data)
{
    status_row *s = data;
    const char *text;
    model_status_kind kind = model_status(&text);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(s->row), text);
    const char *detail = status_detail(kind);
    adw_action_row_set_subtitle(s->row, detail ? detail : "");
    widget_status_dot_set(s->dot, kind);
}

static GtkWidget *status_row_new(void)
{
    status_row *s = g_new0(status_row, 1);
    GtkWidget *row = adw_action_row_new();
    s->row = ADW_ACTION_ROW(row);
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    s->dot = widget_status_dot_new(MODEL_READY);
    gtk_widget_set_margin_start(s->dot, 2);
    gtk_widget_set_margin_end(s->dot, 2);
    adw_action_row_add_prefix(s->row, s->dot);
    g_object_set_data_full(G_OBJECT(row), "i3m-status", s, g_free);
    status_follow(s);
    model_listen_widget(row, status_follow, s);
    return row;
}

static GtkWidget *status_group_new(void)
{
    GtkWidget *g = settings_group_new("Status", NULL);
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(g), status_row_new());
    adw_preferences_group_add(ADW_PREFERENCES_GROUP(g),
                              widget_switch_row_new_custom("Pause i3-mouse", "While paused, every key goes to the apps.",
                                                           model_paused, model_set_paused));
    return g;
}

/* ---------------------------------------------------------------- shortcuts */

/* One of the two chords that start a mode, kept in `set $toggle` / `set $hints`. */
typedef struct {
    const char   *variable, *mode, *other_mode, *mode_words;   /* "$toggle", "normal", "hint", "mouse mode" */
    AdwActionRow *row;
    GtkWidget    *button;       /* records a new chord; shows the current one */
    GtkWidget    *fixed;        /* the chord, when the config can't be edited here */
    GtkWidget    *warning;      /* an icon in front of a refusal */
    GtkWidget    *taken;        /* how to let i3 start the mode, when another program has the chord */
    GtkWidget    *taken_line;
    char          taken_label[64];   /* the chord the callout names */
    char          message[256];
    char          shown[64];    /* what the button shows now, to rebuild it only on change */
} shortcut_row;

/* The row recording now; one at a time across windows, as the capture itself. */
static shortcut_row *recording;

static bool is_recording(const shortcut_row *s)
{
    return recording == s && model_capture_purpose() == CAPTURE_RECORDING;
}

/* A recorded chord that belongs to every app on Linux: copy, paste, undo, ... */
static bool app_chord(keyid key, unsigned mods)
{
    static const keyid CTRL_KEYS[] = {KEY_C, KEY_V, KEY_X, KEY_Z, KEY_A, KEY_S, KEY_Q, KEY_W, KEY_TAB};
    if (mods != MOD_CTRL) return false;
    for (size_t i = 0; i < G_N_ELEMENTS(CTRL_KEYS); i++)
        if (CTRL_KEYS[i] == key) return true;
    return false;
}

/* What is wrong with a recorded chord, or false when it can be used. A mode
 * shortcut fires everywhere, so it must not type text, take a shortcut every
 * app has, start the other mode, or be grabbed by another program, which then
 * gets it first. */
static bool shortcut_problem(const shortcut_row *s, keyid key, unsigned mods, char *out, size_t len)
{
    char chord[64];
    describe_chord(key, mods, chord, sizeof chord);
    bool function_key = key >= KEY_F1 && key <= KEY_F12;
    keyid k;
    unsigned m;
    if (!(mods & (MOD_SUPER | MOD_CTRL)) && !function_key) {
        snprintf(out, len, "Use Super or Ctrl in it (Alt and Shift alone type characters), or an F key.");
        return true;
    }
    if (app_chord(key, mods)) {
        snprintf(out, len, "%s belongs to every app. Pick another.", chord);
        return true;
    }
    if (model_activation(s->other_mode, &k, &m) && k == key && m == mods) {
        snprintf(out, len, "%s already starts %s.", chord, !strcmp(s->other_mode, "hint") ? "hint mode" : "mouse mode");
        return true;
    }
    bool current = model_activation(s->mode, &k, &m) && k == key && m == mods;
    if (!current && !app_chord_free(key, mods)) {
        snprintf(out, len, "%s is used by another program, probably an i3 binding.", chord);
        return true;
    }
    return false;
}

/* Another program grabs the chord that starts this mode: it is in the
 * backend's conflicts, as the config writes it. */
static bool chord_taken(const char *mode, char *label, size_t len)
{
    keyid key;
    unsigned mods;
    if (!model_activation(mode, &key, &mods)) return false;
    char chord[64];
    describe_config_chord(key, mods, chord, sizeof chord);
    const app_model *m = model();
    for (int i = 0; i < m->nconflicts; i++) {
        if (!g_ascii_strcasecmp(m->conflicts[i], chord)) {
            snprintf(label, len, "%s", m->conflict_labels[i]);
            return true;
        }
    }
    return false;
}

/* The i3 binding that starts the mode instead: i3 has the chord anyway, so it
 * can hand it on. "bindsym $mod+Shift+m exec --no-startup-id i3-mouse --mode hint". */
static void i3_line(const char *mode, char *out, size_t len)
{
    keyid key;
    unsigned mods;
    if (!model_activation(mode, &key, &mods)) {
        out[0] = 0;
        return;
    }
    static const struct { unsigned bit; const char *name; } MODS[] = {
        {MOD_SUPER, "$mod+"}, {MOD_CTRL, "Control+"}, {MOD_ALT, "Mod1+"}, {MOD_SHIFT, "Shift+"},
    };
    char chord[64] = "";
    for (size_t i = 0; i < G_N_ELEMENTS(MODS); i++)
        if (mods & MODS[i].bit) g_strlcat(chord, MODS[i].name, sizeof chord);
    g_strlcat(chord, key_name(key), sizeof chord);
    snprintf(out, len, "bindsym %s %s --mode %s", chord, model_exec_line(), mode);
}

static GtkWidget *recording_label_new(void)
{
    GtkWidget *l = gtk_label_new("Type a shortcut… (Esc cancels)");
    gtk_widget_add_css_class(l, "accent");
    return l;
}

/* The button's face: the chord as keycaps, "Not set", or the recording prompt. */
static void shortcut_show_button(shortcut_row *s, bool have, keyid key, unsigned mods)
{
    char shown[64];
    if (is_recording(s)) snprintf(shown, sizeof shown, "recording");
    else if (have) describe_chord(key, mods, shown, sizeof shown);
    else snprintf(shown, sizeof shown, "Not set");
    if (!strcmp(shown, s->shown)) return;
    snprintf(s->shown, sizeof s->shown, "%s", shown);

    GtkWidget *face = is_recording(s) ? recording_label_new() : have ? widget_chord_new(key, mods, false)
                                                                    : gtk_label_new("Not set");
    gtk_button_set_child(GTK_BUTTON(s->button), face);
    gtk_accessible_update_property(GTK_ACCESSIBLE(s->button), GTK_ACCESSIBLE_PROPERTY_DESCRIPTION,
                                   is_recording(s) ? "Recording" : shown, -1);
}

static void shortcut_show_fixed(shortcut_row *s, bool have, keyid key, unsigned mods)
{
    char shown[64];
    if (have) describe_chord(key, mods, shown, sizeof shown);
    else snprintf(shown, sizeof shown, "Not set");
    if (!strcmp(shown, s->shown)) return;
    snprintf(s->shown, sizeof s->shown, "%s", shown);
    GtkWidget *old = gtk_widget_get_first_child(s->fixed);
    if (old) gtk_box_remove(GTK_BOX(s->fixed), old);
    GtkWidget *face = have ? widget_chord_new(key, mods, false) : gtk_label_new("Not set");
    if (!have) gtk_widget_add_css_class(face, "dim-label");
    gtk_box_append(GTK_BOX(s->fixed), face);
}

/* Under the shortcuts when another program has a mode's chord: a callout,
 * and the i3 line that starts the mode instead, with a Copy button. */
static void taken_box_new(shortcut_row *s)
{
    s->taken = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_top(s->taken, 12);
    s->taken_line = settings_copy_line_new("");
    gtk_box_append(GTK_BOX(s->taken), s->taken_line);
}

/* The callout names the chord, so it is made again when the chord changes. */
static void taken_callout_set(shortcut_row *s, const char *label)
{
    if (!strcmp(s->taken_label, label)) return;
    snprintf(s->taken_label, sizeof s->taken_label, "%s", label);
    GtkWidget *old = gtk_widget_get_first_child(s->taken);
    if (old != s->taken_line) gtk_box_remove(GTK_BOX(s->taken), old);
    char title[160], text[400];
    snprintf(title, sizeof title, "%s is used by another program, probably i3", label);
    snprintf(text, sizeof text,
             "Pick another shortcut above, or let i3 start %s: in your i3 config, put this line in place of "
             "the binding of %s, then reload i3.",
             s->mode_words, label);
    g_autofree char *escaped = g_markup_escape_text(text, -1);
    gtk_box_prepend(GTK_BOX(s->taken), widget_callout_new("i3m-warning-symbolic", title, escaped));
}

static void shortcut_follow(gpointer data)
{
    shortcut_row *s = data;
    bool editable = model_can_edit_shortcut(s->variable);
    keyid key = KEY_NONE;
    unsigned mods = 0;
    bool have = model_activation(s->mode, &key, &mods);

    if (editable != gtk_widget_get_visible(s->button)) s->shown[0] = 0;
    adw_action_row_set_activatable_widget(s->row, editable ? s->button : NULL);
    gtk_widget_set_visible(s->button, editable);
    gtk_widget_set_visible(s->fixed, !editable);
    if (editable) shortcut_show_button(s, have, key, mods);
    else shortcut_show_fixed(s, have, key, mods);

    const char *subtitle = s->message[0] ? s->message : editable ? "" : "Set in your config file";
    adw_action_row_set_subtitle(s->row, subtitle);
    /* a hidden prefix would still indent the title, so it comes and goes */
    bool warn = s->message[0] != 0;
    if (warn && !gtk_widget_get_parent(s->warning)) adw_action_row_add_prefix(s->row, s->warning);
    if (!warn && gtk_widget_get_parent(s->warning)) adw_action_row_remove(s->row, s->warning);

    char label[64], line[512];
    bool taken = chord_taken(s->mode, label, sizeof label);
    gtk_widget_set_visible(s->taken, taken);
    if (taken) {
        taken_callout_set(s, label);
        i3_line(s->mode, line, sizeof line);
        settings_copy_line_set(s->taken_line, line);
    }
}

static void recorded(keyid key, unsigned mods, gpointer data)
{
    shortcut_row *s = data;
    recording = NULL;
    if (!shortcut_problem(s, key, mods, s->message, sizeof s->message)) {
        s->message[0] = 0;
        model_set_shortcut(s->variable, key, mods);
    }
    model_changed();
}

static void shortcut_clicked(GtkButton *b, gpointer data)
{
    shortcut_row *s = data;
    if (is_recording(s)) {
        recording = NULL;
        model_capture_stop();
        return;
    }
    s->message[0] = 0;
    model_capture_stop();
    recording = s;
    model_capture_record(GTK_WIDGET(b), recorded, s);
}

static void shortcut_destroyed(GtkWidget *w, gpointer data)
{
    (void)w;
    if (recording == data) {
        recording = NULL;
        model_capture_stop();
    }
}

static void shortcut_free(gpointer data)
{
    shortcut_row *s = data;
    g_object_unref(s->warning);
    g_free(s);
}

static GtkWidget *shortcut_row_new(const char *title, const char *variable, const char *mode)
{
    shortcut_row *s = g_new0(shortcut_row, 1);
    bool mouse = !strcmp(mode, "normal");
    *s = (shortcut_row){.variable = variable, .mode = mode, .other_mode = mouse ? "hint" : "normal",
                        .mode_words = mouse ? "mouse mode" : "hint mode"};
    GtkWidget *row = adw_action_row_new();
    s->row = ADW_ACTION_ROW(row);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    adw_preferences_row_set_use_markup(ADW_PREFERENCES_ROW(row), FALSE);
    g_object_set_data_full(G_OBJECT(row), "i3m-shortcut", s, shortcut_free);

    s->warning = g_object_ref_sink(gtk_image_new_from_icon_name("i3m-warning-symbolic"));
    gtk_widget_add_css_class(s->warning, "warning");
    gtk_accessible_update_property(GTK_ACCESSIBLE(s->warning), GTK_ACCESSIBLE_PROPERTY_LABEL, "Warning", -1);

    /* flat: the keycaps are the face, and the whole row starts a recording */
    s->button = gtk_button_new();
    gtk_widget_add_css_class(s->button, "flat");
    gtk_widget_set_valign(s->button, GTK_ALIGN_CENTER);
    gtk_widget_set_tooltip_text(s->button, "Click, then press the new shortcut");
    gtk_accessible_update_property(GTK_ACCESSIBLE(s->button), GTK_ACCESSIBLE_PROPERTY_LABEL, title, -1);
    g_signal_connect(s->button, "clicked", G_CALLBACK(shortcut_clicked), s);
    adw_action_row_add_suffix(s->row, s->button);
    s->fixed = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_set_valign(s->fixed, GTK_ALIGN_CENTER);
    adw_action_row_add_suffix(s->row, s->fixed);

    taken_box_new(s);
    g_signal_connect(row, "destroy", G_CALLBACK(shortcut_destroyed), s);
    shortcut_follow(s);
    model_listen_widget(row, shortcut_follow, s);
    return row;
}

static GtkWidget *shortcuts_group_new(void)
{
    GtkWidget *g = settings_group_new("Shortcuts", NULL);
    AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(g);
    GtkWidget *mouse = shortcut_row_new("Mouse mode", "$toggle", "normal");
    GtkWidget *hints = shortcut_row_new("Hint mode", "$hints", "hint");
    adw_preferences_group_add(group, mouse);
    adw_preferences_group_add(group, hints);
    shortcut_row *m = g_object_get_data(G_OBJECT(mouse), "i3m-shortcut");
    shortcut_row *h = g_object_get_data(G_OBJECT(hints), "i3m-shortcut");
    adw_preferences_group_add(group, m->taken);
    adw_preferences_group_add(group, h->taken);
    return g;
}

/* ---------------------------------------------------------------- behaviour */

/* The modes a hint can lead to: mouse mode, typing, and whatever the config
 * chose if it is neither. */
typedef struct {
    char modes[3][32];
    int  n;
} hint_then_options;

static int hint_then_get(gpointer data)
{
    const hint_then_options *o = data;
    for (int i = 0; i < o->n; i++)
        if (!strcmp(o->modes[i], model_text(SETTING_HINT_THEN))) return i;
    return -1;
}

static void hint_then_set(int index, gpointer data)
{
    const hint_then_options *o = data;
    if (index < o->n) model_set_text(SETTING_HINT_THEN, o->modes[index]);
}

static GtkWidget *hint_then_row_new(void)
{
    hint_then_options *o = g_new0(hint_then_options, 1);
    char labels[3][64] = {"Stay in mouse mode", "Back to typing", ""};
    snprintf(o->modes[0], sizeof o->modes[0], "normal");
    snprintf(o->modes[1], sizeof o->modes[1], "default");
    o->n = 2;
    const char *chosen = model_text(SETTING_HINT_THEN);
    if (hint_then_get(o) < 0) {
        char title[48];
        describe_mode_title(chosen, title, sizeof title);
        g_autofree char *lower = g_utf8_strdown(title, -1);
        snprintf(labels[2], sizeof labels[2], "Go to %s", lower);
        snprintf(o->modes[o->n++], sizeof o->modes[0], "%s", chosen);
    }
    const char *l[3] = {labels[0], labels[1], labels[2]};
    GtkWidget *row = widget_combo_row_new("After choosing a hint", NULL, l, o->n, hint_then_get, hint_then_set, o);
    g_object_set_data_full(G_OBJECT(row), "i3m-options", o, g_free);
    return row;
}

/* Seconds without a key before a mode ends: the usual choices, and the
 * config's own value when it is none of them. */
typedef struct {
    double secs[6];
    int    n;
} idle_options;

static int idle_get(gpointer data)
{
    const idle_options *o = data;
    for (int i = 0; i < o->n; i++)
        if (o->secs[i] == model_number(SETTING_IDLE_TIMEOUT)) return i;
    return -1;
}

static void idle_set(int index, gpointer data)
{
    const idle_options *o = data;
    if (index < o->n) model_set_number(SETTING_IDLE_TIMEOUT, o->secs[index]);
}

static void idle_title(double secs, char *out, size_t len)
{
    if (secs == 0) snprintf(out, len, "Never");
    else if (secs == 60) snprintf(out, len, "After 1 minute");
    else if (secs >= 120 && fmod(secs, 60) == 0) snprintf(out, len, "After %g minutes", secs / 60);
    else if (secs == 1) snprintf(out, len, "After 1 second");
    else snprintf(out, len, "After %g seconds", secs);
}

static GtkWidget *idle_row_new(void)
{
    static const double USUAL[] = {0, 10, 30, 60, 300};
    idle_options *o = g_new0(idle_options, 1);
    for (size_t i = 0; i < G_N_ELEMENTS(USUAL); i++) o->secs[o->n++] = USUAL[i];
    if (idle_get(o) < 0) {
        /* in order among the usual ones */
        double current = model_number(SETTING_IDLE_TIMEOUT);
        int i = o->n++;
        for (; i > 0 && o->secs[i - 1] > current; i--) o->secs[i] = o->secs[i - 1];
        o->secs[i] = current;
    }
    char labels[6][48];
    const char *l[6];
    for (int i = 0; i < o->n; i++) {
        idle_title(o->secs[i], labels[i], sizeof labels[i]);
        l[i] = labels[i];
    }
    GtkWidget *row = widget_combo_row_new("Leave mouse mode when idle", NULL, l, o->n, idle_get, idle_set, o);
    g_object_set_data_full(G_OBJECT(row), "i3m-options", o, g_free);
    return row;
}

static GtkWidget *behaviour_group_new(void)
{
    GtkWidget *g = settings_group_new("Behaviour", NULL);
    AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(g);
    adw_preferences_group_add(group, hint_then_row_new());
    adw_preferences_group_add(group, widget_switch_row_new("Click where the hint lands", NULL, SETTING_HINT_CLICK));
    adw_preferences_group_add(group, idle_row_new());
    return g;
}

/* ---------------------------------------------------------------- the app */

/* i3 starts no autostart entries by itself: under the "Open at login" switch,
 * the line that makes it start i3-mouse. */
static void exec_note_follow(gpointer data)
{
    GtkWidget *row = data;
    gtk_widget_set_visible(row, model_open_at_login() && model_autostart_needs_exec());
}

static GtkWidget *exec_note_new(void)
{
    GtkWidget *row = adw_preferences_row_new();
    gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), FALSE);
    gtk_list_box_row_set_selectable(GTK_LIST_BOX_ROW(row), FALSE);
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "Add i3-mouse to your i3 config");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(box, 12);
    gtk_widget_set_margin_end(box, 12);
    gtk_widget_set_margin_top(box, 10);
    gtk_widget_set_margin_bottom(box, 12);
    GtkWidget *text = settings_caption_new("i3 does not start autostart entries by itself. Add this line to your "
                                           "i3 config so that i3 opens i3-mouse when you log in:");
    gtk_widget_set_margin_top(text, 0);
    gtk_box_append(GTK_BOX(box), text);
    gtk_box_append(GTK_BOX(box), settings_copy_line_new(model_exec_line()));
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    exec_note_follow(row);
    model_listen_widget(row, exec_note_follow, row);
    return row;
}

static void tray_note_follow(gpointer data)
{
    AdwActionRow *row = data;
    const char *note = model_show_tray() && !model()->tray_available
                           ? "No tray found. i3bar needs a bridge such as snixembed; KDE and GNOME with the "
                             "AppIndicator extension show it."
                           : "When hidden, open i3-mouse again from your app launcher to get here.";
    if (strcmp(adw_action_row_get_subtitle(row) ? adw_action_row_get_subtitle(row) : "", note))
        adw_action_row_set_subtitle(row, note);
}

static GtkWidget *tray_row_new(void)
{
    GtkWidget *row = widget_switch_row_new_custom("Show tray icon", NULL, model_show_tray, model_set_show_tray);
    tray_note_follow(row);
    model_listen_widget(row, tray_note_follow, row);
    return row;
}

static GtkWidget *app_group_new(void)
{
    GtkWidget *g = settings_group_new("App", NULL);
    AdwPreferencesGroup *group = ADW_PREFERENCES_GROUP(g);
    adw_preferences_group_add(group, widget_switch_row_new_custom("Open at login", NULL, model_open_at_login,
                                                                  model_set_open_at_login));
    adw_preferences_group_add(group, exec_note_new());
    adw_preferences_group_add(group, tray_row_new());
    adw_preferences_group_add(group, widget_switch_row_new_custom("Show keys when a mode starts",
                                                                  "The keys of the mode appear next to the pointer.",
                                                                  model_cheat_sheet_on_enter,
                                                                  model_set_cheat_sheet_on_enter));
    return g;
}

void settings_general_pane(settings_page *p)
{
    GtkWidget *page = adw_preferences_page_new();
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(status_group_new()));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(shortcuts_group_new()));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(behaviour_group_new()));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(app_group_new()));
    p->content = page;
    static const model_setting RESTORE[] = {SETTING_HINT_THEN, SETTING_HINT_CLICK, SETTING_IDLE_TIMEOUT};
    memcpy(p->restore, RESTORE, sizeof RESTORE);
    p->nrestore = G_N_ELEMENTS(RESTORE);
}
