/* The two reference topics of Help: Customizing (the config file, the i3 and
 * terminal commands, every setting and command) and Troubleshooting (what goes
 * wrong on Linux and how to tell). */
#include <string.h>

#include "../../engine.h"
#include "store.h"
#include "help_pages.h"

/* The home folder as "~", for paths that are read, not copied. */
static char *tidy_path(const char *path)
{
    const char *home = g_get_home_dir();
    size_t n = strlen(home);
    if (n > 1 && g_str_has_prefix(path, home) && path[n] == '/') return g_strconcat("~", path + n, NULL);
    return g_strdup(path);
}

/* Help has no toasts: a failed launch says so in a small dialog. */
static void open_failed(GtkWidget *from, const char *message)
{
    AdwDialog *d = adw_alert_dialog_new(message, "No program to open it was found, or it failed to start.");
    adw_alert_dialog_add_response(ADW_ALERT_DIALOG(d), "close", "Close");
    adw_dialog_present(d, from);
}

/* ---------------------------------------------------------------- Customizing */

static char *config_text(void)
{
    const app_model *m = model();
    g_autofree char *path = tidy_path(m->config_path[0] ? m->config_path : store_path());
    g_autofree char *where = g_markup_escape_text(path, -1);
    GString *s = g_string_new(NULL);
    if (m->config_path[0])
        g_string_append_printf(s, "It is at <b>%s</b>. ", where);
    else
        g_string_append_printf(s, "There is no file yet, so i3-mouse uses its built-in settings. The file will be at "
                                  "<b>%s</b>. ", where);
    g_string_append(s, "It uses i3 syntax and is read again whenever you save it. If the file has a mistake, the tray "
                       "menu reports it and the settings that last loaded stay in use (the built-in ones if it failed "
                       "at startup) until you fix it.");
    return g_string_free(s, FALSE);
}

static char *config_error_text(void) { return g_markup_escape_text(model()->config_error, -1); }

static void open_config(GtkButton *b, gpointer data) { (void)data; model_open_config(GTK_WIDGET(b), open_failed); }
static void reveal_config(GtkButton *b, gpointer data)
{
    (void)data;
    model_reveal_config(GTK_WIDGET(b), open_failed);
}

static void reload_config(GtkButton *b, gpointer data)
{
    (void)b; (void)data;
    engine_reload();
    model_refresh();
}

static void config_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "The config file");
    part_add(s, part_live_text(config_text, false));
    part_add(s, part_live_warning("The config file has a mistake now", config_error_text));
    GtkWidget *buttons = part_buttons(s);
    part_button(buttons, "Open config file", true, G_CALLBACK(open_config), NULL);
    part_button(buttons, "Show in file manager", false, G_CALLBACK(reveal_config), NULL);
    part_button(buttons, "Reload", false, G_CALLBACK(reload_config), NULL);
    part_add(s, part_note("Opening the file for the first time makes a copy of the built-in settings. The file replaces "
                          "the built-in settings completely, as in i3. Settings keeps your comments when it changes a "
                          "line. To start from the built-in settings in a terminal:"));
    g_autofree char *dir = g_path_get_dirname(store_path());
    g_autofree char *shown_dir = tidy_path(dir), *shown_path = tidy_path(store_path());
    g_autofree char *script = g_strdup_printf("mkdir -p %s\ni3-mouse --print-config > %s", shown_dir, shown_path);
    part_code(s, script);
}

static void example_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "A small example");
    part_code(s, "set $toggle Super+m         # a variable\n"
                 "speed 400                   # a setting\n"
                 "bindsym $toggle mode normal # a key in the default mode\n"
                 "\n"
                 "mode \"normal\" {\n"
                 "    bindsym h move left\n"
                 "    bindsym Return click left, mode default\n"
                 "}");
    part_add(s, part_text("Chain commands with a comma, as in <tt>click left, mode default</tt>. Modes named "
                          "<b>hint</b> and <b>grid</b> get the hint labels and the grid. Any other name is a plain mode "
                          "with the cursor ring."));
    part_add(s, part_note("Keys are physical keys, named by where they sit on a US keyboard. A binding on <tt>h</tt> "
                          "stays on that key in any layout."));
}

static char *i3_bind_text(void)
{
    g_autofree char *toggle = part_activation_chord("normal");
    g_autofree char *escaped = g_markup_escape_text(toggle, -1);
    return g_strdup_printf("i3 and i3-mouse cannot both own <b>%s</b>. To keep the shortcut in i3, bind it there and "
                           "let i3 tell i3-mouse. In <tt>~/.config/i3/config</tt>:", escaped);
}

static char *i3_binding(void) { return model_i3_binding("normal"); }

static void i3_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "Working with i3");
    part_add(s, part_live_text(i3_bind_text, false));
    part_live_code(s, i3_binding);
    part_add(s, part_text("To start i3-mouse with i3, add this line instead of using Open at login:"));
    part_code(s, model_exec_line());
    part_add(s, part_text("These commands talk to the copy that runs. They also work from a terminal or a script."));
    GtkWidget *card = part_card(s, 9);
    part_ref_row(card, "i3-mouse --mode NAME", "Enter a mode. <tt>--mode default</tt> goes back to typing.", true);
    part_ref_row(card, "i3-mouse --show WHAT",
                 "Open <tt>settings</tt>, <tt>help</tt> or <tt>welcome</tt>, a Settings pane such as <tt>keys</tt>, or "
                 "toggle the <tt>cheatsheet</tt>.", true);
    part_ref_row(card, "i3-mouse --pause", "Pause: every key goes to your apps. <tt>--resume</tt> ends it.", true);
    part_ref_row(card, "i3-mouse --quit", "Quit i3-mouse.", true);
    part_add(s, part_text("These run on their own and print to the terminal."));
    card = part_card(s, 9);
    part_ref_row(card, "i3-mouse --print-config", "Print the built-in config.", true);
    part_ref_row(card, "i3-mouse --check", "Check the config file and list its modes. Errors come with a line number.", true);
    part_ref_row(card, "i3-mouse --keys", "Print the keys you press, with the names the config uses. Ctrl+C stops it.", true);
    part_ref_row(card, "i3-mouse --doctor", "Check the setup: session, display, grabs and config.", true);
}

static void settings_section(GtkWidget *page)
{
    static const struct { const char *name, *text; } ROWS[] = {
        {"speed", "Speed when a move key goes down, in points per second. Default 300."},
        {"max_speed", "Top speed. Default 1800."},
        {"acceleration", "How fast it gets there, in points per second squared. Default 2400."},
        {"step", "A tap moves at least this far. Default 12."},
        {"fast_modifier", "Modifier held with a move key to go faster. Default Shift."},
        {"slow_modifier", "Modifier held to go slower. Default Alt."},
        {"fast_multiplier", "How much faster. Default 3."},
        {"slow_multiplier", "How much slower. Default 0.2."},
        {"scroll_speed", "Speed when a scroll key goes down. Default 800."},
        {"scroll_max_speed", "Top scroll speed. Default 4000."},
        {"scroll_acceleration", "How fast scrolling speeds up. Default 3000."},
        {"scroll_step", "A tap scrolls at least this far. Default 40."},
        {"scroll_invert", "<tt>yes</tt> reverses the scroll direction. Default no."},
        {"modtap", "<tt>modtap RShift j</tt>: a held modifier acts as that letter while a mode is on. See Home-row "
                   "mods."},
        {"passthrough", "Chords with this modifier that are not bound still reach i3 and the app while a mode is on. "
                        "Default Super."},
        {"hint_chars", "The keys that make hint labels. Default is all letters, home row first."},
        {"hint_spacing", "Distance between hints. It grows so labels stay two letters. Default 70."},
        {"hint_font_size", "Size of the label text. Default 13."},
        {"hint_then", "The mode after you pick a hint. Default normal."},
        {"hint_click", "<tt>yes</tt> also clicks where the hint lands. Default no."},
        {"idle_timeout", "Leave a mode after this many seconds without a key. 0 turns it off, but after five "
                         "minutes without a key a mode always ends, so that a screen locker can take the keyboard."},
        {"exclude_app", "A <tt>WM_CLASS</tt> class or instance of a window that keeps all its keys while in front, "
                        "case ignored. Find it with <tt>xprop WM_CLASS</tt> and a click on the window. Add one line "
                        "per app."},
        {"indicator_size", "Size of the ring around the pointer. Default 22."},
        {"color <element>", "A colour as <tt>#rrggbb</tt> or <tt>#rrggbbaa</tt>. Elements: indicator, "
                            "indicator_drag, hint_bg, hint_fg, hint_typed, grid."},
    };
    GtkWidget *s = part_section(page, "Settings");
    GtkWidget *card = part_card(s, 9);
    for (size_t i = 0; i < G_N_ELEMENTS(ROWS); i++) part_ref_row(card, ROWS[i].name, ROWS[i].text, true);
}

static void commands_section(GtkWidget *page)
{
    static const struct { const char *name, *text; } ROWS[] = {
        {"mode <name>", "Switch to a mode. <tt>mode default</tt> goes back to typing."},
        {"exit", "Leave every mode."},
        {"move <direction>", "Move the pointer while the key is held. Directions: left, right, up, down."},
        {"scroll <direction>", "Scroll while the key is held."},
        {"speed slow|fast", "Change speed while the key is held."},
        {"click [button]", "Click left, right or middle. Quick repeats become double and triple clicks."},
        {"drag [button]", "Press the button and keep it down. Use it again to let go."},
        {"center", "Move the pointer to the middle of the screen."},
        {"screen next|prev", "Move the pointer to the next or the previous display."},
        {"grid <half>", "In grid mode, keep left, right, up or down. Also <tt>undo</tt> and <tt>reset</tt>."},
        {"hint undo", "In hint mode, delete the last typed letter."},
        {"reload", "Read the config file again."},
        {"help", "Show or hide the keys of the current mode."},
        {"nop", "Swallow the key and do nothing."},
    };
    GtkWidget *s = part_section(page, "Commands");
    part_add(s, part_note("A binding is <tt>bindsym &lt;key&gt; &lt;command&gt;</tt>."));
    GtkWidget *card = part_card(s, 9);
    for (size_t i = 0; i < G_N_ELEMENTS(ROWS); i++) part_ref_row(card, ROWS[i].name, ROWS[i].text, true);
}

void help_build_customizing(GtkWidget *page)
{
    part_add(page, part_text("Most things are in the Settings window. For everything else, edit the config file. The "
                             "Settings window writes to the same file, so the two always agree."));
    config_section(page);
    example_section(page);
    i3_section(page);
    settings_section(page);
    commands_section(page);
}

/* ---------------------------------------------------------------- Troubleshooting */

static char *problem_text(void) { return g_markup_escape_text(model()->problem, -1); }

static char *shortcut_text(void)
{
    g_autofree char *toggle = part_activation_chord("normal");
    g_autofree char *escaped = g_markup_escape_text(toggle, -1);
    return g_strdup_printf("Only one program can own a shortcut. If an i3 binding or another program already uses "
                           "<b>%s</b>, i3-mouse never hears it. Settings › General says when that is the case. "
                           "Record another shortcut there, or keep the one in i3 and let i3 start the mode:", escaped);
}

static void copied(gpointer data)
{
    GtkButton *b = data;
    gtk_button_set_label(b, "Copy Diagnostics");
    g_object_unref(b);
}

static void copy_diagnostics(GtkButton *b, gpointer data)
{
    (void)data;
    model_copy_diagnostics();
    gtk_button_set_label(b, "Copied");
    g_timeout_add_seconds_once(2, copied, g_object_ref(b));
}

static void open_log(GtkButton *b, gpointer data) { (void)data; model_open_log(GTK_WIDGET(b), open_failed); }

static char *log_text(void)
{
    const char *log = app_log_path();
    /* where the backend writes it when not started from a terminal */
    g_autofree char *usual = g_build_filename(g_get_user_state_dir(), "i3-mouse", "i3-mouse.log", NULL);
    g_autofree char *path = tidy_path(log[0] ? log : usual);
    return g_strdup_printf("If you ask for help, include a report. Copy it from Settings › Advanced › Copy Diagnostics, "
                           "or with the button below. The log is at <tt>%s</tt>"
                           "%s. In a terminal, <tt>i3-mouse --doctor</tt> checks the setup and prints what it finds.",
                           path, log[0] ? "" : " when i3-mouse is not started from a terminal");
}

static void session_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "i3-mouse needs an X11 session");
    part_add(s, part_text("i3-mouse works only in an X11 session. Wayland does not let one program read the keyboard or "
                          "move the pointer for the others, so there is nothing to switch on. Log out and choose an X11 "
                          "session such as i3 at the login screen."));
    part_add(s, part_text("A tray icon with an exclamation mark, or a Welcome window that stays open, means i3-mouse "
                          "cannot work. Other causes, such as a display it cannot open or an X server without XTEST, "
                          "are named the same way."));
    part_add(s, part_live_warning("i3-mouse can't work right now", problem_text));
}

static void shortcut_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "The shortcut does nothing");
    part_add(s, part_live_text(shortcut_text, false));
    part_live_code(s, i3_binding);
    part_add(s, part_text("Also check that i3-mouse is not paused (a dashed ring in the tray) and that the app in front "
                          "is not listed in Settings › Apps."));
    part_settings_button(part_buttons(s), "Open General Settings", PANE_GENERAL);
}

static void popup_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "A popup closes, or a menu doesn't open");
    part_add(s, part_text("Firefox closes its popups when it seems to lose the focus, and a shortcut that i3 owns takes "
                          "the focus for a moment. i3-mouse's own shortcut doesn't: record it in Settings › General "
                          "rather than binding it in i3. Where GTK is older than 3.24.49, Firefox also needs "
                          "<tt>MOZ_USE_XINPUT2=1</tt> in its environment."));
    part_add(s, part_text("Menus of GTK apps want the keyboard for themselves, so they don't open while a mode holds it. "
                          "Click them with <b>Enter</b>, which clicks and goes back to typing."));
}

static void tray_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "The tray icon is missing");
    part_add(s, part_text("i3-mouse shows its icon through the StatusNotifierItem protocol. i3bar does not speak it on "
                          "its own: run a bridge such as <b>snixembed</b> and start it from your i3 config. GNOME needs "
                          "the <b>AppIndicator</b> extension."));
    part_code(s, "exec --no-startup-id snixembed");
    part_add(s, part_note("Everything works without the icon. <tt>i3-mouse --show settings</tt> opens Settings."));
}

static void overlay_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "The overlay looks cut out");
    part_add(s, part_text("Without a compositor, X11 cannot draw see-through windows. i3-mouse still works: the ring "
                          "and the hints are cut to shape, and the dimming around the grid is left out. Run a "
                          "compositor such as <b>picom</b> for the full look, and start it from your i3 config."));
    part_code(s, "exec --no-startup-id picom");
}

static void locker_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "A padlock in the tray");
    part_add(s, part_text("A screen locker or a password prompt can take the whole keyboard. No other program hears a "
                          "key until it lets go, so i3-mouse cannot either. The tray icon shows a padlock. It clears by "
                          "itself when the prompt closes, and i3-mouse leaves its modes when the screen locks."));
}

static void apps_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "A game or remote desktop needs every key");
    part_add(s, part_text("Add the app in Settings › Apps. i3-mouse then stays out of the way while that app is in "
                          "front. The tray menu says “off in this app”. The app is known by its <tt>WM_CLASS</tt>: "
                          "run <tt>xprop WM_CLASS</tt> and click its window to see it."));
    part_settings_button(part_buttons(s), "Open Apps Settings", PANE_APPS);
}

static void scrolling_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "Scrolling goes the wrong way");
    part_add(s, part_text("Turn on <b>Reverse</b> in Settings › Scrolling."));
    part_settings_button(part_buttons(s), "Open Scrolling Settings", PANE_SCROLLING);
}

static void report_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "Collecting information");
    part_add(s, part_live_text(log_text, false));
    GtkWidget *buttons = part_buttons(s);
    part_button(buttons, "Copy Diagnostics", false, G_CALLBACK(copy_diagnostics), NULL);
    part_button(buttons, "Open log", false, G_CALLBACK(open_log), NULL);
}

void help_build_troubleshooting(GtkWidget *page)
{
    session_section(page);
    shortcut_section(page);
    popup_section(page);
    tray_section(page);
    overlay_section(page);
    locker_section(page);
    apps_section(page);
    scrolling_section(page);
    report_section(page);
}
