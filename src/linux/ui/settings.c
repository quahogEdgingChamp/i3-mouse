/* STUB, replaced by the Settings piece. */
#include "ui.h"

GtkWindow *settings_window_new(GtkApplication *app)
{
    GtkWindow *w = GTK_WINDOW(adw_application_window_new(app));
    gtk_window_set_title(w, "i3-mouse Settings");
    gtk_window_set_default_size(w, 780, 560);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(w), gtk_label_new("Settings"));
    return w;
}

void settings_window_select(GtkWindow *settings, settings_pane pane) { (void)settings; (void)pane; }
