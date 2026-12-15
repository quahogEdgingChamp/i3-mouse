/* The app around the engine: the GtkApplication (one copy at a time, and the
 * actions `i3-mouse --mode normal` and friends reach), which window is open,
 * the cheat sheet, and the entry points of app.h. The C twin of
 * src/macos/ui/App.swift and Windows.swift. */
#include <locale.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <gtk/gtk.h>   /* for GDK_WINDOWING_X11 */
#ifdef GDK_WINDOWING_X11
#include <X11/Xutil.h>
#include <gdk/x11/gdkx.h>
#endif

#include "../../engine.h"
#include "model.h"
#include "shell.h"
#include "store.h"
#include "updater.h"
#include "widgets.h"

static AdwApplication *app;
static GtkWindow *windows[UI_WINDOW_COUNT];
static bool skip_activate;   /* g_application_run activates once at start; that is not a request */
static bool quitting;

bool ui_gtk_init(void)
{
    static bool done, ok;
    if (done) return ok;
    done = true;
    ok = gtk_init_check();
    if (!ok) return false;
    /* GTK took the locale from the environment; the config parser reads "0.2"
     * with strtod, which a German locale would read as 0 */
    setlocale(LC_NUMERIC, "C");
    /* settings.ini often asks GTK apps for a dark theme. libadwaita warns about
     * that setting and follows AdwStyleManager (the desktop's own preference)
     * instead, so clear it before libadwaita starts. */
    g_object_set(gtk_settings_get_default(), "gtk-application-prefer-dark-theme", FALSE, NULL);
    return true;
}

GtkApplication *ui_app(void) { return GTK_APPLICATION(app); }

/* ---------------------------------------------------------------- windows */

static void forget(GtkWidget *w, gpointer data)
{
    ui_window_kind kind = GPOINTER_TO_INT(data);
    if (windows[kind] != GTK_WINDOW(w)) return;
    windows[kind] = NULL;
    if (kind == UI_WINDOW_SETTINGS) {
        store_flush();
        model_capture_stop();   /* never leave the recorder or key viewer listening */
    }
    if (kind == UI_WINDOW_WELCOME && !quitting) model_set_onboarded(true);
}

/* i3 floats a window whose smallest and largest sizes are the same, but it
 * looks only when the window first maps, and GTK says so only after mapping.
 * So say it before, with the size GTK is about to choose. The GDK X11 calls
 * are deprecated because GTK 5 drops X11; i3 is X11 only. */
void ui_set_fixed_size(GtkWindow *w)
{
    gtk_window_set_resizable(w, FALSE);
    /* the sizes in the code are for 96 dpi text; once per window */
    int dw, dh;
    gtk_window_get_default_size(w, &dw, &dh);
    if (!g_object_get_data(G_OBJECT(w), "i3m-font-scaled")) {
        double scale = widget_font_scale(GTK_WIDGET(w));
        if (dw > 0) dw = (int)(dw * scale);
        if (dh > 0) dh = (int)(dh * scale);
        gtk_window_set_default_size(w, dw, dh);
        g_object_set_data(G_OBJECT(w), "i3m-font-scaled", GINT_TO_POINTER(1));
    }
#ifdef GDK_WINDOWING_X11
    gtk_widget_realize(GTK_WIDGET(w));
    GdkSurface *surface = gtk_native_get_surface(GTK_NATIVE(w));
    if (!GDK_IS_X11_SURFACE(surface)) return;
    int min, nat;
    gtk_widget_measure(GTK_WIDGET(w), GTK_ORIENTATION_HORIZONTAL, -1, &min, &nat, NULL, NULL);
    int width = dw > 0 ? MAX(dw, min) : nat;
    gtk_widget_measure(GTK_WIDGET(w), GTK_ORIENTATION_VERTICAL, width, &min, &nat, NULL, NULL);
    int height = dh > 0 ? MAX(dh, min) : nat;
    XSizeHints hints = {.flags = PMinSize | PMaxSize, .min_width = width, .max_width = width,
                        .min_height = height, .max_height = height};
    G_GNUC_BEGIN_IGNORE_DEPRECATIONS
    XSetWMNormalHints(gdk_x11_display_get_xdisplay(gdk_surface_get_display(surface)),
                      gdk_x11_surface_get_xid(surface), &hints);
    G_GNUC_END_IGNORE_DEPRECATIONS
#endif
}

static GtkWindow *make(ui_window_kind kind)
{
    GtkApplication *a = GTK_APPLICATION(app);
    GtkWindow *w;
    switch (kind) {
    case UI_WINDOW_SETTINGS:
        w = settings_window_new(a);
        settings_window_select(w, model()->prefs.settings_pane);
        break;
    case UI_WINDOW_HELP: w = help_window_new(a); break;
    default: w = welcome_window_new(a); break;
    }
    /* Settings and Welcome float at their own size; Help is for reading and
     * may be tiled and resized like any window */
    if (kind != UI_WINDOW_HELP) ui_set_fixed_size(w);
    g_signal_connect(w, "destroy", G_CALLBACK(forget), GINT_TO_POINTER(kind));
    return w;
}

void ui_show(ui_window_kind kind)
{
    if (!app || quitting || kind >= UI_WINDOW_COUNT) return;
    if (!windows[kind]) windows[kind] = make(kind);
    gtk_window_present(windows[kind]);
}

void ui_show_settings(settings_pane pane)
{
    model_set_settings_pane(pane);
    ui_show(UI_WINDOW_SETTINGS);
    if (windows[UI_WINDOW_SETTINGS]) settings_window_select(windows[UI_WINDOW_SETTINGS], pane);
}

void ui_show_help(const char *topic)
{
    ui_show(UI_WINDOW_HELP);
    if (windows[UI_WINDOW_HELP]) help_window_select(windows[UI_WINDOW_HELP], topic);
}

void ui_close(ui_window_kind kind)
{
    if (kind < UI_WINDOW_COUNT && windows[kind]) gtk_window_close(windows[kind]);
}

bool ui_is_open(ui_window_kind kind)
{
    return kind < UI_WINDOW_COUNT && windows[kind] && gtk_widget_get_visible(GTK_WIDGET(windows[kind]));
}

void ui_activate(void) { ui_show(model_setup_needed() ? UI_WINDOW_WELCOME : UI_WINDOW_SETTINGS); }

void ui_toggle_cheat_sheet(void) { app_cheat_sheet(!app_cheat_sheet_visible()); }

/* ---------------------------------------------------------------- actions */

static void act_mode(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)d;
    app_enter_mode(g_variant_get_string(p, NULL));
}

static void act_show(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)d;
    const char *what = g_variant_get_string(p, NULL);
    settings_pane pane = model_pane_from_name(what);
    if (!strcmp(what, "settings")) ui_show(UI_WINDOW_SETTINGS);
    else if (!strcmp(what, "help")) ui_show(UI_WINDOW_HELP);
    else if (!strcmp(what, "welcome")) ui_show(UI_WINDOW_WELCOME);
    else if (!strcmp(what, "cheatsheet")) ui_toggle_cheat_sheet();
    else if (pane != PANE_COUNT) ui_show_settings(pane);   /* "about", "keys", ... */
    else g_message("i3-mouse: --show knows settings, help, welcome, cheatsheet and the Settings panes, not %s", what);
}

static void act_pause(GSimpleAction *a, GVariant *p, gpointer d) { (void)a; (void)p; (void)d; model_set_paused(true); }
static void act_resume(GSimpleAction *a, GVariant *p, gpointer d) { (void)a; (void)p; (void)d; model_set_paused(false); }
static void act_quit(GSimpleAction *a, GVariant *p, gpointer d) { (void)a; (void)p; (void)d; app_quit(); }
static void act_update(GSimpleAction *a, GVariant *p, gpointer d) { (void)a; (void)p; (void)d; updater_update_now(); }

static const GActionEntry ACTIONS[] = {
    {"mode", act_mode, "s", NULL, NULL, {0}},
    {"show", act_show, "s", NULL, NULL, {0}},
    {"pause", act_pause, NULL, NULL, NULL, {0}},
    {"resume", act_resume, NULL, NULL, NULL, {0}},
    {"quit", act_quit, NULL, NULL, NULL, {0}},
    {"update", act_update, NULL, NULL, NULL, {0}},
};

/* Opening the app again (a second launch, the tray icon) shows something useful. */
static void on_activate(GApplication *a, gpointer d)
{
    (void)a; (void)d;
    if (skip_activate) {
        skip_activate = false;
        return;
    }
    ui_activate();
}

static void set_accels(void)
{
    static const struct { const char *action, *accels[2]; } ACCELS[] = {
        {"window.close", {"<Control>w", NULL}},
        {"app.quit", {"<Control>q", NULL}},
        {"app.show::help", {"F1", NULL}},
        {"app.show::settings", {"<Control>comma", NULL}},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(ACCELS); i++)
        gtk_application_set_accels_for_action(GTK_APPLICATION(app), ACCELS[i].action, ACCELS[i].accels);
}

/* ---------------------------------------------------------------- app.h */

static void flush_bus(GApplication *a)
{
    GDBusConnection *bus = g_application_get_dbus_connection(a);
    if (bus) g_dbus_connection_flush_sync(bus, NULL, NULL);
}

static void new_app(GApplicationFlags flags)
{
    app = adw_application_new(APP_ID, flags);
    g_action_map_add_action_entries(G_ACTION_MAP(app), ACTIONS, G_N_ELEMENTS(ACTIONS), NULL);
    g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
}

bool ui_app_for_render(void)
{
    if (!ui_gtk_init()) return false;
    new_app(G_APPLICATION_NON_UNIQUE);
    return g_application_register(G_APPLICATION(app), NULL, NULL);
}

bool ui_claim(void)
{
    if (!ui_gtk_init()) {
        const char *d = getenv("DISPLAY");
        fprintf(stderr, "i3-mouse: can't open the display %s\n", d && d[0] ? d : "(DISPLAY is not set)");
        exit(1);
    }
    new_app(G_APPLICATION_DEFAULT_FLAGS);
    GError *err = NULL;
    if (!g_application_register(G_APPLICATION(app), NULL, &err)) {
        /* the bus refused the name: run anyway, just without the single-copy guard */
        fprintf(stderr, "i3-mouse: %s\n", err->message);
        g_clear_error(&err);
        g_application_set_flags(G_APPLICATION(app), G_APPLICATION_NON_UNIQUE);
        if (!g_application_register(G_APPLICATION(app), NULL, &err)) {
            fprintf(stderr, "i3-mouse: %s\n", err->message);
            exit(1);
        }
    }
    if (g_application_get_is_remote(G_APPLICATION(app))) {
        /* run activates the copy that runs, then lets go of the bus properly */
        g_application_run(G_APPLICATION(app), 0, NULL);
        g_clear_object(&app);
        return false;
    }
    g_application_hold(G_APPLICATION(app));
    set_accels();
    return true;
}

static char *show_on_start;

void ui_show_on_start(const char *what)
{
    g_free(show_on_start);
    show_on_start = g_strdup(what);
}

void ui_start(void)
{
    model_refresh();
    store_watch();
    icons_install();
    tray_start();
    updater_start();
    if (model_setup_needed()) ui_show(UI_WINDOW_WELCOME);
    if (show_on_start) {
        g_action_group_activate_action(G_ACTION_GROUP(app), "show", g_variant_new_string(show_on_start));
        g_clear_pointer(&show_on_start, g_free);
    }
}

int ui_run(void)
{
    if (!app) return 1;
    skip_activate = true;
    return g_application_run(G_APPLICATION(app), 0, NULL);
}

void ui_quit(void)
{
    if (!app || quitting) return;
    quitting = true;
    store_flush();
    model_capture_stop();
    for (int k = 0; k < UI_WINDOW_COUNT; k++)
        if (windows[k]) gtk_window_destroy(windows[k]);
    tray_stop();
    icons_remove();
    g_application_release(G_APPLICATION(app));
    g_application_quit(G_APPLICATION(app));
}

void ui_event(int event)
{
    char old[32];
    snprintf(old, sizeof old, "%s", model()->mode);
    model_refresh();   /* the listeners, the tray icon among them, follow */
    switch (event) {
    case ENGINE_EVENT_HELP:
        ui_toggle_cheat_sheet();
        break;
    case ENGINE_EVENT_MODE:
        if (!strcmp(model()->mode, "default")) app_cheat_sheet(false);
        else if (model()->prefs.cheat_sheet_on_enter && !strcmp(old, "default")) app_cheat_sheet(true);
        break;
    default:
        break;
    }
}

int ui_remote(const char *action, const char *arg)
{
    GApplication *a = g_application_new(APP_ID, G_APPLICATION_DEFAULT_FLAGS);
    int status = 1;
    if (g_application_register(a, NULL, NULL) && g_application_get_is_remote(a)) {
        g_action_group_activate_action(G_ACTION_GROUP(a), action, arg ? g_variant_new_string(arg) : NULL);
        flush_bus(a);
        status = 0;
    }
    g_object_unref(a);
    return status;
}
