/* STUB, replaced by the Help and Welcome piece. */
#include "ui.h"

GtkWindow *welcome_window_new(GtkApplication *app)
{
    GtkWindow *w = GTK_WINDOW(adw_application_window_new(app));
    gtk_window_set_title(w, "Welcome to i3-mouse");
    gtk_window_set_default_size(w, 560, 600);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(w), gtk_label_new("Welcome"));
    return w;
}
