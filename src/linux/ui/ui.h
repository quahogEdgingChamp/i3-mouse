/* The Linux user interface, GTK 4 and libadwaita: how its parts reach each
 * other. app.c owns the GtkApplication, the tray icon and which window is open;
 * the windows (settings.c, help.c, welcome.c) are built on request and follow
 * the model. The C twin of src/macos/ui/ (App.swift, Windows.swift).
 *
 * The model, the config store and the shared widgets are declared in
 * model.h, store.h and widgets.h. */
#ifndef I3M_UI_H
#define I3M_UI_H

#include <adwaita.h>

#include "../app.h"

typedef enum { UI_WINDOW_SETTINGS, UI_WINDOW_HELP, UI_WINDOW_WELCOME, UI_WINDOW_COUNT } ui_window_kind;

/* The panes of the Settings window, in sidebar order. */
typedef enum {
    PANE_GENERAL, PANE_MOVEMENT, PANE_SCROLLING, PANE_HINTS, PANE_APPEARANCE,
    PANE_KEYS, PANE_APPS, PANE_ADVANCED, PANE_ABOUT, PANE_COUNT
} settings_pane;

/* ---- app.c ---- */
GtkApplication *ui_app(void);
void ui_show(ui_window_kind kind);              /* opens it, or brings it forward */
void ui_show_settings(settings_pane pane);      /* opens Settings on that pane */
void ui_show_help(const char *topic);           /* opens Help on that topic: "customizing", ... */
void ui_close(ui_window_kind kind);
bool ui_is_open(ui_window_kind kind);

/* ---- the windows: each builds its window; app.c shows and remembers it ----
 * A window keeps itself up to date by listening to the model (model.h). */
GtkWindow *settings_window_new(GtkApplication *app);
void       settings_window_select(GtkWindow *settings, settings_pane pane);
GtkWindow *help_window_new(GtkApplication *app);
void       help_window_select(GtkWindow *help, const char *topic);   /* "getting-started", ... */
GtkWindow *welcome_window_new(GtkApplication *app);

#endif
