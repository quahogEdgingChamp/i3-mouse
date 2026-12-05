/* The shared look of the Settings, Help and Welcome windows: keycaps, rows
 * bound to the model, the sidebar, callouts, steps, the logo and the status
 * dot. The C twin of Keys.swift (KeyCap), Sidebar.swift, SettingsComponents.swift
 * and HelpParts.swift. The styles live in resources/style.css.
 *
 * Rows bound to a setting show its value, write the user's changes through
 * the model (and so to the config file), and follow the model while they live. */
#ifndef I3M_UI_WIDGETS_H
#define I3M_UI_WIDGETS_H

#include "../draw.h"
#include "model.h"

/* How much larger than at 96 dpi GTK draws the text of `w`: Xft.dpi (GTK's
 * gtk-xft-dpi) over 96, less what the scale factor already covers. On X11
 * GTK keeps scale factor 1 at Xft.dpi 192 and draws text twice as large, so
 * sizes chosen for 96 dpi text must grow with it. At least 1. */
double widget_font_scale(GtkWidget *w);

/* ---- keys ---- */

/* One key as a small cap ("Super", "M", "Space"); prominent ones are teal. */
GtkWidget *widget_keycap_new(const char *text, bool prominent);
/* A chord as caps side by side: Super+Shift+M becomes [Super] [Shift] [M] (describe_chord_parts). */
GtkWidget *widget_chord_new(keyid key, unsigned mods, bool prominent);
/* A chord written for display ("Shift+O", "Ctrl++", "←") as caps side by side. */
GtkWidget *widget_chord_text_new(const char *chord, bool prominent);
/* Several display chords in a row, a little apart, e.g. the keys of a describe_row. */
GtkWidget *widget_chords_new(const char *const *chords, int n);
/* Separate single keys in a row ("H", "J", "K", "L"), one cap each. */
GtkWidget *widget_keycaps_new(const char *const *keys, int n);

/* ---- rows bound to the model (all AdwActionRow or subclasses, for an AdwPreferencesGroup) ---- */

typedef enum { SLIDER_LINEAR, SLIDER_LOG } slider_mapping;

/* A number setting as a slider with its value and unit on the right ("300 pt/s");
 * values are rounded to `step`, which also sets the decimals shown; SLIDER_LOG
 * spreads a wide range evenly (min must be > 0). `unit` is appended as given,
 * so pass " pt/s" or "×". Subtitle may be NULL; change it with adw_action_row_set_subtitle. */
GtkWidget *widget_slider_row_new(const char *title, const char *subtitle, model_setting setting, double min,
                                 double max, double step, const char *unit, slider_mapping mapping);
/* A colour setting as a colour button with alpha. */
GtkWidget *widget_color_row_new(const char *title, const char *subtitle, model_setting setting);
/* A yes/no setting as an AdwSwitchRow. */
GtkWidget *widget_switch_row_new(const char *title, const char *subtitle, model_setting setting);
/* An AdwSwitchRow on a getter and a setter, e.g. model_paused / model_set_paused,
 * model_show_tray / model_set_show_tray, model_open_at_login / model_set_open_at_login. */
GtkWidget *widget_switch_row_new_custom(const char *title, const char *subtitle, bool (*get)(void),
                                        void (*set)(bool));
/* A modifier setting as an AdwComboRow of None, Shift, Ctrl, Alt and Super (others: "Set in config file"). */
GtkWidget *widget_modifier_row_new(const char *title, const char *subtitle, model_setting setting);
/* An AdwComboRow of fixed labels on a getter and a setter of the chosen index;
 * when the getter returns -1 (a value none of the labels stands for) the row
 * shows one more choice, "Set in config file", and picking a real one writes it. */
GtkWidget *widget_combo_row_new(const char *title, const char *subtitle, const char *const *labels, int n,
                                int (*get)(gpointer data), void (*set)(int index, gpointer data), gpointer data);

/* ---- sidebar (Settings and Help) ---- */

/* Called with the id of the row the user (or widget_sidebar_select) chose. */
typedef void (*widget_sidebar_fn)(const char *id, gpointer data);
/* A GtkListBox in the navigation-sidebar style with the teal selection; arrow keys move it. */
GtkWidget  *widget_sidebar_new(widget_sidebar_fn on_select, gpointer data);
/* Adds a row: a symbolic icon (e.g. "emblem-system-symbolic") and a title, known by `id`. */
void        widget_sidebar_add(GtkWidget *sidebar, const char *id, const char *icon_name, const char *title);
/* Selects the row with `id` and calls on_select, also when it was selected already. */
void        widget_sidebar_select(GtkWidget *sidebar, const char *id);
/* The id of the selected row, or NULL. */
const char *widget_sidebar_selected(GtkWidget *sidebar);
/* Shows or hides a row, e.g. for Help's search. */
void        widget_sidebar_set_row_visible(GtkWidget *sidebar, const char *id, bool visible);

/* ---- help and welcome parts ---- */

/* A teal-tinted box with an icon, an optional bold title and Pango markup text. */
GtkWidget *widget_callout_new(const char *icon_name, const char *title, const char *markup);
/* The same tinted amber with the warning icon: a taken shortcut, a config
 * error, something that keeps i3-mouse from working. */
GtkWidget *widget_warning_new(const char *title, const char *markup);
/* Changes the text of a callout or a warning. */
void       widget_callout_set_markup(GtkWidget *callout, const char *markup);
/* A numbered step: a teal circle, the title, optional keys (any widget, e.g.
 * widget_chord_new) after it, and a dimmed markup line under it. */
GtkWidget *widget_step_new(int number, const char *title, GtkWidget *keys, const char *markup);
/* The app icon (draw_app_icon), `size` pixels square. */
GtkWidget *widget_logo_new(int size);
/* A tray glyph (draw_glyph) in the text colour, for a legend of the tray icons. */
GtkWidget *widget_glyph_new(draw_glyph_kind glyph, int size);

/* ---- status ---- */

/* A small round dot: green ready, grey paused, amber attention, red problem. */
GtkWidget *widget_status_dot_new(model_status_kind kind);
/* Changes the colour of a status dot. */
void       widget_status_dot_set(GtkWidget *dot, model_status_kind kind);

#endif
