/* The shared widgets of the windows: see widgets.h. Bound rows keep a small
 * state struct on the row and a model listener for as long as the row lives;
 * `updating` stops a value the model pushes in from being written back. */
#include "widgets.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../describe.h"

double widget_font_scale(GtkWidget *w)
{
    int dpi = 0;
    g_object_get(gtk_widget_get_settings(w), "gtk-xft-dpi", &dpi, NULL);
    double scale = dpi > 0 ? dpi / 1024.0 / 96.0 / gtk_widget_get_scale_factor(w) : 1;
    return MAX(scale, 1.0);
}

/* ---------------------------------------------------------------- keys */

GtkWidget *widget_keycap_new(const char *text, bool prominent)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_widget_add_css_class(l, "keycap");
    if (prominent) gtk_widget_add_css_class(l, "prominent");
    gtk_widget_set_valign(l, GTK_ALIGN_CENTER);
    return l;
}

static GtkWidget *row_box(int spacing, const char *css_class)
{
    GtkWidget *b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, spacing);
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    if (css_class) gtk_widget_add_css_class(b, css_class);
    return b;
}

static GtkWidget *labelled(GtkWidget *w, const char *label)
{
    gtk_accessible_update_property(GTK_ACCESSIBLE(w), GTK_ACCESSIBLE_PROPERTY_LABEL, label, -1);
    return w;
}

GtkWidget *widget_chord_new(keyid key, unsigned mods, bool prominent)
{
    char parts[DESCRIBE_MAX_PARTS][32], text[64];
    int n = describe_chord_parts(key, mods, parts, DESCRIBE_MAX_PARTS);
    GtkWidget *box = row_box(3, "chord");
    for (int i = 0; i < n; i++) gtk_box_append(GTK_BOX(box), widget_keycap_new(parts[i], prominent));
    describe_chord(key, mods, text, sizeof text);
    return labelled(box, text);
}

GtkWidget *widget_chord_text_new(const char *chord, bool prominent)
{
    GtkWidget *box = row_box(3, "chord");
    /* "+" separates the keys, except where it is the key itself: "Ctrl++", "+" */
    const char *p = chord;
    while (*p) {
        const char *end = strchr(p + 1, '+');
        if (*p == '+' && (!p[1] || p[1] == '+')) end = p + 1;
        size_t len = end ? (size_t)(end - p) : strlen(p);
        g_autofree char *key = g_strndup(p, len);
        gtk_box_append(GTK_BOX(box), widget_keycap_new(key, prominent));
        p += len;
        if (*p == '+') p++;
    }
    return labelled(box, chord);
}

GtkWidget *widget_chords_new(const char *const *chords, int n)
{
    GtkWidget *box = row_box(8, NULL);
    for (int i = 0; i < n; i++) gtk_box_append(GTK_BOX(box), widget_chord_text_new(chords[i], false));
    return box;
}

GtkWidget *widget_keycaps_new(const char *const *keys, int n)
{
    GtkWidget *box = row_box(4, NULL);
    for (int i = 0; i < n; i++) gtk_box_append(GTK_BOX(box), widget_keycap_new(keys[i], false));
    return box;
}

/* ---------------------------------------------------------------- slider row */

typedef struct {
    model_setting  setting;
    double         min, max, step;
    slider_mapping mapping;
    int            decimals;
    char           unit[32];
    GtkRange      *scale;
    GtkLabel      *value;
    bool           updating;
} slider;

#define LOG_STEPS 1000.0

static double slider_position(const slider *s, double v)
{
    if (s->mapping == SLIDER_LINEAR) return v;
    return log(fmax(v, s->min) / s->min) / log(s->max / s->min) * LOG_STEPS;
}

static double slider_value(const slider *s, double pos)
{
    double v = s->mapping == SLIDER_LINEAR ? pos : s->min * pow(s->max / s->min, pos / LOG_STEPS);
    /* round to the step, then to its decimals: 3 * 0.1 is 0.30000000000000004 */
    double scale = pow(10, s->decimals);
    v = round(round(v / s->step) * s->step * scale) / scale;
    return fmin(fmax(v, s->min), s->max);
}

static void slider_show(slider *s, double v)
{
    char text[64];
    snprintf(text, sizeof text, "%.*f%s", s->decimals, v, s->unit);
    gtk_label_set_text(s->value, text);
}

static void slider_moved(GtkRange *r, gpointer data)
{
    slider *s = data;
    double v = slider_value(s, gtk_range_get_value(r));
    slider_show(s, v);
    if (!s->updating) model_set_number(s->setting, v);
}

static void slider_follow(gpointer data)
{
    slider *s = data;
    double v = model_number(s->setting);
    /* within half a step it is where it should be; moving it would make the
     * thumb jump under the pointer when a reload lands mid-drag */
    if (fabs(slider_value(s, gtk_range_get_value(s->scale)) - v) >= s->step / 2) {
        s->updating = true;
        gtk_range_set_value(s->scale, slider_position(s, v));
        s->updating = false;
    }
    slider_show(s, v);
}

/* Every slider is SLIDER_WIDTH long where the row has room. With large text
 * (Xft.dpi 192) the title and the value take more of the row, so there it may
 * shrink as far as the text grew. A size request can't say both, so a bin
 * around the scale asks for SLIDER_WIDTH and settles for the scale's own
 * request. */
#define SLIDER_WIDTH 200

static void slider_bin_measure(GtkWidget *bin, GtkOrientation o, int for_size, int *min, int *nat, int *min_base,
                               int *nat_base)
{
    gtk_widget_measure(gtk_widget_get_first_child(bin), o, for_size, min, nat, min_base, nat_base);
    if (o == GTK_ORIENTATION_HORIZONTAL) *nat = MAX(*nat, SLIDER_WIDTH);
}

static void slider_bin_allocate(GtkWidget *bin, int width, int height, int baseline)
{
    gtk_widget_allocate(gtk_widget_get_first_child(bin), width, height, baseline, NULL);
}

static GtkWidget *slider_bin_new(GtkWidget *scale)
{
    GtkWidget *bin = adw_bin_new();
    gtk_widget_set_layout_manager(bin, gtk_custom_layout_new(NULL, slider_bin_measure, slider_bin_allocate));
    adw_bin_set_child(ADW_BIN(bin), scale);
    return bin;
}

GtkWidget *widget_slider_row_new(const char *title, const char *subtitle, model_setting setting, double min,
                                 double max, double step, const char *unit, slider_mapping mapping)
{
    g_return_val_if_fail(model_setting_kind(setting) == SETTING_NUMBER && max > min && step > 0, NULL);
    slider *s = g_new0(slider, 1);
    *s = (slider){.setting = setting, .min = min, .max = max, .step = step, .mapping = mapping};
    if (mapping == SLIDER_LOG && min <= 0) s->mapping = SLIDER_LINEAR;
    while (s->decimals < 3 && fabs(step * pow(10, s->decimals) - round(step * pow(10, s->decimals))) > 1e-9)
        s->decimals++;
    snprintf(s->unit, sizeof s->unit, "%s", unit ? unit : "");

    GtkWidget *row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    if (subtitle) adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
    g_object_set_data_full(G_OBJECT(row), "i3m-slider", s, g_free);

    GtkAdjustment *adj = s->mapping == SLIDER_LINEAR ? gtk_adjustment_new(min, min, max, step, step * 10, 0)
                                                     : gtk_adjustment_new(0, 0, LOG_STEPS, 10, 100, 0);
    GtkWidget *scale = gtk_scale_new(GTK_ORIENTATION_HORIZONTAL, adj);
    gtk_scale_set_draw_value(GTK_SCALE(scale), FALSE);
    gtk_widget_set_size_request(scale, (int)(SLIDER_WIDTH / widget_font_scale(scale)), -1);
    gtk_widget_set_valign(scale, GTK_ALIGN_CENTER);
    labelled(scale, title);
    s->scale = GTK_RANGE(scale);

    GtkWidget *value = gtk_label_new(NULL);
    gtk_label_set_xalign(GTK_LABEL(value), 1);
    gtk_label_set_width_chars(GTK_LABEL(value), 9);
    gtk_widget_add_css_class(value, "numeric");
    gtk_widget_add_css_class(value, "dim-label");
    gtk_widget_set_valign(value, GTK_ALIGN_CENTER);
    s->value = GTK_LABEL(value);

    GtkWidget *box = row_box(10, NULL);
    gtk_box_append(GTK_BOX(box), slider_bin_new(scale));
    gtk_box_append(GTK_BOX(box), value);
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), box);

    s->updating = true;
    gtk_range_set_value(s->scale, slider_position(s, model_number(setting)));
    s->updating = false;
    slider_show(s, model_number(setting));
    g_signal_connect(scale, "value-changed", G_CALLBACK(slider_moved), s);
    model_listen_widget(row, slider_follow, s);
    return row;
}

/* ---------------------------------------------------------------- colour row */

typedef struct {
    model_setting         setting;
    GtkColorDialogButton *button;
    bool                  updating;
} color_row;

static uint32_t rgba_value(const GdkRGBA *c)
{
    double v[4] = {c->red, c->green, c->blue, c->alpha};
    uint32_t out = 0;
    for (int i = 0; i < 4; i++) out = out << 8 | (uint32_t)lround(fmin(fmax(v[i], 0), 1) * 255);
    return out;
}

static GdkRGBA rgba_color(uint32_t v)
{
    return (GdkRGBA){(v >> 24 & 0xff) / 255.f, (v >> 16 & 0xff) / 255.f, (v >> 8 & 0xff) / 255.f, (v & 0xff) / 255.f};
}

static void color_picked(GObject *o, GParamSpec *p, gpointer data)
{
    (void)o; (void)p;
    color_row *c = data;
    if (c->updating) return;
    model_set_color(c->setting, rgba_value(gtk_color_dialog_button_get_rgba(c->button)));
}

static void color_follow(gpointer data)
{
    color_row *c = data;
    uint32_t v = model_color(c->setting);
    if (rgba_value(gtk_color_dialog_button_get_rgba(c->button)) == v) return;
    GdkRGBA rgba = rgba_color(v);
    c->updating = true;
    gtk_color_dialog_button_set_rgba(c->button, &rgba);
    c->updating = false;
}

GtkWidget *widget_color_row_new(const char *title, const char *subtitle, model_setting setting)
{
    g_return_val_if_fail(model_setting_kind(setting) == SETTING_COLOR, NULL);
    color_row *c = g_new0(color_row, 1);
    c->setting = setting;
    GtkWidget *row = adw_action_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    if (subtitle) adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
    g_object_set_data_full(G_OBJECT(row), "i3m-color", c, g_free);

    GtkColorDialog *dialog = gtk_color_dialog_new();
    gtk_color_dialog_set_with_alpha(dialog, TRUE);
    gtk_color_dialog_set_title(dialog, title);
    GtkWidget *button = gtk_color_dialog_button_new(dialog);
    gtk_widget_set_valign(button, GTK_ALIGN_CENTER);
    labelled(button, title);
    c->button = GTK_COLOR_DIALOG_BUTTON(button);
    GdkRGBA rgba = rgba_color(model_color(setting));
    gtk_color_dialog_button_set_rgba(c->button, &rgba);
    adw_action_row_add_suffix(ADW_ACTION_ROW(row), button);
    adw_action_row_set_activatable_widget(ADW_ACTION_ROW(row), button);

    g_signal_connect(button, "notify::rgba", G_CALLBACK(color_picked), c);
    model_listen_widget(row, color_follow, c);
    return row;
}

/* ---------------------------------------------------------------- switch rows */

typedef struct {
    model_setting setting;           /* SETTING_COUNT: use get and set */
    bool        (*get)(void);
    void        (*set)(bool);
    AdwSwitchRow *row;
    bool          updating;
} switch_row;

static bool switch_get(const switch_row *s) { return s->get ? s->get() : model_flag(s->setting); }

static void switch_flipped(GObject *o, GParamSpec *p, gpointer data)
{
    (void)o; (void)p;
    switch_row *s = data;
    bool on = adw_switch_row_get_active(s->row);
    /* switch_follow putting back what a refusing setter kept (open at login
     * without a writable folder) notifies late, after `updating`: setting it
     * again would clear the error that says why */
    if (s->updating || on == switch_get(s)) return;
    if (s->set) s->set(on);
    else model_set_flag(s->setting, on);
}

static void switch_follow(gpointer data)
{
    switch_row *s = data;
    bool on = switch_get(s);
    if (adw_switch_row_get_active(s->row) == on) return;
    s->updating = true;
    adw_switch_row_set_active(s->row, on);
    s->updating = false;
}

static GtkWidget *switch_row_new(const char *title, const char *subtitle, switch_row *s)
{
    GtkWidget *row = adw_switch_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    if (subtitle) adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
    s->row = ADW_SWITCH_ROW(row);
    g_object_set_data_full(G_OBJECT(row), "i3m-switch", s, g_free);
    s->updating = true;
    adw_switch_row_set_active(s->row, switch_get(s));
    s->updating = false;
    g_signal_connect(row, "notify::active", G_CALLBACK(switch_flipped), s);
    model_listen_widget(row, switch_follow, s);
    return row;
}

GtkWidget *widget_switch_row_new(const char *title, const char *subtitle, model_setting setting)
{
    g_return_val_if_fail(model_setting_kind(setting) == SETTING_FLAG, NULL);
    switch_row *s = g_new0(switch_row, 1);
    s->setting = setting;
    return switch_row_new(title, subtitle, s);
}

GtkWidget *widget_switch_row_new_custom(const char *title, const char *subtitle, bool (*get)(void), void (*set)(bool))
{
    switch_row *s = g_new0(switch_row, 1);
    s->setting = SETTING_COUNT;
    s->get = get;
    s->set = set;
    return switch_row_new(title, subtitle, s);
}

/* ---------------------------------------------------------------- combo rows */

typedef struct {
    int         (*get)(gpointer data);
    void        (*set)(int index, gpointer data);
    gpointer      data;
    AdwComboRow  *row;
    GtkStringList *list;
    guint         n;              /* the caller's labels; one more while the value is none of them */
    bool          updating;
} combo_row;

#define COMBO_OTHER "Set in config file"

static void combo_chosen(GObject *o, GParamSpec *p, gpointer data)
{
    (void)o; (void)p;
    combo_row *c = data;
    guint i = adw_combo_row_get_selected(c->row);
    /* the model's own value coming back is no choice of the user's */
    if (!c->updating && i < c->n && (int)i != c->get(c->data)) c->set((int)i, c->data);
}

/* A value that is none of the choices (Ctrl+Shift written by hand) shows as
 * one more choice, "Set in config file", so that picking any real one writes
 * it. A combo row always has a choice selected, so it can't show none. */
static void combo_show(combo_row *c)
{
    int i = c->get(c->data);
    bool known = i >= 0 && (guint)i < c->n;
    guint want = known ? (guint)i : c->n;
    bool other = g_list_model_get_n_items(G_LIST_MODEL(c->list)) > c->n;
    c->updating = true;
    if (!known && !other) gtk_string_list_append(c->list, COMBO_OTHER);
    if (adw_combo_row_get_selected(c->row) != want) adw_combo_row_set_selected(c->row, want);
    if (known && other) gtk_string_list_remove(c->list, c->n);
    c->updating = false;
}

static void combo_follow(gpointer data) { combo_show(data); }

GtkWidget *widget_combo_row_new(const char *title, const char *subtitle, const char *const *labels, int n,
                                int (*get)(gpointer data), void (*set)(int index, gpointer data), gpointer data)
{
    combo_row *c = g_new0(combo_row, 1);
    *c = (combo_row){get, set, data, NULL, gtk_string_list_new(NULL), (guint)MAX(n, 0), false};
    GtkWidget *row = adw_combo_row_new();
    adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), title);
    if (subtitle) adw_action_row_set_subtitle(ADW_ACTION_ROW(row), subtitle);
    c->row = ADW_COMBO_ROW(row);
    g_object_set_data_full(G_OBJECT(row), "i3m-combo", c, g_free);

    for (int i = 0; i < n; i++) gtk_string_list_append(c->list, labels[i]);
    c->updating = true;
    adw_combo_row_set_model(c->row, G_LIST_MODEL(c->list));   /* the row keeps the list alive */
    c->updating = false;
    g_object_unref(c->list);
    combo_show(c);
    g_signal_connect(row, "notify::selected", G_CALLBACK(combo_chosen), c);
    model_listen_widget(row, combo_follow, c);
    return row;
}

static const unsigned MODIFIER_BITS[] = {0, MOD_SHIFT, MOD_CTRL, MOD_ALT, MOD_SUPER};

static int modifier_get(gpointer data)
{
    unsigned bits = model_modifier((model_setting)GPOINTER_TO_INT(data));
    for (size_t i = 0; i < G_N_ELEMENTS(MODIFIER_BITS); i++)
        if (MODIFIER_BITS[i] == bits) return (int)i;
    return -1;
}

static void modifier_set(int index, gpointer data)
{
    model_set_modifier((model_setting)GPOINTER_TO_INT(data), MODIFIER_BITS[index]);
}

GtkWidget *widget_modifier_row_new(const char *title, const char *subtitle, model_setting setting)
{
    g_return_val_if_fail(model_setting_kind(setting) == SETTING_MODIFIER, NULL);
    const char *labels[G_N_ELEMENTS(MODIFIER_BITS)];
    for (size_t i = 0; i < G_N_ELEMENTS(MODIFIER_BITS); i++) labels[i] = describe_modifier(MODIFIER_BITS[i]);
    return widget_combo_row_new(title, subtitle, labels, G_N_ELEMENTS(MODIFIER_BITS), modifier_get, modifier_set,
                                GINT_TO_POINTER(setting));
}

/* ---------------------------------------------------------------- sidebar */

typedef struct {
    widget_sidebar_fn on_select;
    gpointer          data;
} sidebar;

static const char *row_id(GtkListBoxRow *row) { return row ? g_object_get_data(G_OBJECT(row), "i3m-id") : NULL; }

static void sidebar_selected(GtkListBox *list, GtkListBoxRow *row, gpointer data)
{
    (void)list;
    sidebar *s = data;
    if (row && s->on_select) s->on_select(row_id(row), s->data);
}

GtkWidget *widget_sidebar_new(widget_sidebar_fn on_select, gpointer data)
{
    sidebar *s = g_new0(sidebar, 1);
    *s = (sidebar){on_select, data};
    GtkWidget *list = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_BROWSE);
    gtk_widget_add_css_class(list, "navigation-sidebar");
    gtk_widget_add_css_class(list, "i3m-sidebar");
    g_object_set_data_full(G_OBJECT(list), "i3m-sidebar", s, g_free);
    g_signal_connect(list, "row-selected", G_CALLBACK(sidebar_selected), s);
    return list;
}

void widget_sidebar_add(GtkWidget *list, const char *id, const char *icon_name, const char *title)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    GtkWidget *icon = gtk_image_new_from_icon_name(icon_name);
    gtk_accessible_update_property(GTK_ACCESSIBLE(icon), GTK_ACCESSIBLE_PROPERTY_LABEL, "", -1);
    GtkWidget *label = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_ellipsize(GTK_LABEL(label), PANGO_ELLIPSIZE_END);
    gtk_box_append(GTK_BOX(box), icon);
    gtk_box_append(GTK_BOX(box), label);

    GtkWidget *row = gtk_list_box_row_new();
    gtk_list_box_row_set_child(GTK_LIST_BOX_ROW(row), box);
    g_object_set_data_full(G_OBJECT(row), "i3m-id", g_strdup(id), g_free);
    labelled(row, title);
    gtk_list_box_append(GTK_LIST_BOX(list), row);
}

static GtkListBoxRow *find_row(GtkWidget *list, const char *id)
{
    for (int i = 0;; i++) {
        GtkListBoxRow *row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(list), i);
        if (!row || !g_strcmp0(row_id(row), id)) return row;
    }
}

void widget_sidebar_select(GtkWidget *list, const char *id)
{
    GtkListBoxRow *row = find_row(list, id);
    if (!row) return;
    if (row != gtk_list_box_get_selected_row(GTK_LIST_BOX(list))) {
        gtk_list_box_select_row(GTK_LIST_BOX(list), row);   /* row-selected calls on_select */
        return;
    }
    sidebar *s = g_object_get_data(G_OBJECT(list), "i3m-sidebar");
    if (s->on_select) s->on_select(id, s->data);
}

const char *widget_sidebar_selected(GtkWidget *list) { return row_id(gtk_list_box_get_selected_row(GTK_LIST_BOX(list))); }

void widget_sidebar_set_row_visible(GtkWidget *list, const char *id, bool visible)
{
    GtkListBoxRow *row = find_row(list, id);
    if (row) gtk_widget_set_visible(GTK_WIDGET(row), visible);
}

/* ---------------------------------------------------------------- help and welcome parts */

static GtkWidget *text_label(const char *markup, const char *css_class)
{
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), markup);
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_hexpand(l, TRUE);
    if (css_class) gtk_widget_add_css_class(l, css_class);
    return l;
}

GtkWidget *widget_callout_new(const char *icon_name, const char *title, const char *markup)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_add_css_class(box, "callout");
    GtkWidget *icon = gtk_image_new_from_icon_name(icon_name ? icon_name : "dialog-information-symbolic");
    gtk_widget_set_valign(icon, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(box), icon);
    GtkWidget *text = gtk_box_new(GTK_ORIENTATION_VERTICAL, 3);
    if (title) {
        GtkWidget *t = gtk_label_new(title);
        gtk_label_set_xalign(GTK_LABEL(t), 0);
        gtk_label_set_wrap(GTK_LABEL(t), TRUE);
        gtk_widget_add_css_class(t, "heading");
        gtk_box_append(GTK_BOX(text), t);
    }
    GtkWidget *body = text_label(markup, NULL);
    gtk_box_append(GTK_BOX(text), body);
    gtk_box_append(GTK_BOX(box), text);
    g_object_set_data(G_OBJECT(box), "i3m-text", body);
    return box;
}

GtkWidget *widget_warning_new(const char *title, const char *markup)
{
    GtkWidget *box = widget_callout_new("i3m-warning-symbolic", title, markup);
    gtk_widget_add_css_class(box, "callout-warning");
    return box;
}

void widget_callout_set_markup(GtkWidget *callout, const char *markup)
{
    GtkLabel *body = g_object_get_data(G_OBJECT(callout), "i3m-text");
    if (body && strcmp(gtk_label_get_label(body), markup)) gtk_label_set_markup(body, markup);
}

GtkWidget *widget_step_new(int number, const char *title, GtkWidget *keys, const char *markup)
{
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_add_css_class(box, "step");
    char n[16];
    snprintf(n, sizeof n, "%d", number);
    GtkWidget *num = gtk_label_new(n);
    gtk_widget_add_css_class(num, "step-number");
    gtk_widget_set_valign(num, GTK_ALIGN_START);
    gtk_accessible_update_state(GTK_ACCESSIBLE(num), GTK_ACCESSIBLE_STATE_HIDDEN, TRUE, -1);
    gtk_box_append(GTK_BOX(box), num);

    GtkWidget *col = gtk_box_new(GTK_ORIENTATION_VERTICAL, 5);
    GtkWidget *head = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    GtkWidget *t = gtk_label_new(title);
    gtk_label_set_xalign(GTK_LABEL(t), 0);
    gtk_widget_add_css_class(t, "heading");
    gtk_box_append(GTK_BOX(head), t);
    if (keys) gtk_box_append(GTK_BOX(head), keys);
    gtk_box_append(GTK_BOX(col), head);
    if (markup) gtk_box_append(GTK_BOX(col), text_label(markup, "dim-label"));
    gtk_box_append(GTK_BOX(box), col);
    return box;
}

static void paint_logo(GtkDrawingArea *a, cairo_t *cr, int w, int h, gpointer data)
{
    (void)a; (void)data;
    double size = MIN(w, h);
    cairo_translate(cr, (w - size) / 2, (h - size) / 2);
    draw_app_icon(cr, size);
}

GtkWidget *widget_logo_new(int size)
{
    GtkWidget *a = g_object_new(GTK_TYPE_DRAWING_AREA, "accessible-role", GTK_ACCESSIBLE_ROLE_IMG, NULL);
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(a), size);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(a), size);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a), paint_logo, NULL, NULL);
    gtk_widget_set_halign(a, GTK_ALIGN_CENTER);
    return labelled(a, "i3-mouse");
}

static void paint_glyph(GtkDrawingArea *a, cairo_t *cr, int w, int h, gpointer data)
{
    GdkRGBA c;
    gtk_widget_get_color(GTK_WIDGET(a), &c);
    double size = MIN(w, h);
    cairo_translate(cr, (w - size) / 2, (h - size) / 2);
    draw_glyph(cr, size, (draw_glyph_kind)GPOINTER_TO_INT(data), rgba_value(&c));
}

GtkWidget *widget_glyph_new(draw_glyph_kind glyph, int size)
{
    GtkWidget *a = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(a), size);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(a), size);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(a), paint_glyph, GINT_TO_POINTER(glyph), NULL);
    gtk_widget_set_valign(a, GTK_ALIGN_CENTER);
    return a;
}

/* ---------------------------------------------------------------- status dot */

static const char *const DOT_CLASSES[] = {"ready", "paused", "attention", "problem"};

void widget_status_dot_set(GtkWidget *dot, model_status_kind kind)
{
    for (size_t i = 0; i < G_N_ELEMENTS(DOT_CLASSES); i++) gtk_widget_remove_css_class(dot, DOT_CLASSES[i]);
    gtk_widget_add_css_class(dot, DOT_CLASSES[kind]);
}

GtkWidget *widget_status_dot_new(model_status_kind kind)
{
    GtkWidget *dot = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_widget_add_css_class(dot, "status-dot");
    gtk_widget_set_valign(dot, GTK_ALIGN_CENTER);
    gtk_widget_set_halign(dot, GTK_ALIGN_CENTER);
    widget_status_dot_set(dot, kind);
    return dot;
}
