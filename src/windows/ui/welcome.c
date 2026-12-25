/* The Welcome window: shown the first time and whenever something keeps i3-mouse
 * from working. One card says how things stand on this PC, one shows the keys to
 * try. The twin of src/linux/ui/welcome.c. */
#include "ui.h"

#include <stdio.h>
#include <string.h>

enum { RECORD = 1, INSTALL, LOGIN, HELP, DONE };

static view *me;
static char refusal[200];

static void logo(GpGraphics *g, double x, double y, double w, double h, double scale)
{
    (void)scale;
    draw_app_icon(g, x + (w - h) / 2, y, h, 60);
}

static void page(ui *u, void *data)
{
    const uint32_t GOOD = 0x3fb371ff, WARN = 0xe3a84aff, BAD = 0xe05a50ff, OFF = 0x8a949cff;
    char chord[64], title[200], text[400];
    (void)data;
    ui_custom(u, 64, NULL, logo);
    ui_centered(u, "Welcome to i3-mouse", 2, false);
    ui_centered(u, "Move the pointer, click, scroll and drag without leaving the keyboard.", 1, true);
    ui_gap(u, 12);

    ui_heading(u, "Your PC");
    ui_card(u);
    if (app_problem()[0]) ui_status(u, BAD, app_problem(), "Another program, such as a security tool, may forbid it.");
    else ui_status(u, GOOD, "i3-mouse hears your keys", "No permission to give, nothing to set up.");

    bool have = model_activation("normal", chord, sizeof chord);
    if (model_can_edit_shortcut("$toggle")) {
        const char *sub = refusal[0] ? refusal
                          : !strcmp(chord, "Win+M") ? "It minimised all windows before; Win+D still shows the desktop. Click to "
                                                      "choose another."
                                                    : "Click to choose another.";
        ui_chord(u, RECORD, "Mouse mode", sub, have ? chord : "NotÂ set", model_recording(me, RECORD));
    } else {
        snprintf(title, sizeof title, have ? "%s starts mouse mode" : "No shortcut starts mouse mode", chord);
        ui_status(u, have ? GOOD : WARN, title, "Set in your config file.");
    }
    if (!model_preferences()->show_tray)
        ui_status(u, OFF, "The tray icon is turned off", "You can turn it on in Settings. i3-mouse works without it.");
    else
        ui_status(u, GOOD, "The tray icon is next to the clock",
                  "Windows may put it behind the ^ arrow. Drag it out to see at a glance when a mode is on.");
    if (!install_done())
        ui_row_button(u, INSTALL, "Keep it on this PC", "Puts i3-mouse in your Programs folder and the Start menu.", "Install");
    ui_card_end(u);

    ui_heading(u, "Try it");
    ui_card(u);
    ui_keys(u, have ? chord : "–", "mouse mode: a ring circles the pointer");
    unsigned fast = model_modifier(SETTING_FAST_MODIFIER), slow = model_modifier(SETTING_SLOW_MODIFIER);
    snprintf(text, sizeof text, "move it%s%s%s%s%s%s", fast || slow ? "; hold " : "", fast ? model_modifier_name(fast) : "",
             fast ? " for faster" : "", fast && slow ? ", " : "", slow ? model_modifier_name(slow) : "",
             slow ? " for slower" : "");
    ui_keys(u, "H J K L", text);
    ui_keys(u, "Space", "click; <b>F</b> shows labels to jump anywhere");
    ui_keys(u, "?", "every key of the mode you are in");
    ui_keys(u, "Esc", "back to typing");
    ui_gap(u, 6);
    ui_card_end(u);
}

static void footer(ui *u, void *data)
{
    (void)data;
    ui_footer_check(u, LOGIN, "Open at login", model_open_at_login());
    ui_footer_button(u, DONE, "Done", true);
    ui_footer_button(u, HELP, "Show Help", false);
}

static void recorded(keyid key, unsigned mods, void *data)
{
    (void)data;
    const char *no = model_shortcut_problem("normal", key, mods);
    snprintf(refusal, sizeof refusal, "%s", no ? no : "");
    if (!no) model_set_shortcut("$toggle", key, mods);
    ui_changed();
}

static void act(view *v, int id, double value, void *data)
{
    (void)data;
    switch (id) {
    case VIEW_ACTIVE:
        if (!value) windows_forget_capture(v);
        break;
    case RECORD: {
        bool was = model_recording(v, RECORD);
        model_capture_stop();
        refusal[0] = 0;
        if (!was) model_record(v, RECORD, recorded, NULL);
        break;
    }
    case INSTALL: {
        const char *no = install_now(true);
        if (no) view_toast(v, no);
        break;
    }
    case LOGIN: model_set_open_at_login(value != 0); break;
    case HELP: ui_show(UI_WINDOW_HELP); break;
    case DONE: PostMessageW(view_window(v), WM_CLOSE, 0, 0); break;
    }
}

static void closed(view *v, void *data)
{
    (void)data;
    windows_forget_capture(v);
    model_prefs p = *model_preferences();
    if (p.onboarded || ui_quitting()) return;       /* installing starts anew, and shows it again */
    p.onboarded = true;
    model_save_preferences(&p);
}

view *welcome_view(void)
{
    static const view_spec SPEC = {.title = "Welcome to i3-mouse", .width = 620, .height = 800, .page = page,
                                   .footer = footer, .act = act, .closed = closed};
    if (!me) me = view_new(&SPEC);
    return me;
}
