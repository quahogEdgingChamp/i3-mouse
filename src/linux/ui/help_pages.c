/* The topic table of Help and the pages that explain the modes: getting
 * started, mouse mode, hints, grid, scrolling and home-row mods. Keys that can
 * change (the shortcuts, the speed modifiers, the hint behaviour) are read from
 * the running config. */
#include "help_pages.h"

#include <string.h>

#include "../describe.h"

/* ---------------------------------------------------------------- live text */

static char *toggle_spec(void) { return part_activation_chord("normal"); }

static char *with_toggle(const char *spec)
{
    g_autofree char *toggle = part_activation_chord("normal");
    return g_strdup_printf("%s %s", spec, toggle);
}

static char *leave_spec(void) { return with_toggle("Esc I Q"); }

static char *bold_chord(const char *mode)
{
    g_autofree char *chord = part_activation_chord(mode);
    return g_markup_escape_text(chord, -1);
}

static char *mouse_mode_intro(void)
{
    g_autofree char *toggle = bold_chord("normal");
    return g_strdup_printf("Mouse mode is the main mode. Turn it on with <b>%s</b>. Keys you do not use here are "
                           "swallowed, so nothing you press leaks into the app below. The exception is Super: while "
                           "you hold it, your keys go to i3 as usual.", toggle);
}

static char *modifier_spec(const char *letter, unsigned mod)
{
    return g_strdup_printf("%s %s", letter, mod ? model_modifier_name(mod) : "–");
}

static char *fast_spec(void) { return modifier_spec("F", model()->values.fast_modifier); }
static char *slow_spec(void) { return modifier_spec("D", model()->values.slow_modifier); }

/* "Hold for faster, ×3." and what the modifier is, or that none is set. */
static char *speed_text(const char *what, double multiplier, unsigned mod, const char *letter, const char *extra)
{
    if (!mod)
        return g_strdup_printf("Hold for <b>%s</b>, ×%g. No key is set for it: choose one in Settings › Movement.",
                               what, multiplier);
    return g_strdup_printf("Hold for <b>%s</b>, ×%g.%s %s is the setting. On a keyboard with home-row mods, %s is %s.",
                           what, multiplier, extra, model_modifier_name(mod), letter, model_modifier_name(mod));
}

static char *fast_text(void)
{
    const settings_values *v = &model()->values;
    return speed_text("faster", v->fast_multiplier, v->fast_modifier, "F", "");
}

static char *slow_text(void)
{
    const settings_values *v = &model()->values;
    return speed_text("slower", v->slow_multiplier, v->slow_modifier, "D", " Good for pixel-precise moves.");
}

static char *hint_step_one(void)
{
    g_autofree char *hint = bold_chord("hint");
    return g_strdup_printf("Press <b>F</b> in mouse mode. To go straight to hints from typing, press <b>%s</b>.", hint);
}

static char *hint_step_three(void)
{
    const settings_values *v = &model()->values;
    const char *click = v->hint_click ? ", after a click at the spot" : "";
    if (!strcmp(v->hint_then, "default")) return g_strdup_printf("The pointer is there and your keys type again%s.", click);
    char title[64];
    describe_mode_title(v->hint_then, title, sizeof title);
    g_autofree char *mode = g_utf8_strdown(title, -1);
    g_autofree char *escaped = g_markup_escape_text(mode, -1);
    const char *then = !strcmp(v->hint_then, "normal") ? " Press <b>Space</b> to click, or <b>Enter</b> to click and leave."
                                                       : "";
    return g_strdup_printf("You land in <b>%s</b>%s.%s", escaped, click, then);
}

/* ---------------------------------------------------------------- Getting started */

static void tray_section(GtkWidget *page)
{
    GtkWidget *s = part_section(page, "The tray icon");
    part_add(s, part_text("i3-mouse lives in the system tray. Click its icon for the current mode, Settings and Help. "
                          "The icon shows what is going on."));
    GtkWidget *card = part_card(s, 10);
    part_tray_row(card, GLYPH_IDLE, "Ring", "Ready. No mode is on.");
    part_tray_row(card, GLYPH_ACTIVE, "Filled ring", "A mode is on.");
    part_tray_row(card, GLYPH_PAUSED, "Dashed ring", "Paused. i3-mouse ignores your keys.");
    part_tray_row(card, GLYPH_BUSY, "Padlock",
                  "Another program holds the keyboard, such as a screen locker or a password prompt, so i3-mouse "
                  "cannot hear your keys.");
    part_tray_row(card, GLYPH_PROBLEM, "Exclamation mark", "i3-mouse needs attention before it can work.");
    part_add(s, part_note("No icon? See Troubleshooting. Everything works without it: <tt>i3-mouse --show settings</tt> "
                          "opens Settings from a terminal or an i3 binding."));
}

static void build_start(GtkWidget *page)
{
    part_add(page, part_text("i3-mouse moves the pointer, clicks, scrolls and drags from the keyboard. It works like "
                             "i3 and vim: it has <b>modes</b>. While a mode is on, your keys control the pointer. "
                             "While no mode is on, every key goes to your apps as usual."));

    GtkWidget *s = part_section(page, "Try it in four steps");
    GtkWidget *card = part_card(s, 16);
    part_add(card, widget_step_new(1, "Turn on mouse mode", part_live_keys(toggle_spec),
                                   "A teal ring appears around the pointer. That ring means a mode is on."));
    part_add(card, widget_step_new(2, "Move the pointer", part_keys("H J K L"),
                                   "Left, down, up, right, as in vim. Tap for a small step, hold to speed up."));
    part_add(card, widget_step_new(3, "Click", part_keys("Space"),
                                   "Left click. Press it twice quickly for a double click."));
    part_add(card, widget_step_new(4, "Go back to typing", part_keys("Esc"),
                                   "The ring goes away and your keys work normally again."));

    part_add(page, widget_callout_new("i3m-info-symbolic", NULL,
                                      "Press <b>?</b> in any mode to see the keys of that mode. Press it again to hide "
                                      "them."));

    s = part_section(page, "Other ways to point");
    part_key_row(s, part_keys("F"), part_text("<b>Hints.</b> Labels cover the screen. Type one and the pointer jumps "
                                               "there."));
    part_key_row(s, part_keys("G"), part_text("<b>Grid.</b> Halve the screen again and again until you reach the "
                                               "spot."));
    part_key_row(s, part_keys("S"), part_text("<b>Scroll mode.</b> H J K L scroll instead of move."));
    part_add(s, part_note("These keys work in mouse mode. The topics in the sidebar explain each one."));

    tray_section(page);

    part_add(page, widget_callout_new("i3m-info-symbolic", NULL,
                                      "The keys on these pages are the defaults. You can change them in Settings or in "
                                      "the config file. This page shows the keys you have now where it can."));
}

/* ---------------------------------------------------------------- Mouse mode */

static void build_mouse(GtkWidget *page)
{
    part_add(page, part_live_text(mouse_mode_intro, false));

    GtkWidget *s = part_section(page, "Moving");
    part_key_row(s, part_keys("H J K L"), part_text("Left, down, up, right. The arrow keys work too."));
    part_add(s, part_text("A tap moves a small step. Hold a key and the pointer speeds up. Add a modifier to change "
                          "the pace."));
    part_key_row(s, part_live_keys(fast_spec), part_live_text(fast_text, false));
    part_key_row(s, part_live_keys(slow_spec), part_live_text(slow_text, false));

    s = part_section(page, "Clicking");
    part_key_row(s, part_keys("Space M"), part_text("Left click."));
    part_key_row(s, part_keys("."), part_text("Right click."));
    part_key_row(s, part_keys(","), part_text("Middle click."));
    part_key_row(s, part_keys("Enter"), part_text("Left click, then back to typing."));
    part_add(s, part_text("Press a click key again quickly for a double click, and a third time for a triple click. "
                          "That selects a word, then a line."));

    s = part_section(page, "Dragging");
    part_key_row(s, part_keys("V"), part_text("Hold the left button down. Move the pointer, then press <b>V</b> or "
                                               "<b>Space</b> to let go."));
    part_add(s, widget_callout_new("i3m-info-symbolic", NULL,
                                   "On X11, text you drag over is copied to the primary selection. Press <b>,</b> "
                                   "(middle click) to paste it where the pointer is."));

    s = part_section(page, "Scrolling, screens and the centre");
    part_key_row(s, part_keys("Y N"), part_text("Scroll up and down. See Scrolling for more."));
    part_key_row(s, part_keys("Z"), part_text("Put the pointer in the centre of the screen."));
    part_key_row(s, part_keys("O Shift+O"), part_text("Jump to the next or the previous display."));

    s = part_section(page, "Leaving");
    part_key_row(s, part_live_keys(leave_spec), part_text("Back to typing."));
    part_add(s, part_note("<b>Esc</b> always leaves a mode, even if you break the config file."));
}

/* ---------------------------------------------------------------- Hints */

static void build_hints(GtkWidget *page)
{
    part_add(page, part_text("Hints work like Vimium for the whole screen. Labels of two letters cover the screen. "
                             "Type a label and the pointer jumps there."));

    GtkWidget *s = part_section(page, "How to use hints");
    GtkWidget *card = part_card(s, 14);
    part_step_live(card, 1, "Show the labels", part_keys("F"), hint_step_one);
    part_add(card, widget_step_new(2, "Type a label", NULL,
                                   "Type its two letters. Typed letters are drawn in amber. The pointer jumps when "
                                   "the label is complete."));
    part_step_live(card, 3, "Carry on", NULL, hint_step_three);

    s = part_section(page, "While labels are showing");
    part_key_row(s, part_keys("Backspace"), part_text("Delete the last letter you typed."));
    part_key_row(s, part_keys("Esc"), part_text("Cancel and go back to typing."));

    part_add(page, widget_callout_new("i3m-info-symbolic", NULL,
                                      "Labels are physical keys. They work in any keyboard layout, for example "
                                      "Russian: type the key at that place on the keyboard."));

    s = part_section(page, "Settings for hints");
    part_add(s, part_note("The first two are in Settings › General, the rest in Settings › Hints."));
    GtkWidget *refs = part_card(s, 9);
    part_ref_row(refs, "After choosing a hint", "Which mode you land in. The default is mouse mode.", false);
    part_ref_row(refs, "Click where the hint lands", "Also click at the spot. Off by default.", false);
    part_ref_row(refs, "Letters, size, spacing",
                 "Which keys make the labels, and how big and far apart they are. On a big display the labels spread "
                 "out so they stay two letters long.", false);
    GtkWidget *buttons = part_buttons(s);
    part_settings_button(buttons, "Open Hints Settings", PANE_HINTS);
}

/* ---------------------------------------------------------------- Grid */

static void build_grid(GtkWidget *page)
{
    part_add(page, part_text("Grid mode finds any spot by halving the screen. Each press keeps one half, and the "
                             "pointer sits in the middle of what is left."));

    GtkWidget *s = part_section(page, "How to use the grid");
    GtkWidget *card = part_card(s, 14);
    part_add(card, widget_step_new(1, "Start", part_keys("G"),
                                   "Press <b>G</b> in mouse mode. The grid covers the display."));
    part_add(card, widget_step_new(2, "Keep a half", part_keys("H J K L"),
                                   "<b>H</b> keeps the left half, <b>L</b> the right, <b>K</b> the top and <b>J</b> "
                                   "the bottom."));
    part_add(card, widget_step_new(3, "Click", part_keys("Space Enter"),
                                   "About ten presses bring a whole display down to the size of a button. "
                                   "<b>Enter</b> clicks and goes back to typing; <b>G</b> goes back to mouse mode "
                                   "for a last nudge."));

    s = part_section(page, "More keys in grid mode");
    part_key_row(s, part_keys("Backspace"), part_text("Undo the last step."));
    part_key_row(s, part_keys("O"), part_text("Move the grid to the next display."));
    part_key_row(s, part_keys(". ,"), part_text("Right click, middle click."));
    part_key_row(s, part_keys("G Tab"), part_text("Go back to mouse mode."));
    part_key_row(s, part_keys("Esc"), part_text("Back to typing."));

    part_add(page, widget_callout_new("i3m-info-symbolic", NULL,
                                      "Use the grid when a hint label covers the thing you want to hit, or when there "
                                      "is nothing to label, like a spot in an image."));
}

/* ---------------------------------------------------------------- Scrolling */

static void build_scrolling(GtkWidget *page)
{
    part_add(page, part_text("There are two ways to scroll. Use the quick one for a short scroll and scroll mode for "
                             "a long page."));

    GtkWidget *s = part_section(page, "Quick scrolling in mouse mode");
    part_key_row(s, part_keys("Y"), part_text("Scroll up while held."));
    part_key_row(s, part_keys("N"), part_text("Scroll down while held."));
    part_add(s, part_note("<b>Y</b> sits above <b>H</b> and <b>N</b> below it, so they are easy to reach."));

    s = part_section(page, "Scroll mode");
    part_key_row(s, part_keys("S"), part_text("Turn scroll mode on. Press it again to go back to mouse mode."));
    part_key_row(s, part_keys("H J K L"), part_text("Scroll left, down, up, right. Hold a key to speed up."));
    part_key_row(s, part_keys("Space"), part_text("Click without leaving scroll mode."));
    part_key_row(s, part_keys("Enter"), part_text("Click and go back to typing."));

    s = part_section(page, "Wrong direction?");
    part_add(s, part_text("Turn on <b>Reverse</b> in Settings › Scrolling. In the config file, the line is "
                          "<tt>scroll_invert yes</tt>. Speed, top speed and step size are in the same place."));
    GtkWidget *buttons = part_buttons(s);
    part_settings_button(buttons, "Open Scrolling Settings", PANE_SCROLLING);
}

/* ---------------------------------------------------------------- Home-row mods */

static void build_home_row(GtkWidget *page)
{
    part_add(page, part_text("On a split keyboard like the Corne, the letters under your fingers often double as "
                             "modifiers. <b>J</b>, <b>K</b> and <b>L</b> are Shift, Alt and Ctrl when you hold them, "
                             "and letters when you tap them. That causes one problem for i3-mouse, and a setting fixes "
                             "it."));

    GtkWidget *s = part_section(page, "The problem");
    part_add(s, part_text("To move the pointer down you hold <b>J</b>. Held, <b>J</b> sends Shift, not the letter "
                          "<b>j</b>. Without help, the pointer would not move."));

    s = part_section(page, "The fix");
    part_add(s, part_text("While a mode is on, a held right-side modifier counts as the letter under it. These lines in "
                          "the config file do that, and they are on by default:"));
    part_code(s, "modtap RShift j\nmodtap RAlt   k\nmodtap RCtrl  l");
    part_add(s, part_text("So holding <b>J</b> still moves down, holding <b>K</b> moves up, and holding <b>L</b> moves "
                          "right."));

    s = part_section(page, "Check that it works on your board");
    GtkWidget *card = part_card(s, 14);
    part_add(card, widget_step_new(1, "Open the key viewer", NULL,
                                   "Go to Settings › Advanced › Key viewer. In a terminal, <tt>i3-mouse --keys</tt> prints "
                                   "the same."));
    part_add(card, widget_step_new(2, "Hold J", NULL,
                                   "If it shows <b>Right Shift</b>, the board sends the right-hand modifier and it "
                                   "works."));
    part_add(card, widget_step_new(3, "See Left Shift instead?", NULL,
                                   "Change the keymap so the right hand sends right-hand modifiers "
                                   "(<tt>RSFT_T(KC_J)</tt>, not <tt>LSFT_T(KC_J)</tt>). Or hold your NAV layer and use "
                                   "the arrow keys, which always work."));
    GtkWidget *buttons = part_buttons(s);
    part_settings_button(buttons, "Open Advanced Settings", PANE_ADVANCED);

    part_add(page, widget_callout_new("i3m-info-symbolic", NULL,
                                      "Taps never have this problem. A tapped <b>J</b> is always a <b>j</b>."));
}

/* ---------------------------------------------------------------- the table */

const help_topic HELP_TOPICS[HELP_TOPIC_COUNT] = {
    {"getting-started", "starred-symbolic", "Getting started",
     "welcome intro first steps tray icon ring padlock paused modes esc question mark", build_start},
    {"mouse-mode", "input-mouse-symbolic", "Mouse mode",
     "move click double triple right middle drag drop select paste primary selection scroll centre center display "
     "monitor faster slower hold accelerate enter super passthrough", build_mouse},
    {"hints", "mark-location-symbolic", "Hints",
     "labels letters jump vimium f backspace layout russian click after choosing", build_hints},
    {"grid", "view-grid-symbolic", "Grid",
     "halve half bisect screen undo display precise covers", build_grid},
    {"scrolling", "object-flip-vertical-symbolic", "Scrolling",
     "scroll mode reverse natural direction accelerate wheel", build_scrolling},
    {"all-keys", "input-keyboard-symbolic", "All keys",
     "cheat sheet shortcuts bindings reference list every mode global typing", help_build_all_keys},
    {"home-row-mods", "preferences-desktop-keyboard-shortcuts-symbolic", "Home-row mods",
     "corne split keyboard modtap shift alt ctrl held modifier key viewer nav layer qmk vial", build_home_row},
    {"customizing", "preferences-other-symbolic", "Customizing",
     "config file settings bindsym set variable speed acceleration step modtap passthrough color indicator "
     "exclude_app idle_timeout hint_chars commands reference i3 syntax edit reload remote mode show pause resume quit "
     "xprop wm_class", help_build_customizing},
    {"troubleshooting", "help-browser-symbolic", "Troubleshooting",
     "problem fix wayland x11 session conflict grab bindsym tray snixembed appindicator compositor picom locker "
     "password game remote desktop diagnostics log doctor wrong way popup menu extension firefox gtk focus closes",
     help_build_troubleshooting},
};
