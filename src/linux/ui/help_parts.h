/* The building blocks of the Help pages and the Welcome window, on top of the
 * shared widgets of widgets.h: text, key rows, cards, code and buttons. The C
 * twin of the parts in src/macos/ui/HelpParts.swift that widgets.h does not
 * cover (callouts, steps, keycaps and the logo are there).
 *
 * Text is Pango markup. What shows a chord, a path or a setting is "live": it
 * is built by a function and built again whenever the model changes, so a
 * shortcut changed in Settings reaches Help at once. */
#ifndef I3M_UI_HELP_PARTS_H
#define I3M_UI_HELP_PARTS_H

#include "widgets.h"

/* Loads the few styles of these parts (once). Call before building any. */
void parts_init(void);

/* Builds the markup, or the keys, of a live part; the caller frees the result.
 * Called again on every model change; the part is touched only when it differs. */
typedef char *(*part_text_fn)(void);

/* ---- text ---- */

/* Body text that wraps, with Pango markup (<b>, <i>, <tt>). */
GtkWidget *part_text(const char *markup);
/* The same, dimmed: the note under a paragraph. */
GtkWidget *part_note(const char *markup);
GtkWidget *part_live_text(part_text_fn fn, bool dim);
/* A warning callout (widget_warning_new) with live text; hidden while the text is "". */
GtkWidget *part_live_warning(const char *title, part_text_fn fn);
/* Keys as caps side by side. `spec` is display chords separated by spaces:
 * "H J K L", "Esc I Q Super+M". */
GtkWidget *part_keys(const char *spec);
GtkWidget *part_live_keys(part_text_fn spec);

/* ---- layout ---- */

/* The page of a topic: a column with the icon badge and the title on top. */
GtkWidget *part_page_new(const char *icon, const char *title);
/* A headed group of parts at the end of `parent`; returns the box to add to. */
GtkWidget *part_section(GtkWidget *parent, const char *title);
/* A rounded panel for parts that belong together. */
GtkWidget *part_card(GtkWidget *parent, int spacing);
void       part_add(GtkWidget *parent, GtkWidget *child);

/* Keys on the left, what they do on the right. Rows added to the same parent
 * share the width of the keys column. */
GtkWidget *part_key_row(GtkWidget *parent, GtkWidget *keys, GtkWidget *text);
/* Makes the rows added to `parent` line up with those added to `owner`. */
void       part_share_columns(GtkWidget *parent, GtkWidget *owner);
/* A name and what it means, for the lists of settings and commands. */
GtkWidget *part_ref_row(GtkWidget *parent, const char *name, const char *markup, bool mono);
/* A small heading in the accent colour over a group of rows. */
GtkWidget *part_group_label(GtkWidget *parent, const char *text);
/* A numbered step whose text is live. */
GtkWidget *part_step_live(GtkWidget *parent, int number, const char *title, GtkWidget *keys, part_text_fn text);
/* Monospaced, selectable text for config lines and commands. Lines never
 * wrap, so a command never breaks in two: a long one scrolls sideways. */
GtkWidget *part_code(GtkWidget *parent, const char *text);
/* Changes the text of a block made by part_code. */
void       part_code_set(GtkWidget *code, const char *text);
/* A part_code block whose text is live. */
GtkWidget *part_live_code(GtkWidget *parent, part_text_fn fn);
/* A "Copy" button for the text of a part_code block, to go under it; it says
 * "Copied" for a moment. */
GtkWidget *part_copy_button(GtkWidget *code);
/* A tray glyph in a small plate with its name and meaning. */
GtkWidget *part_tray_row(GtkWidget *parent, draw_glyph_kind glyph, const char *name, const char *markup);

/* The chord of the default mode that starts `mode`, for display ("Super+M"); the
 * default one when the config has none. Free it. */
char *part_activation_chord(const char *mode);

/* ---- buttons that sit under a paragraph ---- */

GtkWidget *part_buttons(GtkWidget *parent);
/* The callback gets the button and `data`; the window is gtk_widget_get_root(button). */
GtkWidget *part_button(GtkWidget *row, const char *label, bool suggested, GCallback callback, gpointer data);

/* A button that opens Settings on `pane`. */
GtkWidget *part_settings_button(GtkWidget *row, const char *label, settings_pane pane);

/* ---- text of every label under a widget, for searching ---- */

char *part_collect_text(GtkWidget *root);

#endif
