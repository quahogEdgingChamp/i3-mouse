/* STUB, replaced by the Help and Welcome piece. */
#include "ui.h"

GtkWindow *help_window_new(GtkApplication *app)
{
    GtkWindow *w = GTK_WINDOW(adw_application_window_new(app));
    gtk_window_set_title(w, "i3-mouse Help");
    gtk_window_set_default_size(w, 820, 620);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(w), gtk_label_new("Help"));
    return w;
}

void help_window_select(GtkWindow *help, const char *topic) { (void)help; (void)topic; }
