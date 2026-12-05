/* A stand-in for the X11 backend (src/linux/x11.c), for trying the GTK user
 * interface on its own: every app_* of src/linux/app.h and the plat_* the
 * engine needs, with a state that can be changed while it runs. It grabs and
 * moves nothing, so it is safe next to a real copy of i3-mouse; still, run it
 * only in scripts/x11-sandbox.sh.
 *
 * At start, from the environment:
 *   I3M_FAKE_PROBLEM=text    app_problem()
 *   I3M_FAKE_BUSY=1          app_keyboard_busy()
 *   I3M_FAKE_CONFLICTS=a,b   app_conflicts(), e.g. Super+m
 *   I3M_FAKE_FRONT=class     app_front_app(); a trailing "!" makes it excluded
 * While it runs, as actions of the app (org.gtk.Actions.Activate on
 * /local/i3mouse, e.g. with gdbus: fake-busy '[<true>]' '{}'):
 *   fake-problem (s), fake-busy (b), fake-conflicts (s), fake-front (s),
 *   fake-compositor (b)   the backend's state, as above
 *   fake-tray (b)         the "Show tray icon" preference
 *   fake-key (s)          "Super+m" pressed and released: to the key capture
 *                         while it runs, else to the engine
 *   fake-set (s)          "speed=500", "scroll_invert=yes" through the model
 *   fake-record, fake-view  the shortcut recorder or key viewer on the active window
 *   fake-login (b)        open at login
 *   fake-gallery (s)      "light" or "dark": a window with every widget of widgets.h
 *   fake-dump, fake-diagnostics  the model, or the "Copy diagnostics" text, on stderr
 *
 * Build it like build/i3-mouse, with this file in place of src/linux/x11.c,
 * keyboard.c, overlay.c, session.c and doctor.c, plus -lX11. */
#include <X11/Xlib.h>
#include <glib-unix.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/engine.h"
#include "../src/linux/app.h"
#include "../src/linux/ui/widgets.h"
#include "../src/platform.h"

static char problem[256], front[128];
static bool busy, paused, compositor = true, excluded, cheat;
static char conflicts[8][64];
static int nconflicts;
static app_key_fn capture;
static Display *grab_display;     /* holds the keyboard grab while recording, as the real backend does */
static guint ticker;

static void set_conflicts(const char *list)
{
    nconflicts = 0;
    g_auto(GStrv) parts = g_strsplit(list ? list : "", ",", -1);
    for (int i = 0; parts[i] && nconflicts < 8; i++)
        if (parts[i][0]) snprintf(conflicts[nconflicts++], sizeof conflicts[0], "%s", g_strstrip(parts[i]));
}

static void set_front(const char *s)
{
    snprintf(front, sizeof front, "%s", s ? s : "");
    size_t n = strlen(front);
    excluded = n && front[n - 1] == '!';
    if (excluded) front[n - 1] = 0;
}

/* ---------------------------------------------------------------- app.h */

const char *app_problem(void) { return problem; }
bool app_keyboard_busy(void) { return busy; }
bool app_compositor(void) { return compositor; }

int app_conflicts(char (*out)[64], int max)
{
    for (int i = 0; i < nconflicts && i < max; i++) g_strlcpy(out[i], conflicts[i], 64);
    return nconflicts;
}

bool app_chord_free(keyid key, unsigned mods)
{
    char chord[64] = "";
    if (mods & MOD_SUPER) strcat(chord, "Super+");
    if (mods & MOD_CTRL) strcat(chord, "Ctrl+");
    if (mods & MOD_ALT) strcat(chord, "Alt+");
    if (mods & MOD_SHIFT) strcat(chord, "Shift+");
    strcat(chord, key_name(key));
    for (int i = 0; i < nconflicts; i++)
        if (!g_ascii_strcasecmp(conflicts[i], chord)) return false;
    return true;
}

bool app_paused(void) { return paused; }

void app_set_paused(bool p)
{
    if (p == paused) return;
    paused = p;
    fprintf(stderr, "fake: %s\n", p ? "paused" : "resumed");
    ui_event(APP_EVENT_PAUSED);
}

const char *app_front_app(void) { return front; }
bool app_front_excluded(void) { return excluded; }

int app_open_apps(char (*out)[128], int max)
{
    static const char *const APPS[] = {"firefox", "Alacritty", "org.gnome.Nautilus", "code"};
    int n = 0;
    for (size_t i = 0; i < G_N_ELEMENTS(APPS) && n < max; i++) snprintf(out[n++], 128, "%s", APPS[i]);
    return n;
}

void app_enter_mode(const char *name)
{
    const config *c = engine_config();
    int m = c ? config_mode_index(c, name) : -1;
    if (m < 0) {
        fprintf(stderr, "fake: no mode %s\n", name);
        return;
    }
    fprintf(stderr, "fake: mode %s\n", name);
    engine_enter_mode(m);
}

void app_capture_keys(app_key_fn fn, bool swallow)
{
    fprintf(stderr, "fake: key capture %s%s\n", fn ? "on" : "off", fn && swallow ? ", keyboard grabbed" : "");
    capture = fn;
    if (grab_display) {
        XUngrabKeyboard(grab_display, CurrentTime);
        XCloseDisplay(grab_display);
        grab_display = NULL;
    }
    if (fn && swallow && (grab_display = XOpenDisplay(NULL))) {
        int r = XGrabKeyboard(grab_display, DefaultRootWindow(grab_display), False, GrabModeAsync, GrabModeAsync,
                              CurrentTime);
        fprintf(stderr, "fake: XGrabKeyboard %s\n", r == GrabSuccess ? "ok" : "failed");
        XFlush(grab_display);
    }
}

void app_cheat_sheet(bool show)
{
    if (show != cheat) fprintf(stderr, "fake: cheat sheet %s\n", show ? "shown" : "hidden");
    cheat = show;
}

bool app_cheat_sheet_visible(void) { return cheat; }
double app_scale(void) { return 1; }
const char *app_log_path(void) { return ""; }
const char *app_version(void) { return "fake"; }

int app_doctor(void)
{
    printf("fake backend: nothing to report\n");
    return 0;
}

void app_quit(void)
{
    fprintf(stderr, "fake: quit\n");
    engine_shutdown();
    ui_quit();
}

/* ---------------------------------------------------------------- platform.h */

int plat_screens(prect *out, int max)
{
    if (max < 1) return 0;
    out[0] = (prect){0, 0, 1600, 1000};
    return 1;
}

void plat_cursor(double *x, double *y) { *x = 800, *y = 500; }
void plat_move(double x, double y, unsigned buttons, unsigned mods) { (void)x; (void)y; (void)buttons; (void)mods; }

void plat_button(int button, bool down, int clicks, double x, double y, unsigned mods)
{
    (void)x; (void)y; (void)mods;
    fprintf(stderr, "fake: button %d %s (%d)\n", button, down ? "down" : "up", clicks);
}

void plat_scroll(double dx, double dy, unsigned mods) { (void)dx; (void)dy; (void)mods; }
void plat_overlay(const overlay_t *o) { (void)o; }
double plat_now(void) { return (double)g_get_monotonic_time() / G_USEC_PER_SEC; }
double plat_double_click_interval(void) { return 0.4; }

static gboolean tick(gpointer data)
{
    (void)data;
    engine_tick(plat_now());
    return G_SOURCE_CONTINUE;
}

void plat_ticks(bool on)
{
    if (on && !ticker) ticker = g_timeout_add(8, tick, NULL);
    if (!on && ticker) {
        g_source_remove(ticker);
        ticker = 0;
    }
}

void plat_log(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
}

void plat_quit(void) { app_quit(); }

/* ---------------------------------------------------------------- changing the state */

static void gallery(const char *scheme);

static void fake_string(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)d;
    const char *name = g_action_get_name(G_ACTION(a)), *v = g_variant_get_string(p, NULL);
    if (!strcmp(name, "fake-problem")) {
        snprintf(problem, sizeof problem, "%s", v);
        ui_event(APP_EVENT_STATUS);
    } else if (!strcmp(name, "fake-conflicts")) {
        set_conflicts(v);
        ui_event(APP_EVENT_CONFLICTS);
    } else if (!strcmp(name, "fake-front")) {
        set_front(v);
        ui_event(APP_EVENT_FRONT_APP);
    } else if (!strcmp(name, "fake-set")) {
        g_auto(GStrv) kv = g_strsplit(v, "=", 2);
        for (int i = 0; kv[0] && kv[1] && i < SETTING_COUNT; i++) {
            if (strcmp(model_setting_key((model_setting)i), kv[0])) continue;
            model_setting set = (model_setting)i;
            if (model_setting_kind(set) == SETTING_FLAG) model_set_flag(set, !strcmp(kv[1], "yes"));
            else model_set_number(set, g_ascii_strtod(kv[1], NULL));
        }
    } else if (!strcmp(name, "fake-gallery")) {
        gallery(v);
    } else if (!strcmp(name, "fake-key")) {
        g_auto(GStrv) parts = g_strsplit(v, "+", -1);
        guint n = g_strv_length(parts);
        unsigned mods = 0;
        for (guint i = 0; i + 1 < n; i++) mods |= mod_from_name(parts[i]);
        keyid key = n ? key_from_name(parts[n - 1]) : KEY_NONE;
        fprintf(stderr, "fake: key %s\n", v);
        for (int down = 1; down >= 0; down--) {
            if (capture) capture(key, mods, down, 0);
            else input_key(key, mods, down, false, 0);
        }
    }
}

static void fake_bool(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)d;
    const char *name = g_action_get_name(G_ACTION(a));
    bool v = g_variant_get_boolean(p);
    if (!strcmp(name, "fake-busy")) {
        busy = v;
        ui_event(APP_EVENT_KEYBOARD_BUSY);
    } else if (!strcmp(name, "fake-compositor")) {
        compositor = v;
        ui_event(APP_EVENT_COMPOSITOR);
    } else if (!strcmp(name, "fake-tray")) {
        model_set_show_tray(v);
    } else if (!strcmp(name, "fake-login")) {
        model_set_open_at_login(v);
        fprintf(stderr, "fake: open at login %d, i3 needs \"%s\": %d\n", model_open_at_login(), model_exec_line(),
                model_autostart_needs_exec());
    }
}

static void recorded(keyid key, unsigned mods, gpointer data)
{
    (void)data;
    char chord[64] = "";
    if (mods & MOD_SUPER) strcat(chord, "Super+");
    if (mods & MOD_SHIFT) strcat(chord, "Shift+");
    fprintf(stderr, "fake: recorded %s%s\n", chord, key_name(key));
}

static void fake_plain(GSimpleAction *a, GVariant *p, gpointer d)
{
    (void)p; (void)d;
    const char *name = g_action_get_name(G_ACTION(a));
    if (!strcmp(name, "fake-diagnostics")) {
        g_autofree char *text = model_diagnostics();
        fprintf(stderr, "%s\n", text);
        return;
    }
    if (strcmp(name, "fake-dump")) {
        GtkWindow *w = gtk_application_get_active_window(ui_app());
        fprintf(stderr, "fake: %s in %s\n", name, w ? gtk_window_get_title(w) : "no window");
        if (!strcmp(name, "fake-record")) model_capture_record(w ? GTK_WIDGET(w) : NULL, recorded, NULL);
        else model_capture_view(w ? GTK_WIDGET(w) : NULL);
        return;
    }
    const app_model *m = model();
    fprintf(stderr, "fake: model mode=%s paused=%d speed=%g scroll_invert=%d capture=%d write_error='%s' "
                    "config_error='%s' setup_needed=%d status='%s' tray=%d\n",
            m->mode, m->paused, m->values.speed, m->values.scroll_invert, model_capture_purpose(), m->write_error,
            m->config_error, model_setup_needed(), model_status_line(), m->tray_available);
}

/* Every widget of widgets.h in one window, to check their look. */
static void gallery_select(const char *id, gpointer data)
{
    (void)data;
    fprintf(stderr, "fake: sidebar %s\n", id);
}

static void gallery(const char *scheme)
{
    bool dark = !strcmp(scheme, "dark");
    adw_style_manager_set_color_scheme(adw_style_manager_get_default(),
                                       dark ? ADW_COLOR_SCHEME_FORCE_DARK : ADW_COLOR_SCHEME_FORCE_LIGHT);
    GtkWindow *w = GTK_WINDOW(adw_application_window_new(ui_app()));
    gtk_window_set_title(w, "Widget gallery");
    gtk_window_set_default_size(w, 900, 760);

    GtkWidget *side = widget_sidebar_new(gallery_select, NULL);
    widget_sidebar_add(side, "general", "emblem-system-symbolic", "General");
    widget_sidebar_add(side, "keys", "input-keyboard-symbolic", "Keys");
    widget_sidebar_add(side, "about", "help-about-symbolic", "About");
    widget_sidebar_select(side, "keys");
    gtk_widget_set_size_request(side, 200, -1);

    GtkWidget *page = adw_preferences_page_new();
    AdwPreferencesGroup *rows = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(rows, "Rows");
    adw_preferences_group_add(rows,
                              widget_slider_row_new("Speed", NULL, SETTING_SPEED, 50, 1500, 10, " pt/s", SLIDER_LINEAR));
    adw_preferences_group_add(rows, widget_slider_row_new("Top speed", "Logarithmic", SETTING_MAX_SPEED, 200, 6000, 50,
                                                          " pt/s", SLIDER_LOG));
    adw_preferences_group_add(rows, widget_slider_row_new("Slower by", NULL, SETTING_SLOW_MULTIPLIER, 0.05, 1, 0.05, "×",
                                                          SLIDER_LINEAR));
    adw_preferences_group_add(rows, widget_color_row_new("Ring", NULL, SETTING_COLOR_INDICATOR));
    adw_preferences_group_add(rows, widget_switch_row_new("Invert scrolling", NULL, SETTING_SCROLL_INVERT));
    adw_preferences_group_add(rows, widget_switch_row_new_custom("Pause i3-mouse",
                                                                 "While paused, every key goes to the apps.",
                                                                 model_paused, model_set_paused));
    adw_preferences_group_add(rows, widget_modifier_row_new("Hold for faster", NULL, SETTING_FAST_MODIFIER));
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), rows);

    AdwPreferencesGroup *parts = ADW_PREFERENCES_GROUP(adw_preferences_group_new());
    adw_preferences_group_set_title(parts, "Parts");
    GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    GtkWidget *line = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_append(GTK_BOX(line), widget_logo_new(56));
    gtk_box_append(GTK_BOX(line), widget_chord_new(KEY_M, MOD_SUPER | MOD_SHIFT, false));
    gtk_box_append(GTK_BOX(line), widget_chord_new(KEY_M, MOD_SUPER, true));
    const char *chords[] = {"H", "←", "Ctrl++", "Shift+O"};
    gtk_box_append(GTK_BOX(line), widget_chords_new(chords, 4));
    for (int k = MODEL_READY; k <= MODEL_PROBLEM; k++) gtk_box_append(GTK_BOX(line), widget_status_dot_new(k));
    for (int g = GLYPH_IDLE; g <= GLYPH_PROBLEM; g++) gtk_box_append(GTK_BOX(line), widget_glyph_new(g, 22));
    gtk_box_append(GTK_BOX(box), line);
    const char *hjkl[] = {"H", "J", "K", "L"};
    gtk_box_append(GTK_BOX(box), widget_step_new(1, "Turn on mouse mode", widget_chord_new(KEY_M, MOD_SUPER, false),
                                                 "A teal ring appears around the pointer."));
    gtk_box_append(GTK_BOX(box), widget_step_new(2, "Move the pointer", widget_keycaps_new(hjkl, 4),
                                                 "Left, down, up, right, as in <b>vim</b>."));
    gtk_box_append(GTK_BOX(box), widget_callout_new("i3m-info-symbolic", NULL,
                                                    "Press <b>?</b> in any mode to see the keys of that mode."));
    gtk_box_append(GTK_BOX(box), widget_callout_new("i3m-warning-symbolic", "Super+M is taken",
                                                    "Another program grabs it. Pick another shortcut."));
    adw_preferences_group_add(parts, box);
    adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), parts);

    GtkWidget *split = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    gtk_box_append(GTK_BOX(split), side);
    gtk_box_append(GTK_BOX(split), gtk_separator_new(GTK_ORIENTATION_VERTICAL));
    gtk_widget_set_hexpand(page, TRUE);
    gtk_box_append(GTK_BOX(split), page);
    adw_application_window_set_content(ADW_APPLICATION_WINDOW(w), split);
    gtk_window_present(w);
}

static const GActionEntry FAKE_ACTIONS[] = {
    {"fake-set", fake_string, "s", NULL, NULL, {0}},
    {"fake-gallery", fake_string, "s", NULL, NULL, {0}},
    {"fake-record", fake_plain, NULL, NULL, NULL, {0}},
    {"fake-view", fake_plain, NULL, NULL, NULL, {0}},
    {"fake-diagnostics", fake_plain, NULL, NULL, NULL, {0}},
    {"fake-login", fake_bool, "b", NULL, NULL, {0}},
    {"fake-dump", fake_plain, NULL, NULL, NULL, {0}},
    {"fake-problem", fake_string, "s", NULL, NULL, {0}},
    {"fake-conflicts", fake_string, "s", NULL, NULL, {0}},
    {"fake-front", fake_string, "s", NULL, NULL, {0}},
    {"fake-key", fake_string, "s", NULL, NULL, {0}},
    {"fake-busy", fake_bool, "b", NULL, NULL, {0}},
    {"fake-compositor", fake_bool, "b", NULL, NULL, {0}},
    {"fake-tray", fake_bool, "b", NULL, NULL, {0}},
};

static gboolean on_signal(gpointer data)
{
    (void)data;
    app_quit();
    return G_SOURCE_CONTINUE;
}

int plat_main(bool keys_only)
{
    if (keys_only) {
        fprintf(stderr, "fake: --keys needs the real backend\n");
        return 1;
    }
    snprintf(problem, sizeof problem, "%s", getenv("I3M_FAKE_PROBLEM") ? getenv("I3M_FAKE_PROBLEM") : "");
    busy = getenv("I3M_FAKE_BUSY") && !strcmp(getenv("I3M_FAKE_BUSY"), "1");
    set_conflicts(getenv("I3M_FAKE_CONFLICTS"));
    set_front(getenv("I3M_FAKE_FRONT"));

    engine_set_listener(ui_event);
    if (!ui_claim()) return 0;
    g_action_map_add_action_entries(G_ACTION_MAP(ui_app()), FAKE_ACTIONS, G_N_ELEMENTS(FAKE_ACTIONS), NULL);
    g_unix_signal_add(SIGINT, on_signal, NULL);
    g_unix_signal_add(SIGTERM, on_signal, NULL);
    fprintf(stderr, "fake: running\n");
    ui_start();
    return ui_run();
}
