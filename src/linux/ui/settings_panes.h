/* What the panes of the Settings window share with the window around them
 * (settings.c): each pane fills a settings_page, and settings.c puts it in a
 * frame with a header bar, the write error banner and the "Restore defaults"
 * bar. The C twin of SettingsComponents.swift (PaneFrame, Caption, ...). */
#ifndef I3M_UI_SETTINGS_PANES_H
#define I3M_UI_SETTINGS_PANES_H

#include "widgets.h"

#define SETTINGS_MAX_RESTORE 12

/* A pane as its builder hands it over. */
typedef struct {
    GtkWidget    *content;                          /* usually an AdwPreferencesPage */
    GtkWidget    *top;                              /* pinned under the header bar, or NULL */
    GtkWidget    *bottom;                           /* a bar of the pane's own, or NULL */
    model_setting restore[SETTINGS_MAX_RESTORE];    /* what "Restore defaults" writes back */
    int           nrestore;                         /* 0: the pane has no such button */
} settings_page;

/* ---- the panes: settings_general.c, settings_values.c, settings_more.c, settings_apps.c ---- */

void settings_general_pane(settings_page *p);
void settings_movement_pane(settings_page *p);
void settings_scrolling_pane(settings_page *p);
void settings_hints_pane(settings_page *p);
void settings_appearance_pane(settings_page *p);
void settings_keys_pane(settings_page *p);
void settings_apps_pane(settings_page *p);
void settings_advanced_pane(settings_page *p);
void settings_about_pane(settings_page *p);

/* ---- the previews: settings_preview.c ---- */

/* Hint labels made of the first hint characters, as the overlay draws them. */
GtkWidget *settings_hint_preview_new(void);
/* The pointer ring, the ring while dragging, hint labels and the grid on a
 * stand-in desktop, each with a caption: the card on top of Appearance. */
GtkWidget *settings_appearance_preview_new(void);

/* ---- parts the panes share: settings.c ---- */

/* An AdwPreferencesGroup; title and description may be NULL. */
GtkWidget *settings_group_new(const char *title, const char *description);
/* Small dimmed text that wraps, e.g. under a group. Markup. */
GtkWidget *settings_caption_new(const char *markup);
/* A line to paste somewhere else (an i3 config line) in a monospace box with
 * a Copy button. The text can be changed later with settings_copy_line_set. */
GtkWidget *settings_copy_line_new(const char *text);
void       settings_copy_line_set(GtkWidget *line, const char *text);
/* A row of buttons, left-aligned, for under a group. */
GtkWidget *settings_button_box_new(void);
GtkWidget *settings_button_new(GtkWidget *box, const char *label, GCallback clicked, gpointer data);
/* A short note at the bottom of the window ("Copied"). */
void       settings_toast(GtkWidget *any, const char *text);
/* The window a widget is in, for dialogs and file launchers. */
GtkWindow *settings_window_of(GtkWidget *w);
/* Writes pending changes, then reads the config file again. */
void       settings_reload_config(void);
/* Opens Help, or the Welcome window. */
void       settings_open_help(GtkButton *b, gpointer data);
void       settings_open_welcome(GtkButton *b, gpointer data);

#endif
