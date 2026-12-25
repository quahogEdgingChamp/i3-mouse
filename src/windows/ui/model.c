/* The state every window shows, and the one way settings are changed: by editing
 * the config file (store.c), checking it parses, and reloading. Also the app's
 * own preferences, open at login, key capture and diagnostics. The twin of
 * src/linux/ui/model.c. */
#include "ui.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../linux/describe.h"

/* ------------------------------------------------------------------ settings */

typedef enum { NUMBER, FLAG, MODIFIER, TEXT, MODE_NAME, COLOR } setting_kind;

static const struct { const char *key; setting_kind kind; size_t at; } SETTINGS[SETTING_COUNT] = {
#define S(id, key, kind, field) [id] = {key, kind, offsetof(config, field)}
    S(SETTING_SPEED, "speed", NUMBER, speed),
    S(SETTING_MAX_SPEED, "max_speed", NUMBER, max_speed),
    S(SETTING_ACCELERATION, "acceleration", NUMBER, acceleration),
    S(SETTING_STEP, "step", NUMBER, step),
    S(SETTING_FAST_MULTIPLIER, "fast_multiplier", NUMBER, fast_multiplier),
    S(SETTING_SLOW_MULTIPLIER, "slow_multiplier", NUMBER, slow_multiplier),
    S(SETTING_SCROLL_SPEED, "scroll_speed", NUMBER, scroll_speed),
    S(SETTING_SCROLL_MAX_SPEED, "scroll_max_speed", NUMBER, scroll_max_speed),
    S(SETTING_SCROLL_ACCELERATION, "scroll_acceleration", NUMBER, scroll_acceleration),
    S(SETTING_SCROLL_STEP, "scroll_step", NUMBER, scroll_step),
    S(SETTING_HINT_SPACING, "hint_spacing", NUMBER, hint_spacing),
    S(SETTING_HINT_FONT_SIZE, "hint_font_size", NUMBER, hint_font_size),
    S(SETTING_IDLE_TIMEOUT, "idle_timeout", NUMBER, idle_timeout),
    S(SETTING_INDICATOR_SIZE, "indicator_size", NUMBER, indicator_size),
    S(SETTING_SCROLL_INVERT, "scroll_invert", FLAG, scroll_invert),
    S(SETTING_HINT_CLICK, "hint_click", FLAG, hint_click),
    S(SETTING_FAST_MODIFIER, "fast_modifier", MODIFIER, fast_modifier),
    S(SETTING_SLOW_MODIFIER, "slow_modifier", MODIFIER, slow_modifier),
    S(SETTING_HINT_CHARS, "hint_chars", TEXT, hint_chars),
    S(SETTING_HINT_THEN, "hint_then", MODE_NAME, hint_then),
    S(SETTING_COLOR_INDICATOR, "color indicator", COLOR, color_indicator),
    S(SETTING_COLOR_INDICATOR_DRAG, "color indicator_drag", COLOR, color_indicator_drag),
    S(SETTING_COLOR_HINT_BG, "color hint_bg", COLOR, color_hint_bg),
    S(SETTING_COLOR_HINT_FG, "color hint_fg", COLOR, color_hint_fg),
    S(SETTING_COLOR_HINT_TYPED, "color hint_typed", COLOR, color_hint_typed),
    S(SETTING_COLOR_GRID, "color grid", COLOR, color_grid),
#undef S
};

static config shown;                /* the running config, with changes that wait to be written */
static char write_error[600];

const config *model_config(void) { return &shown; }

static void *field(config *c, model_setting s) { return (char *)c + SETTINGS[s].at; }

static config *defaults(void)
{
    static config c;                /* large: not on the stack */
    static bool done;
    char err[128];
    if (!done) done = config_parse(config_default_text(), &c, err, sizeof err);
    return &c;
}

double model_number(model_setting s) { return *(double *)field(&shown, s); }
bool model_flag(model_setting s) { return *(bool *)field(&shown, s); }
unsigned model_modifier(model_setting s) { return *(unsigned *)field(&shown, s); }
uint32_t model_color(model_setting s) { return *(uint32_t *)field(&shown, s); }

const char *model_text(model_setting s)
{
    return SETTINGS[s].kind == MODE_NAME ? describe_mode_name(&shown, *(int *)field(&shown, s)) : field(&shown, s);
}

static void write_one(model_setting s, const char *value)
{
    store_set(SETTINGS[s].key, &value, 1, false);
    ui_changed();
}

void model_set_number(model_setting s, double v)
{
    char now[64], old[64];
    store_format_number(v, now, sizeof now);
    store_format_number(model_number(s), old, sizeof old);
    if (!strcmp(now, old)) return;
    *(double *)field(&shown, s) = v;
    write_one(s, now);
}

void model_set_flag(model_setting s, bool v)
{
    if (model_flag(s) == v) return;
    *(bool *)field(&shown, s) = v;
    write_one(s, v ? "yes" : "no");
}

void model_set_modifier(model_setting s, unsigned bit)
{
    static const struct { unsigned bit; const char *name; } NAMES[] = {
        {MOD_SHIFT, "Shift"}, {MOD_CTRL, "Ctrl"}, {MOD_ALT, "Alt"}, {MOD_SUPER, "Super"}};
    const char *name = "none";
    if (model_modifier(s) == bit) return;
    for (int i = 0; i < 4; i++)
        if (NAMES[i].bit == bit) name = NAMES[i].name;
    *(unsigned *)field(&shown, s) = bit;
    write_one(s, name);
}

void model_set_text(model_setting s, const char *v)
{
    if (!strcmp(model_text(s), v)) return;
    if (SETTINGS[s].kind == MODE_NAME) {
        int m = config_mode_index(&shown, v);
        *(int *)field(&shown, s) = m < 0 ? MODE_DEFAULT : m;
    } else {
        snprintf(field(&shown, s), sizeof shown.hint_chars, "%s", v);
    }
    write_one(s, v);
}

void model_set_color(model_setting s, uint32_t rgba)
{
    char text[16];
    if (model_color(s) == rgba) return;
    *(uint32_t *)field(&shown, s) = rgba;
    snprintf(text, sizeof text, "#%08x", rgba);
    write_one(s, text);
}

void model_set_exclude_apps(char (*apps)[128], int n)
{
    char quoted[MAX_EXCLUDES][132];
    const char *values[MAX_EXCLUDES];
    n = n > MAX_EXCLUDES ? MAX_EXCLUDES : n;
    for (int i = 0; i < n; i++) {
        /* file names may have spaces */
        snprintf(quoted[i], sizeof quoted[i], strchr(apps[i], ' ') ? "\"%s\"" : "%s", apps[i]);
        snprintf(shown.exclude_apps[i], sizeof shown.exclude_apps[i], "%s", apps[i]);
        values[i] = quoted[i];
    }
    shown.nexclude_apps = n;
    store_set("exclude_app", values, n, false);
    ui_changed();
}

void model_restore(const model_setting *settings, int n)
{
    config *d = defaults();
    for (int i = 0; i < n; i++) {
        model_setting s = settings[i];
        switch (SETTINGS[s].kind) {
        case NUMBER: model_set_number(s, *(double *)field(d, s)); break;
        case FLAG: model_set_flag(s, *(bool *)field(d, s)); break;
        case MODIFIER: model_set_modifier(s, *(unsigned *)field(d, s)); break;
        case TEXT: model_set_text(s, field(d, s)); break;
        case MODE_NAME: model_set_text(s, describe_mode_name(d, *(int *)field(d, s))); break;
        case COLOR: model_set_color(s, *(uint32_t *)field(d, s)); break;
        }
    }
}

const char *model_modifier_name(unsigned bits)
{
    static const unsigned ORDER[] = {MOD_SUPER, MOD_CTRL, MOD_ALT, MOD_SHIFT};
    static char names[4][32];
    static int next;
    char *out = names[next++ % 4];      /* a few calls may share one printf */
    out[0] = 0;
    for (int i = 0; i < 4; i++)
        if (bits & ORDER[i]) {
            size_t n = strlen(out);
            snprintf(out + n, sizeof names[0] - n, "%s%s", n ? "+" : "", describe_modifier(ORDER[i]));
        }
    return out[0] ? out : "None";
}

void model_refresh(void)
{
    app_sync();
    /* while a change waits to be written, the engine still has the old value */
    if (!store_has_pending()) shown = *app_config();
    ui_changed();
}

const char *model_write_error(void) { return write_error; }

void model_set_write_error(const char *message)
{
    snprintf(write_error, sizeof write_error, "%s", message);
    ui_changed();
}

/* ------------------------------------------------------------------ modes and shortcuts */

bool model_has_mode(const char *name) { return config_mode_index(app_config(), name) >= 0; }

static bool activation(const char *mode, keyid *key, unsigned *mods)
{
    return config_mode_index(app_config(), mode) > 0 && describe_activation(app_config(), mode, key, mods);
}

bool model_activation(const char *mode, char *out, size_t len)
{
    keyid key;
    unsigned mods;
    if (!activation(mode, &key, &mods)) {
        snprintf(out, len, "Not set");
        return false;
    }
    describe_chord(key, mods, out, len);
    return true;
}

bool model_can_edit_shortcut(const char *variable)
{
    char key[64], value[256];
    snprintf(key, sizeof key, "set %s", variable);
    return store_get(key, value, sizeof value);
}

void model_set_shortcut(const char *variable, keyid key, unsigned mods)
{
    char k[64], chord[64];
    const char *value = chord;
    snprintf(k, sizeof k, "set %s", variable);
    describe_config_chord(key, mods, chord, sizeof chord);
    store_set(k, &value, 1, true);
}

/* Chords every app or Windows itself needs. Win+L never reaches a hook as a
 * chord: Windows locks the PC whatever anybody does with it. */
static bool reserved(keyid key, unsigned mods)
{
    static const keyid CTRL_KEYS[] = {KEY_Q, KEY_W, KEY_TAB, KEY_C, KEY_V, KEY_X, KEY_Z, KEY_Y, KEY_A, KEY_S, KEY_F,
                                      KEY_P, KEY_N, KEY_T, KEY_ESCAPE, KEY_BACKSPACE, KEY_DELETE};
    if (mods == MOD_SUPER) return key == KEY_L;
    if (mods == (MOD_CTRL | MOD_ALT)) return key == KEY_DELETE;
    if (mods == (MOD_CTRL | MOD_SHIFT)) return key == KEY_ESCAPE;
    if (mods != MOD_CTRL) return false;
    for (size_t i = 0; i < sizeof CTRL_KEYS / sizeof CTRL_KEYS[0]; i++)
        if (CTRL_KEYS[i] == key) return true;
    return false;
}

const char *model_shortcut_problem(const char *mode, keyid key, unsigned mods)
{
    static char message[200];
    char chord[64];
    keyid k;
    unsigned m;
    bool hint = !strcmp(mode, "hint"), function_key = key >= KEY_F1 && key <= KEY_F12;
    describe_chord(key, mods, chord, sizeof chord);
    if (!(mods & (MOD_SUPER | MOD_CTRL)) && !function_key)
        return "Use Win or Ctrl in it (Alt and Shift alone type characters or open menus), or an F key.";
    if (reserved(key, mods)) {
        snprintf(message, sizeof message, "%s belongs to Windows or to every app. Pick another.", chord);
        return message;
    }
    if (activation(hint ? "normal" : "hint", &k, &m) && k == key && m == mods) {
        snprintf(message, sizeof message, "%s already starts %s.", chord, hint ? "mouse mode" : "hint mode");
        return message;
    }
    return NULL;
}

/* ------------------------------------------------------------------ status */

model_status_kind model_status(const char **text, const char **detail)
{
    static char line[200];
    *detail = NULL;
    if (app_problem()[0]) {
        *text = app_problem();
        *detail = "Another program, such as a security tool, may forbid it. The log has the details.";
        return MODEL_PROBLEM;
    }
    if (app_paused()) {
        *text = "Paused";
        return MODEL_PAUSED;
    }
    if (app_blocked_by()[0]) {
        snprintf(line, sizeof line, "%s runs as administrator", app_blocked_by());
        *text = line;
        *detail = "Windows keeps the keys of such programs from others. i3-mouse works again in every other window, or "
                  "there too when it runs as administrator itself.";
        return MODEL_ATTENTION;
    }
    *text = "Ready";
    return MODEL_READY;
}

const char *model_status_line(void)
{
    static char line[64];
    if (app_problem()[0]) return "needs attention";
    if (app_paused()) return "paused";
    if (app_blocked_by()[0]) return "off in this program";
    if (app_front_excluded()) return "off in this app";
    if (!strcmp(app_mode(), "default")) return "ready";
    describe_mode_title(app_mode(), line, sizeof line);
    if (line[0] >= 'A' && line[0] <= 'Z') line[0] = (char)(line[0] + 32);
    return line;
}

/* ------------------------------------------------------------------ preferences: app.ini */

static model_prefs prefs = {.show_tray = true, .check_updates = true};

static const char *const PANES[PANE_COUNT] = {"general", "movement", "scrolling", "hints", "appearance",
                                              "keys", "apps", "advanced", "about"};

const char *model_pane_name(settings_pane pane) { return pane < PANE_COUNT ? PANES[pane] : "general"; }

settings_pane model_pane_from_name(const char *name)
{
    for (int i = 0; i < PANE_COUNT; i++)
        if (!strcmp(PANES[i], name)) return (settings_pane)i;
    return PANE_COUNT;
}

static wchar_t *prefs_path(wchar_t *w)
{
    char path[1100];
    snprintf(path, sizeof path, "%s", store_path());
    char *slash = strrchr(path, '\\');
    snprintf(slash ? slash + 1 : path, 16, "app.ini");
    return view_wide(path, w, 1100);
}

const model_prefs *model_preferences(void)
{
    static bool loaded;
    if (loaded) return &prefs;
    loaded = true;
    wchar_t path[1100], text[64];
    char pane[64];
    prefs_path(path);
    prefs.show_tray = GetPrivateProfileIntW(L"app", L"show-tray-icon", 1, path) != 0;
    prefs.check_updates = GetPrivateProfileIntW(L"app", L"check-for-updates", 1, path) != 0;
    prefs.cheat_sheet_on_enter = GetPrivateProfileIntW(L"app", L"show-keys-when-a-mode-starts", 0, path) != 0;
    prefs.onboarded = GetPrivateProfileIntW(L"app", L"onboarded", 0, path) != 0;
    GetPrivateProfileStringW(L"app", L"last-update-check", L"0", text, 64, path);
    prefs.last_update_check = _wtoi64(text);
    GetPrivateProfileStringW(L"app", L"settings-pane", L"general", text, 64, path);
    WideCharToMultiByte(CP_UTF8, 0, text, -1, pane, sizeof pane, NULL, NULL);
    settings_pane p = model_pane_from_name(pane);
    prefs.pane = p == PANE_COUNT ? PANE_GENERAL : p;
    return &prefs;
}

void model_save_preferences(const model_prefs *p)
{
    wchar_t path[1100], dir[1100], text[64], pane[32];
    prefs = *p;
    prefs_path(path);
    lstrcpynW(dir, path, 1100);
    for (wchar_t *s = dir; *s; s++) {
        if (*s != L'\\' || s == dir || s[-1] == L':') continue;
        *s = 0;
        CreateDirectoryW(dir, NULL);
        *s = L'\\';
    }
    WritePrivateProfileStringW(L"app", L"show-tray-icon", p->show_tray ? L"1" : L"0", path);
    WritePrivateProfileStringW(L"app", L"check-for-updates", p->check_updates ? L"1" : L"0", path);
    WritePrivateProfileStringW(L"app", L"show-keys-when-a-mode-starts", p->cheat_sheet_on_enter ? L"1" : L"0", path);
    WritePrivateProfileStringW(L"app", L"onboarded", p->onboarded ? L"1" : L"0", path);
    WritePrivateProfileStringW(L"app", L"settings-pane", view_wide(model_pane_name(p->pane), pane, 32), path);
    swprintf(text, 64, L"%lld", (long long)p->last_update_check);
    WritePrivateProfileStringW(L"app", L"last-update-check", text, path);
    ui_changed();
}

/* ------------------------------------------------------------------ open at login */

#define RUN_KEY      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"
#define APPROVED_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run"

bool model_open_at_login(void)
{
    return !RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"i3-mouse", RRF_RT_REG_SZ, NULL, NULL, NULL);
}

/* Task Manager and Settings › Apps › Startup leave the Run entry and note here
 * that it is off: an odd first byte. Microsoft doesn't document it, so it is
 * only read, to explain why nothing starts. */
bool model_login_blocked(void)
{
    BYTE state[12] = {0};
    DWORD n = sizeof state;
    return model_open_at_login() &&
           !RegGetValueW(HKEY_CURRENT_USER, APPROVED_KEY, L"i3-mouse", RRF_RT_REG_BINARY, NULL, state, &n) && (state[0] & 1);
}

void model_set_open_at_login(bool on)
{
    LSTATUS r;
    if (on) {
        char line[1200];
        wchar_t w[1200];
        snprintf(line, sizeof line, "\"%s\"", install_program());
        view_wide(line, w, 1200);
        r = RegSetKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"i3-mouse", REG_SZ, w, (DWORD)((wcslen(w) + 1) * sizeof *w));
    } else {
        r = RegDeleteKeyValueW(HKEY_CURRENT_USER, RUN_KEY, L"i3-mouse");
        if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS;
    }
    model_set_write_error(r ? "Open at login: Windows didn't let i3-mouse change the registry" : "");
}

/* ------------------------------------------------------------------ diagnostics */

char *model_diagnostics(void)
{
    char system[128], displays[1024];
    model_refresh();
    app_windows_version(system, sizeof system);
    app_displays(displays, sizeof displays);
    return ui_format("i3-mouse %s on %s\n"
                     "program: %s%s\n"
                     "problem: %s\n"
                     "blocked by: %s\n"
                     "paused: %s, mode: %s\n"
                     "front app: %s%s\n"
                     "tray icon: %s\n"
                     "config: %s\n"
                     "config error: %s\n"
                     "open at login: %s\n"
                     "displays:\n%s\n"
                     "log: %s",
                     app_version(), system, install_program(), app_is_admin() ? " (as administrator)" : "",
                     app_problem()[0] ? app_problem() : "none", app_blocked_by()[0] ? app_blocked_by() : "none",
                     app_paused() ? "yes" : "no", app_mode(), app_front_app()[0] ? app_front_app() : "?",
                     app_front_excluded() ? " (excluded)" : "", model_preferences()->show_tray ? "shown" : "hidden in Settings",
                     app_config_path()[0] ? app_config_path() : "built-in", app_config_error()[0] ? app_config_error() : "none",
                     !model_open_at_login() ? "no" : model_login_blocked() ? "turned off in Windows' settings" : "yes",
                     displays, app_log_path()[0] ? app_log_path() : "the terminal");
}

/* ------------------------------------------------------------------ key capture */

#define RECORD_LIMIT_MS 15000       /* recording swallows every key: never for long */

static capture_purpose purpose;
static view *owner;
static int owner_what;
static capture_done on_chord;
static void *on_chord_data;
static capture_event events[CAPTURE_EVENTS];
static int nevents;

static void received(keyid key, unsigned mods, bool down, int native)
{
    if (purpose == CAPTURE_VIEWING) {
        memmove(&events[1], &events[0], sizeof events[0] * (CAPTURE_EVENTS - 1));
        capture_event *e = &events[0];
        *e = (capture_event){"", down, native};
        if (key == KEY_NONE) snprintf(e->label, sizeof e->label, "Unknown key");
        else if (key_is_modifier(key)) snprintf(e->label, sizeof e->label, "%s", describe_key(key));
        else describe_chord(key, mods, e->label, sizeof e->label);
        if (nevents < CAPTURE_EVENTS) nevents++;
        ui_changed();
    } else if (purpose == CAPTURE_RECORDING) {
        if (!down || key == KEY_NONE || key_is_modifier(key)) return;
        capture_done done = on_chord;
        void *data = on_chord_data;
        model_capture_stop();
        if (done && !(key == KEY_ESCAPE && !mods)) done(key, mods, data);
    }
}

static void begin(view *v, int what, capture_purpose p)
{
    model_capture_stop();
    owner = v;
    owner_what = what;
    purpose = p;
    nevents = 0;
    app_capture_keys(received, p == CAPTURE_RECORDING);
    if (p == CAPTURE_RECORDING) ui_later(model_capture_stop, RECORD_LIMIT_MS);
    ui_changed();
}

void model_record(view *v, int what, capture_done done, void *data)
{
    begin(v, what, CAPTURE_RECORDING);
    on_chord = done;
    on_chord_data = data;
}

void model_view_keys(view *v) { begin(v, 0, CAPTURE_VIEWING); }

void model_capture_stop(void)
{
    ui_cancel(model_capture_stop);
    if (purpose == CAPTURE_NONE) return;
    purpose = CAPTURE_NONE;
    owner = NULL;
    on_chord = NULL;
    app_capture_keys(NULL, false);
    ui_changed();
}

capture_purpose model_capture(void) { return purpose; }
view *model_capture_owner(void) { return owner; }
bool model_recording(const view *v, int what) { return purpose == CAPTURE_RECORDING && owner == v && owner_what == what; }

int model_capture_events(const capture_event **out)
{
    *out = events;
    return nevents;
}
