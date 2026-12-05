/* The user interface when built without GTK (make UI=0): no tray icon and no
 * windows, but one copy at a time, i3-mouse --mode NAME and friends, and the
 * cheat sheet on "?". Everything else is in the config file. */
#include <gio/gio.h>
#include <stdio.h>
#include <string.h>

#include "../engine.h"
#include "../platform.h"
#include "app.h"

static GApplication *gapp;
static GMainLoop *loop;
static int exit_status;

static void act_mode(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)d;
    app_enter_mode(g_variant_get_string(p, NULL));
}

static void act_show(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)a; (void)d;
    if (!strcmp(g_variant_get_string(p, NULL), "cheatsheet")) app_cheat_sheet(!app_cheat_sheet_visible());
}

static void act_pause(GSimpleAction *a, GVariant *p, gpointer d) { (void)a; (void)p; (void)d; app_set_paused(true); }
static void act_resume(GSimpleAction *a, GVariant *p, gpointer d) { (void)a; (void)p; (void)d; app_set_paused(false); }
static void act_quit(GSimpleAction *a, GVariant *p, gpointer d) { (void)a; (void)p; (void)d; app_quit(); }

static const GActionEntry ACTIONS[] = {
    {"mode", act_mode, "s", NULL, NULL, {0}},
    {"show", act_show, "s", NULL, NULL, {0}},
    {"pause", act_pause, NULL, NULL, NULL, {0}},
    {"resume", act_resume, NULL, NULL, NULL, {0}},
    {"quit", act_quit, NULL, NULL, NULL, {0}},
};

/* A second launch activates the copy that runs; this build has no window to
 * bring forward, so it only notes the launch. */
static void on_activate(GApplication *a, gpointer d)
{
    (void)a; (void)d;
    plat_log("i3-mouse: opened again; this build has no windows (UI=0)\n");
}

static GApplication *make_app(void)
{
    GApplication *a = g_application_new(APP_ID, G_APPLICATION_DEFAULT_FLAGS);
    g_action_map_add_action_entries(G_ACTION_MAP(a), ACTIONS, G_N_ELEMENTS(ACTIONS), NULL);
    g_signal_connect(a, "activate", G_CALLBACK(on_activate), NULL);
    return a;
}

static void flush(GApplication *a)
{
    GDBusConnection *bus = g_application_get_dbus_connection(a);
    if (bus) g_dbus_connection_flush_sync(bus, NULL, NULL);
}

bool ui_claim(void)
{
    gapp = make_app();
    GError *err = NULL;
    if (!g_application_register(gapp, NULL, &err)) {
        /* no session bus: run anyway, just without the single-copy guard */
        fprintf(stderr, "i3-mouse: %s\n", err->message);
        g_error_free(err);
        return true;
    }
    if (g_application_get_is_remote(gapp)) {
        g_application_activate(gapp);
        flush(gapp);
        g_clear_object(&gapp);
        return false;
    }
    g_application_hold(gapp);
    return true;
}

/* nothing to show without windows; the copy simply starts */
void ui_show_on_start(const char *what) { (void)what; }

void ui_start(void) {}

int ui_run(void)
{
    loop = g_main_loop_new(NULL, FALSE);
    g_main_loop_run(loop);
    g_main_loop_unref(loop);
    loop = NULL;
    return exit_status;
}

void ui_quit(void)
{
    if (loop) g_main_loop_quit(loop);
}

void ui_event(int event)
{
    if (event == ENGINE_EVENT_HELP) app_cheat_sheet(!app_cheat_sheet_visible());
    else if (event == ENGINE_EVENT_MODE && engine_mode() == MODE_DEFAULT) app_cheat_sheet(false);
}

int ui_remote(const char *action, const char *arg)
{
    GApplication *a = make_app();
    int status = 1;
    if (g_application_register(a, NULL, NULL) && g_application_get_is_remote(a)) {
        g_action_group_activate_action(G_ACTION_GROUP(a), action, arg ? g_variant_new_string(arg) : NULL);
        flush(a);
        status = 0;
    }
    g_object_unref(a);
    return status;
}

int ui_render(const char *dir)
{
    (void)dir;
    fprintf(stderr, "i3-mouse: this build has no windows (built with UI=0)\n");
    return 1;
}
