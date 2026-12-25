/* The Help window: nine topics in a sidebar with a search box. Keys that can
 * change (the shortcuts, the speed modifiers, the hint behaviour) are read from
 * the running config. The twin of src/linux/ui/help*.c. */
#include "ui.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../linux/describe.h"

enum { SEARCH = 1, OPEN_CONFIG, SHOW_CONFIG, RELOAD, COPY_REPORT, OPEN_LOG, ELEVATE, GO = 50 };   /* GO + a pane */

typedef struct {
    const char    *name;
    const wchar_t *icon;
    const char    *title, *words;       /* the words search finds it by, besides the title */
    void         (*page)(ui *u);
} topic;

static view *me;
static int current;
static char search[128];

static void go(ui *u, const char *label, settings_pane pane)
{
    ui_button b = {GO + (int)pane, label, false, false};
    ui_buttons(u, &b, 1);
}

/* The chord that starts a mode, for text: "Win+M". */
static const char *chord(const char *mode)
{
    static char text[2][64];
    static int next;
    char *out = text[next++ % 2];
    if (!model_activation(mode, out, sizeof text[0])) snprintf(out, sizeof text[0], "–");
    return out;
}

/* ------------------------------------------------------------------ getting started */

static void start(ui *u)
{
    ui_text(u, "i3-mouse moves the pointer, clicks, scrolls and drags from the keyboard. It works like i3 and vim: it has "
               "<b>modes</b>. While a mode is on, your keys control the pointer. While no mode is on, every key goes to "
               "your apps as usual.");
    ui_heading(u, "Try it in four steps");
    ui_card(u);
    ui_step(u, 1, "Turn on mouse mode", chord("normal"), "A teal ring appears around the pointer. That ring means a mode is on.");
    ui_step(u, 2, "Move the pointer", "H J K L", "Left, down, up, right, as in vim. Tap for a small step, hold to speed up.");
    ui_step(u, 3, "Click", "Space", "Left click. Press it twice quickly for a double click.");
    ui_step(u, 4, "Go back to typing", "Esc", "The ring goes away and your keys work normally again.");
    ui_card_end(u);
    ui_callout(u, false, NULL, "Press <b>?</b> in any mode to see the keys of that mode. Press it again to hide them.");

    ui_heading(u, "Other ways to point");
    ui_keys(u, "F", "<b>Hints.</b> Labels cover the screen. Type one and the pointer jumps there.");
    ui_keys(u, "G", "<b>Grid.</b> Halve the screen again and again until you reach the spot.");
    ui_keys(u, "S", "<b>Scroll mode.</b> H J K L scroll instead of move.");
    ui_gap(u, 4);
    ui_note(u, "These keys work in mouse mode. The topics on the left explain each one.");

    ui_heading(u, "The tray icon");
    ui_text(u, "i3-mouse lives next to the clock. Click its icon to open Settings, right-click it for the modes and Help. "
               "Windows may put a new icon behind the <b>^</b> arrow; drag it out to keep it in sight.");
    ui_card(u);
    ui_glyph_row(u, GLYPH_IDLE, "Ring", "Ready. No mode is on.");
    ui_glyph_row(u, GLYPH_ACTIVE, "Filled ring", "A mode is on.");
    ui_glyph_row(u, GLYPH_PAUSED, "Dashed ring", "Paused. i3-mouse ignores your keys.");
    ui_glyph_row(u, GLYPH_BUSY, "Padlock", "A program that runs as administrator is in front. Windows keeps its keys from "
                                           "i3-mouse.");
    ui_glyph_row(u, GLYPH_PROBLEM, "Exclamation mark", "Something needs attention; the menu says what.");
    ui_card_end(u);
    ui_callout(u, false, NULL, "The keys on these pages are the defaults. You can change them in Settings or in the config "
                               "file. This window shows the keys you have now where it can.");
}

/* ------------------------------------------------------------------ mouse mode */

static void speed_row(ui *u, const char *letter, const char *what, double by, unsigned mod, const char *extra)
{
    char keys[64], text[300];
    snprintf(keys, sizeof keys, "%s %s", letter, mod ? model_modifier_name(mod) : "–");
    if (mod)
        snprintf(text, sizeof text, "Hold for <b>%s</b>, ×%g.%s %s is the setting. On a keyboard with home-row mods, %s is %s.",
                 what, by, extra, model_modifier_name(mod), letter, model_modifier_name(mod));
    else
        snprintf(text, sizeof text, "Hold for <b>%s</b>, ×%g. No key is set for it: choose one in Settings › Movement.", what, by);
    ui_keys(u, keys, text);
}

static void mouse(ui *u)
{
    char text[600];
    snprintf(text, sizeof text,
             "Mouse mode is the main mode. Turn it on with <b>%s</b>. Keys you do not use here are swallowed, so nothing you "
             "press leaks into the app below. The exception is the Windows key: while you hold it, your keys go to Windows "
             "as usual.", chord("normal"));
    ui_text(u, text);
    ui_heading(u, "Moving");
    ui_keys(u, "H J K L", "Left, down, up, right. The arrow keys work too.");
    speed_row(u, "F", "faster", model_number(SETTING_FAST_MULTIPLIER), model_modifier(SETTING_FAST_MODIFIER), "");
    speed_row(u, "D", "slower", model_number(SETTING_SLOW_MULTIPLIER), model_modifier(SETTING_SLOW_MODIFIER),
              " Good for pixel-precise moves.");
    ui_note(u, "A tap moves a small step. Hold a key and the pointer speeds up.");

    ui_heading(u, "Clicking");
    ui_keys(u, "Space M", "Left click.");
    ui_keys(u, ".", "Right click.");
    ui_keys(u, ",", "Middle click.");
    ui_keys(u, "Enter", "Left click, then back to typing.");
    ui_note(u, "Press a click key again quickly for a double click, and a third time for a triple click. That selects a "
               "word, then a line. Hold Shift or Ctrl with it for a Shift- or Ctrl-click.");

    ui_heading(u, "Dragging");
    ui_keys(u, "V", "Hold the left button down. Move the pointer, then press <b>V</b> or <b>Space</b> to let go.");
    ui_gap(u, 8);

    ui_heading(u, "Scrolling, screens and the centre");
    ui_keys(u, "Y N", "Scroll up and down. See Scrolling for more.");
    ui_keys(u, "Z", "Put the pointer in the centre of the screen.");
    ui_keys(u, "O Shift+O", "Jump to the next or the previous display.");
    ui_gap(u, 8);

    ui_heading(u, "Leaving");
    snprintf(text, sizeof text, "Esc I Q %s", chord("normal"));
    ui_keys(u, text, "Back to typing.");
    ui_note(u, "<b>Esc</b> always leaves a mode, even if you break the config file.");
}

/* ------------------------------------------------------------------ hints, grid, scrolling, home-row mods */

static void hints(ui *u)
{
    char text[400];
    const char *then = model_text(SETTING_HINT_THEN), *click = model_flag(SETTING_HINT_CLICK) ? ", after a click at the spot" : "";
    ui_text(u, "Hints work like Vimium for the whole screen. Labels of two letters cover the screen. Type a label and the "
               "pointer jumps there.");
    ui_heading(u, "How to use hints");
    ui_card(u);
    snprintf(text, sizeof text, "Press <b>F</b> in mouse mode. To go straight to hints from typing, press <b>%s</b>.",
             chord("hint"));
    ui_step(u, 1, "Show the labels", "F", text);
    ui_step(u, 2, "Type a label", NULL, "Type its two letters. Typed letters are drawn in amber. The pointer jumps when the "
                                        "label is complete.");
    if (!strcmp(then, "default")) {
        snprintf(text, sizeof text, "The pointer is there and your keys type again%s.", click);
    } else {
        char title[48];
        describe_mode_title(then, title, sizeof title);
        snprintf(text, sizeof text, "You land in <b>%s</b>%s.%s", title, click,
                 !strcmp(then, "normal") ? " Press <b>Space</b> to click, or <b>Enter</b> to click and leave." : "");
    }
    ui_step(u, 3, "Carry on", NULL, text);
    ui_card_end(u);
    ui_heading(u, "While labels are showing");
    ui_keys(u, "Backspace", "Delete the last letter you typed.");
    ui_keys(u, "Esc", "Cancel and go back to typing.");
    ui_gap(u, 8);
    ui_callout(u, false, NULL, "Labels are physical keys. They work in any keyboard layout, for example Russian: type the key "
                               "at that place on the keyboard.");
    ui_note(u, "Where you land and whether it clicks are in Settings › General; letters, size and spacing in Settings › "
               "Hints. On a big display the labels spread out so they stay two letters long.");
    go(u, "Open Hints settings", PANE_HINTS);
}

static void grid(ui *u)
{
    ui_text(u, "Grid mode finds any spot by halving the screen. Each press keeps one half, and the pointer sits in the middle "
               "of what is left.");
    ui_heading(u, "How to use the grid");
    ui_card(u);
    ui_step(u, 1, "Start", "G", "Press <b>G</b> in mouse mode. The grid covers the display.");
    ui_step(u, 2, "Keep a half", "H J K L", "<b>H</b> keeps the left half, <b>L</b> the right, <b>K</b> the top and <b>J</b> the "
                                            "bottom.");
    ui_step(u, 3, "Click", "Space Enter", "About ten presses bring a whole display down to the size of a button. <b>Enter</b> "
                                          "clicks and goes back to typing; <b>G</b> goes back to mouse mode for a last nudge.");
    ui_card_end(u);
    ui_heading(u, "More keys in grid mode");
    ui_keys(u, "Backspace", "Undo the last step.");
    ui_keys(u, "O", "Move the grid to the next display.");
    ui_keys(u, ". ,", "Right click, middle click.");
    ui_keys(u, "G Tab", "Go back to mouse mode.");
    ui_keys(u, "Esc", "Back to typing.");
    ui_gap(u, 8);
    ui_callout(u, false, NULL, "Use the grid when a hint label covers the thing you want to hit, or when there is nothing to "
                               "label, like a spot in an image.");
}

static void scrolling(ui *u)
{
    ui_text(u, "There are two ways to scroll. Use the quick one for a short scroll and scroll mode for a long page.");
    ui_heading(u, "Quick scrolling in mouse mode");
    ui_keys(u, "Y", "Scroll up while held.");
    ui_keys(u, "N", "Scroll down while held.");
    ui_note(u, "<b>Y</b> sits above <b>H</b> and <b>N</b> below it, so they are easy to reach.");
    ui_heading(u, "Scroll mode");
    ui_keys(u, "S", "Turn scroll mode on. Press it again to go back to mouse mode.");
    ui_keys(u, "H J K L", "Scroll left, down, up, right. Hold a key to speed up.");
    ui_keys(u, "Space", "Click without leaving scroll mode.");
    ui_keys(u, "Enter", "Click and go back to typing.");
    ui_gap(u, 8);
    ui_heading(u, "Wrong direction, too fast, too slow?");
    ui_text(u, "Speed, top speed, step size and <b>Reverse direction</b> are in Settings › Scrolling. How many lines a notch of "
               "the wheel moves is a setting of Windows, and i3-mouse follows it.");
    go(u, "Open Scrolling settings", PANE_SCROLLING);
}

static void home_row(ui *u)
{
    ui_text(u, "On a split keyboard like the Corne, the letters under your fingers often double as modifiers. <b>J</b>, <b>K</b> "
               "and <b>L</b> are Shift, Alt and Ctrl when you hold them, and letters when you tap them. That causes one "
               "problem for i3-mouse, and a setting fixes it.");
    ui_heading(u, "The problem");
    ui_text(u, "To move the pointer down you hold <b>J</b>. Held, <b>J</b> sends Shift, not the letter <b>j</b>. Without help, the "
               "pointer would not move.");
    ui_heading(u, "The fix");
    ui_text(u, "While a mode is on, a held right-side modifier counts as the letter under it. These lines in the config file do "
               "that, and they are on by default:");
    ui_code(u, "modtap RShift j\nmodtap RAlt   k\nmodtap RCtrl  l");
    ui_text(u, "So holding <b>J</b> still moves down, holding <b>K</b> moves up, and holding <b>L</b> moves right.");
    ui_heading(u, "Check that it works on your board");
    ui_card(u);
    ui_step(u, 1, "Open the key viewer", NULL, "Go to Settings › Advanced › Key viewer. In a terminal, <tt>i3-mouse --keys</tt> "
                                               "prints the same.");
    ui_step(u, 2, "Hold J", NULL, "If it shows <b>Right Shift</b>, the board sends the right-hand modifier and it works.");
    ui_step(u, 3, "See Left Shift instead?", NULL, "Change the keymap so the right hand sends right-hand modifiers "
                                                   "(<tt>RSFT_T(KC_J)</tt>, not <tt>LSFT_T(KC_J)</tt>). Or hold your NAV layer and "
                                                   "use the arrow keys, which always work.");
    ui_card_end(u);
    go(u, "Open Advanced settings", PANE_ADVANCED);
    ui_callout(u, false, NULL, "Taps never have this problem. A tapped <b>J</b> is always a <b>j</b>.");
}

/* ------------------------------------------------------------------ all keys */

/* The chords of a row, a name with a space in it kept whole. */
static void join_keys(const describe_row *r, char *out, size_t len)
{
    size_t n = 0;
    out[0] = 0;
    for (int i = 0; i < r->nkeys && n + 40 < len; i++) {
        if (i) out[n++] = ' ';
        for (const char *s = r->keys[i]; *s && n + 3 < len; s++) {
            if (*s == ' ') {
                out[n++] = '\xc2';
                out[n++] = '\xa0';
            } else {
                out[n++] = *s;
            }
        }
        out[n] = 0;
    }
    if (r->nmore) snprintf(out + n, len - n, " +%d", r->nmore);
}

static void all_keys(ui *u)
{
    static describe_row rows[MAX_BINDS];
    const config *c = app_config();
    char title[64], text[240];
    ui_text(u, "Every mode and every key in it, read from your config as it is now. Press <b>?</b> in a mode to see the same "
               "list on screen.");
    for (int mode = 0; mode < c->nmodes; mode++) {
        if (!c->mode_defined[mode] && mode != MODE_DEFAULT) continue;
        bool hint = !strcmp(c->modes[mode], "hint");
        int n = describe_rows(c, mode, rows, MAX_BINDS);
        describe_mode_title(c->modes[mode], title, sizeof title);
        ui_heading(u, mode == MODE_DEFAULT ? "While typing, in every app" : title);
        ui_card(u);
        const char *group = NULL;
        if (hint) {
            ui_group(u, group = "Hints");
            snprintf(text, sizeof text, "%c %c %c …", c->hint_chars[0] - 32, c->hint_chars[0] ? c->hint_chars[1] - 32 : 'S',
                     c->hint_chars[0] && c->hint_chars[1] ? c->hint_chars[2] - 32 : 'D');
            ui_keys(u, text, "Type a label");
        }
        for (int i = 0; i < n; i++) {
            if (!group || strcmp(group, rows[i].group)) ui_group(u, group = rows[i].group);
            join_keys(&rows[i], text, sizeof text);
            ui_keys(u, text, rows[i].action);
        }
        if (!n && !hint) ui_note(u, "No keys are bound in this mode.");
        ui_gap(u, 8);
        ui_card_end(u);
    }
}

/* ------------------------------------------------------------------ customizing */

typedef struct { const char *name, *text; } reference;

static void references(ui *u, const reference *r, int n)
{
    ui_card(u);
    for (int i = 0; i < n; i++) ui_ref(u, r[i].name, r[i].text);
    ui_card_end(u);
}
#define REFERENCES(u, r) references(u, r, (int)(sizeof(r) / sizeof((r)[0])))

static void customizing(ui *u)
{
    static const reference COMMANDS[] = {
        {"i3-mouse --mode NAME", "Enter a mode. <tt>--mode default</tt> goes back to typing."},
        {"i3-mouse --show WHAT", "Open <tt>settings</tt>, <tt>help</tt> or <tt>welcome</tt>, a Settings pane such as <tt>keys</tt>, "
                                 "or toggle the <tt>cheatsheet</tt>."},
        {"i3-mouse --pause", "Pause: every key goes to your apps. <tt>--resume</tt> ends it."},
        {"i3-mouse --quit", "Quit i3-mouse."},
        {"i3-mouse --check", "Check the config file and list its modes. Errors come with a line number."},
        {"i3-mouse --keys", "Print the keys you press, with the names the config uses. Ctrl+C stops it."},
        {"i3-mouse --doctor", "Check the setup: rights, displays, the keyboard hook and the config."},
    };
    static const reference SETTINGS[] = {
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
        {"scroll_step", "A tap scrolls at least this far. Default 40, one notch of the wheel."},
        {"scroll_invert", "<tt>yes</tt> reverses the scroll direction. Default no."},
        {"modtap", "<tt>modtap RShift j</tt>: a held modifier acts as that letter while a mode is on. See Home-row mods."},
        {"passthrough", "Chords with this modifier that are not bound still reach Windows and the app while a mode is on. "
                        "Default Super, the Windows key."},
        {"hint_chars", "The keys that make hint labels. Default is all letters, home row first."},
        {"hint_spacing", "Distance between hints. It grows so labels stay two letters. Default 70."},
        {"hint_font_size", "Size of the label text. Default 13."},
        {"hint_then", "The mode after you pick a hint. Default normal."},
        {"hint_click", "<tt>yes</tt> also clicks where the hint lands. Default no."},
        {"idle_timeout", "Leave a mode after this many seconds without a key. 0 turns it off."},
        {"exclude_app", "The file name of a program that keeps all its keys while in front, such as <tt>mstsc.exe</tt>. Add one "
                        "line per app."},
        {"indicator_size", "Size of the ring around the pointer. Default 22."},
        {"color <element>", "A colour as <tt>#rrggbb</tt> or <tt>#rrggbbaa</tt>. Elements: indicator, indicator_drag, hint_bg, "
                            "hint_fg, hint_typed, grid."},
    };
    static const reference BINDINGS[] = {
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
    char text[1500];
    ui_text(u, "Most things are in the Settings window. For everything else, edit the config file. The Settings window writes to "
               "the same file, so the two always agree.");
    ui_heading(u, "The config file");
    snprintf(text, sizeof text, "%s<b>%s</b>. It uses i3 syntax and is read again whenever you save it. If it has a mistake, the "
                                "tray menu reports it and the settings that last loaded stay in use until you fix it.",
             app_config_path()[0] ? "It is at " : "There is no file yet, so i3-mouse uses its built-in settings. It will be at ",
             store_path());
    ui_text(u, text);
    if (app_config_error()[0]) ui_callout(u, true, "The config file has a mistake now", app_config_error());
    ui_button b[] = {{OPEN_CONFIG, "Open config file", true, false}, {SHOW_CONFIG, "Show in folder", false, false},
                     {RELOAD, "Reload", false, false}};
    ui_buttons(u, b, 3);
    ui_note(u, "Opening the file for the first time makes a copy of the built-in settings. The file replaces the built-in "
               "settings completely, as in i3. Settings keeps your comments when it changes a line.");

    ui_heading(u, "A small example");
    ui_code(u, "set $toggle Super+m         # a variable\n"
               "speed 400                   # a setting\n"
               "bindsym $toggle mode normal # a key in the default mode\n"
               "\n"
               "mode \"normal\" {\n"
               "    bindsym h move left\n"
               "    bindsym Return click left, mode default\n"
               "}");
    ui_text(u, "Chain commands with a comma, as in <tt>click left, mode default</tt>. Modes named <b>hint</b> and <b>grid</b> get "
               "the hint labels and the grid. Any other name is a plain mode with the ring.");
    ui_note(u, "<tt>Super</tt> is the Windows key; <tt>Win</tt> works too. Keys are physical keys, named by where they sit on a US "
               "keyboard. A binding on <tt>h</tt> stays on that key in any layout.");

    ui_heading(u, "From a terminal, a script or another hotkey tool");
    ui_note(u, "The first four talk to the copy that runs, so a tiling window manager or AutoHotkey can start a mode. The "
               "command exists once i3-mouse is installed (Settings › General).");
    REFERENCES(u, COMMANDS);
    ui_heading(u, "Settings");
    REFERENCES(u, SETTINGS);
    ui_heading(u, "Commands");
    ui_note(u, "A binding is <tt>bindsym &lt;key&gt; &lt;command&gt;</tt>.");
    REFERENCES(u, BINDINGS);
}

/* ------------------------------------------------------------------ troubleshooting */

static void trouble(ui *u)
{
    char text[900];
    if (app_problem()[0]) ui_callout(u, true, "i3-mouse can't work right now", app_problem());
    ui_heading(u, "The shortcut does nothing");
    snprintf(text, sizeof text, "Check that i3-mouse is not paused (a dashed ring in the tray) and that the app in front is not "
                                "listed in Settings › Apps. A program with a keyboard hook of its own, such as another hotkey "
                                "tool, can take <b>%s</b> first; record another shortcut in Settings.", chord("normal"));
    ui_text(u, text);
    go(u, "Open General settings", PANE_GENERAL);

    ui_heading(u, "It stops in some windows, and the tray shows a padlock");
    ui_text(u, "Programs that run as administrator, such as Task Manager, keep their keys: Windows hides them from every "
               "program with fewer rights, and drops the clicks such a program sends. i3-mouse works again in the next "
               "window. To use it there too, run i3-mouse as administrator.");
    if (!app_is_admin()) {
        ui_button b = {ELEVATE, "Restart as administrator", false, false};
        ui_buttons(u, &b, 1);
    }
    ui_note(u, "The lock screen and the prompts that ask for permission are out of reach for every program. i3-mouse leaves "
               "its modes when one of them appears.");

    ui_heading(u, "Win+M no longer minimises my windows");
    ui_text(u, "While i3-mouse runs, that shortcut is its own. <b>Win+D</b> shows the desktop, or choose another shortcut for "
               "mouse mode in Settings › General.");

    ui_heading(u, "The tray icon is missing");
    ui_text(u, "Look behind the <b>^</b> arrow next to the clock, and drag the icon out to keep it in sight. Everything works "
               "without it: open i3-mouse again from the Start menu and Settings appears.");

    ui_heading(u, "A game or remote desktop needs every key");
    ui_text(u, "Add the app in Settings › Apps. i3-mouse then stays out of the way while that app is in front. Some games also "
               "refuse clicks that no real mouse made; there is nothing i3-mouse can do about that.");
    go(u, "Open Apps settings", PANE_APPS);

    ui_heading(u, "Windows or a virus scanner warned about i3-mouse");
    ui_text(u, "The program is not signed with a paid certificate, and it reads the keyboard and moves the pointer, as its job "
               "is. It sends nothing anywhere; the only connection it makes is the daily look for a new version on GitHub, "
               "which you can turn off in Settings › About.");

    ui_heading(u, "Collecting information");
    snprintf(text, sizeof text, "If you ask for help, include a report. The log is at <tt>%s</tt>. In a terminal, "
                                "<tt>i3-mouse --doctor</tt> checks the setup and prints what it finds.",
             app_log_path()[0] ? app_log_path() : "%LOCALAPPDATA%\\i3-mouse\\i3-mouse.log");
    ui_text(u, text);
    ui_button b[] = {{COPY_REPORT, "Copy diagnostics", false, false}, {OPEN_LOG, "Open log", false, app_log_path()[0] == 0}};
    ui_buttons(u, b, 2);
}

/* ------------------------------------------------------------------ the window */

static const topic TOPICS[] = {
    {"getting-started", L"\xE734", "Getting started",
     "welcome intro first steps tray icon ring padlock paused modes esc question mark", start},
    {"mouse-mode", L"\xE962", "Mouse mode",
     "move click double triple right middle drag drop select scroll centre center display monitor faster slower hold "
     "accelerate enter windows key passthrough", mouse},
    {"hints", L"\xE8D2", "Hints", "labels letters jump vimium f backspace layout russian click after choosing", hints},
    {"grid", L"\xF0E2", "Grid", "halve half bisect screen undo display precise covers", grid},
    {"scrolling", L"\xE8CB", "Scrolling", "scroll mode reverse natural direction accelerate wheel lines notch", scrolling},
    {"all-keys", L"\xE765", "All keys", "cheat sheet shortcuts bindings reference list every mode global typing", all_keys},
    {"home-row-mods", L"\xE961", "Home-row mods",
     "corne split keyboard modtap shift alt ctrl held modifier key viewer nav layer qmk vial", home_row},
    {"customizing", L"\xE70F", "Customizing",
     "config file settings bindsym set variable speed acceleration step modtap passthrough color indicator exclude_app "
     "idle_timeout hint_chars commands reference i3 syntax edit reload terminal script autohotkey mode show pause resume quit",
     customizing},
    {"troubleshooting", L"\xE897", "Troubleshooting",
     "problem fix administrator admin elevated uac task manager padlock tray missing win+m minimise minimize game remote "
     "desktop diagnostics log doctor smartscreen defender virus antivirus signed", trouble},
};
#define NTOPICS ((int)(sizeof TOPICS / sizeof TOPICS[0]))

int help_topics(void) { return NTOPICS; }
const char *help_topic_name(int i) { return TOPICS[i].name; }

/* Every word typed must begin a word of the topic. */
static bool matches(const topic *t)
{
    char typed[128];
    snprintf(typed, sizeof typed, "%s", search);
    for (char *w = strtok(typed, " "); w; w = strtok(NULL, " ")) {
        size_t n = strlen(w);
        bool found = false;
        const char *in[] = {t->title, t->words};
        for (int k = 0; k < 2 && !found; k++)
            for (const char *s = in[k]; *s && !found; s++)
                found = (s == in[k] || s[-1] == ' ') && !_strnicmp(s, w, n);
        if (!found) return false;
    }
    return true;
}

static int shown[NTOPICS], nshown;

/* The sidebar holds the topics that match; the page stays unless it doesn't. */
static void filter(void)
{
    view_tab tabs[NTOPICS];
    int selected = -1;
    nshown = 0;
    for (int i = 0; i < NTOPICS; i++) {
        if (!matches(&TOPICS[i])) continue;
        if (i == current) selected = nshown;
        tabs[nshown] = (view_tab){TOPICS[i].icon, TOPICS[i].title};
        shown[nshown++] = i;
    }
    if (selected < 0 && nshown) {
        current = shown[selected = 0];
        view_scroll_top(me);
    }
    view_tabs(me, tabs, nshown, selected);
}

static void page(ui *u, void *data)
{
    (void)data;
    if (!nshown) {
        ui_title(u, L"\xE721", "Nothing found");
        ui_text(u, "No topic matches those words. Try fewer or shorter ones.");
        return;
    }
    ui_title(u, TOPICS[current].icon, TOPICS[current].title);
    TOPICS[current].page(u);
}

static void act(view *v, int id, double value, void *data)
{
    (void)data;
    if (id >= GO && id < GO + PANE_COUNT) {
        ui_show_settings((settings_pane)(id - GO));
        return;
    }
    switch (id) {
    case VIEW_TAB:
        if (value < nshown) help_select(v, TOPICS[shown[(int)value]].name);
        break;
    case SEARCH:
        view_entry_text(v, SEARCH, search, sizeof search);
        filter();
        view_refresh(v);
        break;
    case OPEN_CONFIG: store_ensure_file(); ui_open(store_path(), NULL); break;
    case SHOW_CONFIG: {
        char argument[1100];
        store_ensure_file();
        snprintf(argument, sizeof argument, "/select,\"%s\"", store_path());
        ui_open("explorer.exe", argument);
        break;
    }
    case RELOAD:
        app_reload();
        model_refresh();
        view_toast(v, app_config_error()[0] ? "The config has an error" : "Config read again");
        break;
    case COPY_REPORT: {
        char *text = model_diagnostics();
        ui_copy(view_window(v), text);
        free(text);
        view_toast(v, "Diagnostics copied to the clipboard");
        break;
    }
    case OPEN_LOG: ui_open(app_log_path(), NULL); break;
    case ELEVATE: install_restart(NULL, true); break;
    }
}

void help_select(view *v, const char *name)
{
    for (int i = 0; i < NTOPICS; i++)
        if (!strcmp(TOPICS[i].name, name)) {
            if (i != current) view_scroll_top(v);
            current = i;
        }
    if (!matches(&TOPICS[current])) search[0] = 0;
    filter();
    view_refresh(v);
}

view *help_view(const char *name)
{
    static const view_spec SPEC = {.title = "i3-mouse Help", .width = 900, .height = 660, .resizable = true, .sidebar = "Help",
                                   .search_id = SEARCH, .page = page, .act = act};
    if (!me) me = view_new(&SPEC);
    if (me) help_select(me, name);
    return me;
}
