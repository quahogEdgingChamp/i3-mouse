/* The model of the Linux app: live state, settings values and their setters,
 * listeners, the app's own preferences, open at login, key capture and
 * diagnostics. See model.h. A port of Model.swift and Capture.swift. */
#include "model.h"

#include <errno.h>
#include <glib/gstdio.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../engine.h"
#include "../describe.h"
#include "store.h"

static app_model M;
static bool loaded;

/* ---------------------------------------------------------------- settings table */

static const struct {
    const char  *key;
    setting_kind kind;
    size_t       offset;
} SETTINGS[SETTING_COUNT] = {
#define S(id, key, kind, field) [id] = {key, kind, offsetof(settings_values, field)}
    S(SETTING_SPEED, "speed", SETTING_NUMBER, speed),
    S(SETTING_MAX_SPEED, "max_speed", SETTING_NUMBER, max_speed),
    S(SETTING_ACCELERATION, "acceleration", SETTING_NUMBER, acceleration),
    S(SETTING_STEP, "step", SETTING_NUMBER, step),
    S(SETTING_FAST_MULTIPLIER, "fast_multiplier", SETTING_NUMBER, fast_multiplier),
    S(SETTING_SLOW_MULTIPLIER, "slow_multiplier", SETTING_NUMBER, slow_multiplier),
    S(SETTING_SCROLL_SPEED, "scroll_speed", SETTING_NUMBER, scroll_speed),
    S(SETTING_SCROLL_MAX_SPEED, "scroll_max_speed", SETTING_NUMBER, scroll_max_speed),
    S(SETTING_SCROLL_ACCELERATION, "scroll_acceleration", SETTING_NUMBER, scroll_acceleration),
    S(SETTING_SCROLL_STEP, "scroll_step", SETTING_NUMBER, scroll_step),
    S(SETTING_HINT_SPACING, "hint_spacing", SETTING_NUMBER, hint_spacing),
    S(SETTING_HINT_FONT_SIZE, "hint_font_size", SETTING_NUMBER, hint_font_size),
    S(SETTING_IDLE_TIMEOUT, "idle_timeout", SETTING_NUMBER, idle_timeout),
    S(SETTING_INDICATOR_SIZE, "indicator_size", SETTING_NUMBER, indicator_size),
    S(SETTING_SCROLL_INVERT, "scroll_invert", SETTING_FLAG, scroll_invert),
    S(SETTING_HINT_CLICK, "hint_click", SETTING_FLAG, hint_click),
    S(SETTING_FAST_MODIFIER, "fast_modifier", SETTING_MODIFIER, fast_modifier),
    S(SETTING_SLOW_MODIFIER, "slow_modifier", SETTING_MODIFIER, slow_modifier),
    S(SETTING_HINT_CHARS, "hint_chars", SETTING_TEXT, hint_chars),
    S(SETTING_HINT_THEN, "hint_then", SETTING_TEXT, hint_then),
    S(SETTING_COLOR_INDICATOR, "color indicator", SETTING_COLOR, color_indicator),
    S(SETTING_COLOR_INDICATOR_DRAG, "color indicator_drag", SETTING_COLOR, color_indicator_drag),
    S(SETTING_COLOR_HINT_BG, "color hint_bg", SETTING_COLOR, color_hint_bg),
    S(SETTING_COLOR_HINT_FG, "color hint_fg", SETTING_COLOR, color_hint_fg),
    S(SETTING_COLOR_HINT_TYPED, "color hint_typed", SETTING_COLOR, color_hint_typed),
    S(SETTING_COLOR_GRID, "color grid", SETTING_COLOR, color_grid),
#undef S
};

setting_kind model_setting_kind(model_setting s) { return SETTINGS[s].kind; }
const char *model_setting_key(model_setting s) { return SETTINGS[s].key; }

static void *field(settings_values *v, model_setting s) { return (char *)v + SETTINGS[s].offset; }

static void values_from_config(const config *c, settings_values *v)
{
    v->speed = c->speed;
    v->max_speed = c->max_speed;
    v->acceleration = c->acceleration;
    v->step = c->step;
    v->fast_multiplier = c->fast_multiplier;
    v->slow_multiplier = c->slow_multiplier;
    v->fast_modifier = c->fast_modifier;
    v->slow_modifier = c->slow_modifier;
    v->scroll_speed = c->scroll_speed;
    v->scroll_max_speed = c->scroll_max_speed;
    v->scroll_acceleration = c->scroll_acceleration;
    v->scroll_step = c->scroll_step;
    v->scroll_invert = c->scroll_invert;
    snprintf(v->hint_chars, sizeof v->hint_chars, "%s", c->hint_chars);
    v->hint_spacing = c->hint_spacing;
    v->hint_font_size = c->hint_font_size;
    snprintf(v->hint_then, sizeof v->hint_then, "%s", describe_mode_name(c, c->hint_then));
    v->hint_click = c->hint_click;
    v->idle_timeout = c->idle_timeout;
    v->indicator_size = c->indicator_size;
    v->color_indicator = c->color_indicator;
    v->color_indicator_drag = c->color_indicator_drag;
    v->color_hint_bg = c->color_hint_bg;
    v->color_hint_fg = c->color_hint_fg;
    v->color_hint_typed = c->color_hint_typed;
    v->color_grid = c->color_grid;
    v->nexclude_apps = c->nexclude_apps;
    for (int i = 0; i < c->nexclude_apps; i++)
        snprintf(v->exclude_apps[i], sizeof v->exclude_apps[i], "%s", c->exclude_apps[i]);
}

/* The built-in config, parsed once; NULL if it does not parse. */
static const config *default_config(void)
{
    static config c;   /* large: not on the stack */
    static bool done, ok;
    if (!done) {
        char err[256];
        ok = config_parse(config_default_text(), &c, err, sizeof err);
        if (!ok) g_warning("i3-mouse: the built-in config does not parse: %s", err);
        done = true;
    }
    return ok ? &c : NULL;
}

const settings_values *model_defaults(void)
{
    static settings_values d;
    static bool done;
    if (!done) {
        if (default_config()) values_from_config(default_config(), &d);
        done = true;
    }
    return &d;
}

/* ---------------------------------------------------------------- listeners */

typedef struct {
    guint          id;
    model_listener fn;
    gpointer       data;
} listener;

static GArray *listeners;
static guint next_listener_id = 1;
static bool notifying, notify_again;

guint model_listen(model_listener fn, gpointer data)
{
    if (!listeners) listeners = g_array_new(FALSE, FALSE, sizeof(listener));
    listener l = {next_listener_id++, fn, data};
    g_array_append_val(listeners, l);
    return l.id;
}

void model_unlisten(guint id)
{
    for (guint i = 0; listeners && i < listeners->len; i++) {
        if (g_array_index(listeners, listener, i).id == id) {
            g_array_remove_index(listeners, i);
            return;
        }
    }
}

static void unlisten_on_destroy(GtkWidget *w, gpointer id)
{
    (void)w;
    model_unlisten(GPOINTER_TO_UINT(id));
}

void model_listen_widget(GtkWidget *widget, model_listener fn, gpointer data)
{
    guint id = model_listen(fn, data);
    g_signal_connect(widget, "destroy", G_CALLBACK(unlisten_on_destroy), GUINT_TO_POINTER(id));
}

void model_changed(void)
{
    /* a listener may change the model again, or add and remove listeners */
    if (notifying) {
        notify_again = true;
        return;
    }
    notifying = true;
    do {
        notify_again = false;
        guint n = listeners ? listeners->len : 0;
        g_autofree listener *copy = g_memdup2(listeners ? listeners->data : NULL, n * sizeof(listener));
        for (guint i = 0; i < n; i++) {
            bool still = false;
            for (guint j = 0; j < listeners->len && !still; j++)
                still = g_array_index(listeners, listener, j).id == copy[i].id;
            if (still) copy[i].fn(copy[i].data);
        }
    } while (notify_again);
    notifying = false;
}

/* ---------------------------------------------------------------- preferences */

static char *prefs_path(void) { return g_build_filename(g_get_user_config_dir(), "i3-mouse", "app.ini", NULL); }

static const char *const PANE_NAMES[PANE_COUNT] = {
    "general", "movement", "scrolling", "hints", "appearance", "keys", "apps", "advanced", "about",
};

const char *model_pane_name(settings_pane pane) { return pane < PANE_COUNT ? PANE_NAMES[pane] : "general"; }

settings_pane model_pane_from_name(const char *name)
{
    for (int i = 0; name && i < PANE_COUNT; i++)
        if (!strcmp(PANE_NAMES[i], name)) return (settings_pane)i;
    return PANE_COUNT;
}

static void load_prefs(void)
{
    M.prefs.show_tray = true;
    M.prefs.settings_pane = PANE_GENERAL;
    M.prefs.check_updates = true;
    g_autoptr(GKeyFile) kf = g_key_file_new();
    g_autofree char *path = prefs_path();
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) return;
    GError *err = NULL;
    bool b = g_key_file_get_boolean(kf, "app", "show-tray-icon", &err);
    if (!err) M.prefs.show_tray = b;
    g_clear_error(&err);
    b = g_key_file_get_boolean(kf, "app", "check-for-updates", &err);
    if (!err) M.prefs.check_updates = b;
    g_clear_error(&err);
    M.prefs.last_update_check = g_key_file_get_int64(kf, "app", "last-update-check", NULL);
    M.prefs.cheat_sheet_on_enter = g_key_file_get_boolean(kf, "app", "show-keys-when-a-mode-starts", NULL);
    M.prefs.onboarded = g_key_file_get_boolean(kf, "app", "onboarded", NULL);
    g_autofree char *pane = g_key_file_get_string(kf, "app", "settings-pane", NULL);
    settings_pane p = model_pane_from_name(pane);
    if (p != PANE_COUNT) M.prefs.settings_pane = p;
}

static void save_prefs(void)
{
    g_autoptr(GKeyFile) kf = g_key_file_new();
    g_key_file_set_comment(kf, NULL, NULL, " i3-mouse remembers these itself; the settings are in config", NULL);
    g_key_file_set_boolean(kf, "app", "show-tray-icon", M.prefs.show_tray);
    g_key_file_set_boolean(kf, "app", "show-keys-when-a-mode-starts", M.prefs.cheat_sheet_on_enter);
    g_key_file_set_boolean(kf, "app", "onboarded", M.prefs.onboarded);
    g_key_file_set_string(kf, "app", "settings-pane", model_pane_name(M.prefs.settings_pane));
    g_key_file_set_boolean(kf, "app", "check-for-updates", M.prefs.check_updates);
    if (M.prefs.last_update_check) g_key_file_set_int64(kf, "app", "last-update-check", M.prefs.last_update_check);
    g_autofree char *path = prefs_path();
    g_autofree char *dir = g_path_get_dirname(path);
    GError *err = NULL;
    g_mkdir_with_parents(dir, 0755);
    if (!g_key_file_save_to_file(kf, path, &err)) {   /* atomic: g_file_set_contents */
        g_warning("i3-mouse: can't save %s: %s", path, err->message);
        g_error_free(err);
    }
}

static void ensure_loaded(void)
{
    if (loaded) return;
    loaded = true;
    load_prefs();
}

const app_model *model(void)
{
    ensure_loaded();
    return &M;
}

bool model_show_tray(void) { return model()->prefs.show_tray; }
bool model_cheat_sheet_on_enter(void) { return model()->prefs.cheat_sheet_on_enter; }

void model_set_show_tray(bool on)
{
    ensure_loaded();
    if (M.prefs.show_tray == on) return;
    M.prefs.show_tray = on;
    save_prefs();
    model_changed();
}

void model_set_cheat_sheet_on_enter(bool on)
{
    ensure_loaded();
    if (M.prefs.cheat_sheet_on_enter == on) return;
    M.prefs.cheat_sheet_on_enter = on;
    save_prefs();
    model_changed();
}

void model_set_settings_pane(settings_pane pane)
{
    ensure_loaded();
    if (pane >= PANE_COUNT || M.prefs.settings_pane == pane) return;
    M.prefs.settings_pane = pane;
    save_prefs();
}

void model_set_onboarded(bool done)
{
    ensure_loaded();
    if (M.prefs.onboarded == done) return;
    M.prefs.onboarded = done;
    save_prefs();
    model_changed();
}

void model_set_check_updates(bool on)
{
    ensure_loaded();
    if (M.prefs.check_updates == on) return;
    M.prefs.check_updates = on;
    save_prefs();
    model_changed();
}

void model_set_last_update_check(int64_t when)
{
    ensure_loaded();
    M.prefs.last_update_check = when;
    save_prefs();
    model_changed();
}

/* ---------------------------------------------------------------- live state */

/* Copies text as valid UTF-8, cut between characters when it is too long:
 * it goes into GTK labels and D-Bus strings, which refuse anything else (the
 * engine's error is itself cut at 511 bytes, maybe inside a character). */
static void copy_text(char *dst, size_t size, const char *src)
{
    g_autofree char *valid = g_utf8_make_valid(src, -1);
    size_t n = strlen(valid);
    if (n >= size) n = (size_t)(g_utf8_find_prev_char(valid, valid + size) - valid);
    memcpy(dst, valid, n);
    dst[n] = 0;
}

/* "Super+m" as people read it: "Super+M". */
static void chord_label(const char *config_chord, char *out, size_t len)
{
    g_auto(GStrv) parts = g_strsplit(config_chord, "+", -1);
    guint n = g_strv_length(parts);
    unsigned mods = 0;
    for (guint i = 0; i + 1 < n; i++) mods |= mod_from_name(parts[i]);
    keyid key = n ? key_from_name(parts[n - 1]) : KEY_NONE;
    if (key == KEY_NONE) snprintf(out, len, "%s", config_chord);
    else describe_chord(key, mods, out, len);
}

void model_refresh(void)
{
    ensure_loaded();
    copy_text(M.mode, sizeof M.mode, engine_mode_name());
    copy_text(M.problem, sizeof M.problem, app_problem());
    M.keyboard_busy = app_keyboard_busy();
    M.paused = app_paused();
    M.compositor = app_compositor();
    copy_text(M.front_app, sizeof M.front_app, app_front_app());
    M.front_excluded = app_front_excluded();
    int n = app_conflicts(M.conflicts, MODEL_MAX_CONFLICTS);
    M.nconflicts = n < MODEL_MAX_CONFLICTS ? n : MODEL_MAX_CONFLICTS;
    for (int i = 0; i < M.nconflicts; i++)
        chord_label(M.conflicts[i], M.conflict_labels[i], sizeof M.conflict_labels[i]);
    copy_text(M.config_path, sizeof M.config_path, engine_config_path());
    copy_text(M.config_error, sizeof M.config_error, engine_last_error());
    /* while a change waits to be written, the engine still has the old value */
    const config *c = engine_config();
    if (c && !store_has_pending()) values_from_config(c, &M.values);
    M.revision++;
    model_changed();
}

bool model_paused(void) { return model()->paused; }

void model_set_paused(bool paused)
{
    app_set_paused(paused);
    model_refresh();
}

void model_set_write_error(const char *message)
{
    if (!strcmp(M.write_error, message)) return;
    copy_text(M.write_error, sizeof M.write_error, message);
    model_changed();
}

void model_set_tray_available(bool available)
{
    if (M.tray_available == available) return;
    M.tray_available = available;
    model_changed();
}

/* ---------------------------------------------------------------- setters */

static void write1(model_setting s, const char *value)
{
    const char *values[] = {value};
    store_set(SETTINGS[s].key, values, 1, false);
    model_changed();
}

double model_number(model_setting s) { return *(double *)field(&M.values, s); }
bool model_flag(model_setting s) { return *(bool *)field(&M.values, s); }
unsigned model_modifier(model_setting s) { return *(unsigned *)field(&M.values, s); }
const char *model_text(model_setting s) { return field(&M.values, s); }
uint32_t model_color(model_setting s) { return *(uint32_t *)field(&M.values, s); }

void model_set_number(model_setting s, double v)
{
    g_return_if_fail(SETTINGS[s].kind == SETTING_NUMBER);
    /* the same once written (three decimals) is no change: 0.30000000000000004 is 0.3 */
    char buf[64], old[64];
    store_format_number(v, buf, sizeof buf);
    store_format_number(model_number(s), old, sizeof old);
    if (!strcmp(buf, old)) return;
    *(double *)field(&M.values, s) = v;
    write1(s, buf);
}

void model_set_flag(model_setting s, bool v)
{
    g_return_if_fail(SETTINGS[s].kind == SETTING_FLAG);
    if (model_flag(s) == v) return;
    *(bool *)field(&M.values, s) = v;
    write1(s, v ? "yes" : "no");
}

void model_set_modifier(model_setting s, unsigned bits)
{
    g_return_if_fail(SETTINGS[s].kind == SETTING_MODIFIER);
    if (model_modifier(s) == bits) return;
    *(unsigned *)field(&M.values, s) = bits;
    const char *name = describe_modifier(bits);
    write1(s, strcmp(name, "None") ? name : "none");
}

void model_set_text(model_setting s, const char *v)
{
    g_return_if_fail(SETTINGS[s].kind == SETTING_TEXT);
    if (!strcmp(model_text(s), v)) return;
    size_t size = s == SETTING_HINT_CHARS ? sizeof M.values.hint_chars : sizeof M.values.hint_then;
    snprintf(field(&M.values, s), size, "%s", v);
    write1(s, v);
}

void model_set_color(model_setting s, uint32_t rgba)
{
    g_return_if_fail(SETTINGS[s].kind == SETTING_COLOR);
    if (model_color(s) == rgba) return;
    *(uint32_t *)field(&M.values, s) = rgba;
    char buf[16];
    snprintf(buf, sizeof buf, "#%08x", rgba);
    write1(s, buf);
}

void model_set_exclude_apps(const char *const *apps, int n)
{
    if (n > MAX_EXCLUDES) n = MAX_EXCLUDES;
    for (int i = 0; i < n; i++) snprintf(M.values.exclude_apps[i], sizeof M.values.exclude_apps[i], "%s", apps[i]);
    M.values.nexclude_apps = n;
    store_set("exclude_app", apps, n, false);
    model_changed();
}

const char *model_modifier_name(unsigned bits)
{
    static const unsigned ORDER[] = {MOD_SUPER, MOD_CTRL, MOD_ALT, MOD_SHIFT};
    static char names[G_N_ELEMENTS(ORDER)][32];
    static int next;
    /* a few calls may share one printf */
    char *out = names[next++ % G_N_ELEMENTS(names)];
    out[0] = 0;
    for (size_t i = 0; i < G_N_ELEMENTS(ORDER); i++) {
        if (!(bits & ORDER[i])) continue;
        if (out[0]) g_strlcat(out, "+", sizeof names[0]);
        g_strlcat(out, describe_modifier(ORDER[i]), sizeof names[0]);
    }
    return out[0] ? out : "None";
}

void model_restore(const model_setting *settings, int n)
{
    settings_values d = *model_defaults();
    for (int i = 0; i < n; i++) {
        model_setting s = settings[i];
        switch (SETTINGS[s].kind) {
        case SETTING_NUMBER: model_set_number(s, *(double *)field(&d, s)); break;
        case SETTING_FLAG: model_set_flag(s, *(bool *)field(&d, s)); break;
        case SETTING_MODIFIER: model_set_modifier(s, *(unsigned *)field(&d, s)); break;
        case SETTING_TEXT: model_set_text(s, field(&d, s)); break;
        case SETTING_COLOR: model_set_color(s, *(uint32_t *)field(&d, s)); break;
        }
    }
}

/* ---------------------------------------------------------------- modes and shortcuts */

bool model_has_mode(const char *name)
{
    const config *c = engine_config();
    return c && config_mode_index(c, name) >= 0;
}

bool model_activation(const char *mode, keyid *key, unsigned *mods)
{
    const config *c = engine_config();
    return c && config_mode_index(c, mode) > 0 && describe_activation(c, mode, key, mods);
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
    snprintf(k, sizeof k, "set %s", variable);
    describe_config_chord(key, mods, chord, sizeof chord);
    const char *values[] = {chord};
    store_set(k, values, 1, true);
}

bool model_activation_taken(void)
{
    keyid key;
    unsigned mods;
    if (!model_activation("normal", &key, &mods)) return false;
    char chord[64];
    describe_config_chord(key, mods, chord, sizeof chord);
    for (int i = 0; i < M.nconflicts; i++)
        if (!g_ascii_strcasecmp(M.conflicts[i], chord)) return true;
    return false;
}

/* A chord every app (or the desktop) uses: copy, paste, undo, quit, close,
 * preferences, switching the input method. The list of ShortcutRules in
 * SettingsPanes.swift, with Ctrl where the Mac has Command. */
static bool reserved_chord(keyid key, unsigned mods)
{
    static const keyid CTRL_KEYS[] = {KEY_Q, KEY_W, KEY_TAB, KEY_SPACE, KEY_C, KEY_V, KEY_X,
                                      KEY_Z, KEY_A, KEY_S, KEY_H, KEY_GRAVE, KEY_COMMA};
    if (mods == (MOD_CTRL | MOD_ALT) && key == KEY_SPACE) return true;
    if (mods != MOD_CTRL) return false;
    for (size_t i = 0; i < G_N_ELEMENTS(CTRL_KEYS); i++)
        if (CTRL_KEYS[i] == key) return true;
    return false;
}

const char *model_shortcut_problem(const char *mode, keyid key, unsigned mods)
{
    static char message[160];
    char chord[64];
    describe_chord(key, mods, chord, sizeof chord);
    bool function_key = key >= KEY_F1 && key <= KEY_F12;
    bool hint = !strcmp(mode, "hint");
    keyid k;
    unsigned m;
    if (!(mods & (MOD_SUPER | MOD_CTRL)) && !function_key)
        return "Use Super or Ctrl in it (Alt and Shift alone type characters), or an F key.";
    if (reserved_chord(key, mods)) {
        snprintf(message, sizeof message, "%s belongs to the desktop or every app. Pick another.", chord);
        return message;
    }
    if (model_activation(hint ? "normal" : "hint", &k, &m) && k == key && m == mods) {
        snprintf(message, sizeof message, "%s already starts %s.", chord, hint ? "mouse mode" : "hint mode");
        return message;
    }
    /* i3-mouse grabs its own chord, so that one always looks taken */
    bool current = model_activation(mode, &k, &m) && k == key && m == mods;
    if (!current && !app_chord_free(key, mods)) {
        snprintf(message, sizeof message, "%s is used by another program, probably an i3 binding.", chord);
        return message;
    }
    return NULL;
}

/* The X keysym of a key, as i3 names it: the config's names are keysyms,
 * except those of the modifier keys. */
static const char *i3_keysym(keyid key)
{
    static const struct { keyid key; const char *name; } DIFFERENT[] = {
        {KEY_LSHIFT, "Shift_L"}, {KEY_RSHIFT, "Shift_R"}, {KEY_LCTRL, "Control_L"}, {KEY_RCTRL, "Control_R"},
        {KEY_LALT, "Alt_L"}, {KEY_RALT, "Alt_R"}, {KEY_LSUPER, "Super_L"}, {KEY_RSUPER, "Super_R"},
    };
    for (size_t i = 0; i < G_N_ELEMENTS(DIFFERENT); i++)
        if (DIFFERENT[i].key == key) return DIFFERENT[i].name;
    return key_name(key);
}

char *model_i3_binding(const char *mode)
{
    keyid key = KEY_M;
    unsigned mods = MOD_SUPER;
    const config *d = default_config();
    if (!model_activation(mode, &key, &mods) && d) describe_activation(d, mode, &key, &mods);
    /* Mod4, not $mod: i3's own config may set $mod to Alt */
    return g_strdup_printf("bindsym %s%s%s%s%s %s --mode %s", mods & MOD_SUPER ? "Mod4+" : "",
                           mods & MOD_CTRL ? "Control+" : "", mods & MOD_ALT ? "Mod1+" : "",
                           mods & MOD_SHIFT ? "Shift+" : "", i3_keysym(key), model_exec_line(), mode);
}

/* ---------------------------------------------------------------- status */

model_status_kind model_status(const char **text)
{
    static char taken[128];
    if (M.problem[0]) { *text = M.problem; return MODEL_PROBLEM; }
    if (M.keyboard_busy) { *text = "Another program holds the keyboard"; return MODEL_ATTENTION; }
    if (M.paused) { *text = "Paused"; return MODEL_PAUSED; }
    if (model_activation_taken()) {
        keyid key;
        unsigned mods;
        char chord[64] = "";
        if (model_activation("normal", &key, &mods)) describe_chord(key, mods, chord, sizeof chord);
        snprintf(taken, sizeof taken, "%s is taken by another program", chord);
        *text = taken;
        return MODEL_ATTENTION;
    }
    *text = "Ready";
    return MODEL_READY;
}

const char *model_status_line(void)
{
    static char line[64];
    if (M.problem[0]) return "needs attention";
    if (M.keyboard_busy) return "keyboard held by another program";
    if (M.paused) return "paused";
    if (M.front_excluded) return "off in this app";
    if (strcmp(M.mode, "default")) {
        char title[64];
        describe_mode_title(M.mode, title, sizeof title);
        g_autofree char *lower = g_utf8_strdown(title, -1);
        copy_text(line, sizeof line, lower);
        return line;
    }
    return "ready";
}

bool model_setup_needed(void)
{
    ensure_loaded();
    return !M.prefs.onboarded || M.problem[0] || model_activation_taken();
}

/* ---------------------------------------------------------------- open at login */

static char *autostart_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "autostart", APP_ID ".desktop", NULL);
}

/* The program that starts this copy: plain "i3-mouse" when that is what
 * PATH finds, the full path of the running binary otherwise. A binary
 * replaced while it runs (an update, make install) reads "... (deleted)". */
static const char *program(void)
{
    static char *prog;
    if (prog) return prog;
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
    if (exe && g_str_has_suffix(exe, " (deleted)")) exe[strlen(exe) - strlen(" (deleted)")] = 0;
    g_autofree char *found = g_find_program_in_path("i3-mouse");
    char a[PATH_MAX], b[PATH_MAX];
    bool same = found && exe && realpath(found, a) && realpath(exe, b) && !strcmp(a, b);
    prog = g_strdup(!exe || same ? "i3-mouse" : exe);
    return prog;
}

/* Characters that make a desktop entry or a shell want the program quoted. */
#define NEEDS_QUOTES " \t\n\"'\\><~|&;$*?#()`"

/* The program as the Exec value of a desktop entry, quoted by its rules:
 * inside double quotes ", `, $ and \ take a backslash; % is always doubled. */
static char *desktop_exec(const char *prog)
{
    bool quote = strpbrk(prog, NEEDS_QUOTES) != NULL;
    GString *s = g_string_new(quote ? "\"" : "");
    for (const char *p = prog; *p; p++) {
        if (*p == '%') g_string_append_c(s, '%');
        else if (quote && strchr("\"`$\\", *p)) g_string_append_c(s, '\\');
        g_string_append_c(s, *p);
    }
    if (quote) g_string_append_c(s, '"');
    return g_string_free(s, FALSE);
}

bool model_open_at_login(void)
{
    g_autoptr(GKeyFile) kf = g_key_file_new();
    g_autofree char *path = autostart_path();
    if (!g_key_file_load_from_file(kf, path, G_KEY_FILE_NONE, NULL)) return false;
    if (g_key_file_get_boolean(kf, G_KEY_FILE_DESKTOP_GROUP, G_KEY_FILE_DESKTOP_KEY_HIDDEN, NULL)) return false;
    GError *err = NULL;
    bool enabled = g_key_file_get_boolean(kf, G_KEY_FILE_DESKTOP_GROUP, "X-GNOME-Autostart-enabled", &err);
    if (err) {   /* not there: enabled */
        g_error_free(err);
        return true;
    }
    return enabled;
}

void model_set_open_at_login(bool on)
{
    g_autofree char *path = autostart_path();
    char msg[PATH_MAX + 200];
    if (!on) {
        if (g_remove(path) != 0 && errno != ENOENT) {
            snprintf(msg, sizeof msg, "Open at login: can't remove %s: %s", path, g_strerror(errno));
            model_set_write_error(msg);
            return;
        }
        model_set_write_error("");
        model_changed();
        return;
    }
    /* GKeyFile adds the string escapes of the format on top of the Exec quoting */
    g_autoptr(GKeyFile) kf = g_key_file_new();
    g_autofree char *exec = desktop_exec(program());
    const char *group = G_KEY_FILE_DESKTOP_GROUP;
    g_key_file_set_string(kf, group, G_KEY_FILE_DESKTOP_KEY_TYPE, G_KEY_FILE_DESKTOP_TYPE_APPLICATION);
    g_key_file_set_string(kf, group, G_KEY_FILE_DESKTOP_KEY_NAME, "i3-mouse");
    g_key_file_set_string(kf, group, G_KEY_FILE_DESKTOP_KEY_COMMENT,
                          "Move the pointer, click and scroll from the keyboard");
    g_key_file_set_string(kf, group, G_KEY_FILE_DESKTOP_KEY_EXEC, exec);
    g_key_file_set_string(kf, group, G_KEY_FILE_DESKTOP_KEY_ICON, APP_ID);
    g_key_file_set_boolean(kf, group, G_KEY_FILE_DESKTOP_KEY_TERMINAL, FALSE);
    g_key_file_set_boolean(kf, group, "X-GNOME-Autostart-enabled", TRUE);
    g_autofree char *text = g_key_file_to_data(kf, NULL, NULL);
    g_autofree char *dir = g_path_get_dirname(path);
    GError *err = NULL;
    if (g_mkdir_with_parents(dir, 0755) != 0 || !g_file_set_contents(path, text, -1, &err)) {
        snprintf(msg, sizeof msg, "Open at login: can't write %s: %s", path, err ? err->message : g_strerror(errno));
        g_clear_error(&err);
        model_set_write_error(msg);
        return;
    }
    model_set_write_error("");
    model_changed();
}

/* The i3 config i3 itself would read, or NULL. */
static char *read_i3_config(void)
{
    const char *home = g_get_home_dir();
    g_autofree char *a = g_build_filename(g_get_user_config_dir(), "i3", "config", NULL);
    g_autofree char *b = g_build_filename(home, ".i3", "config", NULL);
    const char *paths[] = {a, b, "/etc/xdg/i3/config", "/etc/i3/config"};
    for (size_t i = 0; i < G_N_ELEMENTS(paths); i++) {
        char *text = NULL;
        if (g_file_get_contents(paths[i], &text, NULL, NULL)) return text;
    }
    return NULL;
}

/* An i3 config line that runs something at login which starts i3-mouse: an
 * exec or exec_always of i3-mouse itself (not `i3-mouse --mode normal`, which
 * a bindsym runs too), of dex, or of another runner of autostart entries. */
static bool starts_i3_mouse(const char *line)
{
    g_auto(GStrv) words = g_strsplit_set(line, " \t", -1);
    int i = 0;
    while (words[i] && !words[i][0]) i++;
    if (!words[i] || (strcmp(words[i], "exec") && strcmp(words[i], "exec_always"))) return false;
    bool program = false;
    for (i++; words[i]; i++) {
        g_autofree char *word = g_strdup(words[i]);
        g_strstrip(g_strdelimit(word, "'\"", ' '));
        if (!word[0] || !strcmp(word, "--no-startup-id")) continue;
        g_autofree char *name = g_path_get_basename(word);
        if (!program && (!strcmp(name, "dex") || strstr(name, "autostart"))) return true;
        if (!program && !strcmp(name, "i3-mouse")) program = true;
        else if (program && g_str_has_prefix(word, "--")) return false;   /* --mode, --show, --quit */
    }
    return program;
}

bool model_autostart_needs_exec(void)
{
    const char *desktop = getenv("XDG_CURRENT_DESKTOP");
    if (!desktop) return false;
    g_auto(GStrv) names = g_strsplit(desktop, ":", -1);
    bool i3 = false;
    for (int i = 0; names[i]; i++) i3 |= !g_ascii_strcasecmp(names[i], "i3");
    if (!i3) return false;
    g_autofree char *conf = read_i3_config();
    if (!conf) return true;
    g_auto(GStrv) lines = g_strsplit(conf, "\n", -1);
    for (int i = 0; lines[i]; i++)
        if (starts_i3_mouse(lines[i])) return false;
    return true;
}

const char *model_exec_line(void)
{
    static char line[PATH_MAX + 32];
    /* i3 hands the rest of the line to sh */
    const char *prog = program();
    g_autofree char *quoted = strpbrk(prog, NEEDS_QUOTES) ? g_shell_quote(prog) : g_strdup(prog);
    snprintf(line, sizeof line, "exec --no-startup-id %s", quoted);
    return line;
}

/* ---------------------------------------------------------------- files */

/* What a launch reports back to: the widget that asked, as long as it lives. */
typedef struct {
    GWeakRef          from;
    model_open_failed failed;
    char             *what;      /* "the config file" */
    bool              folder;
} launch;

static void launched(GObject *source, GAsyncResult *res, gpointer data)
{
    launch *l = data;
    GError *err = NULL;
    bool ok = l->folder ? gtk_file_launcher_open_containing_folder_finish(GTK_FILE_LAUNCHER(source), res, &err)
                        : gtk_file_launcher_launch_finish(GTK_FILE_LAUNCHER(source), res, &err);
    if (!ok && !g_error_matches(err, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED)) {
        g_message("i3-mouse: can't open %s: %s", l->what, err->message);
        g_autoptr(GtkWidget) from = g_weak_ref_get(&l->from);
        g_autofree char *message = g_strdup_printf("Couldn't open %s", l->what);
        if (from && l->failed) l->failed(from, message);
    }
    g_clear_error(&err);
    g_weak_ref_clear(&l->from);
    g_free(l->what);
    g_free(l);
}

static void open_path(GtkWidget *from, model_open_failed failed, const char *what, const char *path, bool folder)
{
    launch *l = g_new0(launch, 1);
    *l = (launch){.failed = failed, .what = g_strdup(what), .folder = folder};
    g_weak_ref_init(&l->from, from);
    GtkRoot *root = from ? gtk_widget_get_root(from) : NULL;
    GtkWindow *parent = GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : NULL;
    g_autoptr(GFile) file = g_file_new_for_path(path);
    g_autoptr(GtkFileLauncher) launcher = gtk_file_launcher_new(file);
    if (folder) gtk_file_launcher_open_containing_folder(launcher, parent, NULL, launched, l);
    else gtk_file_launcher_launch(launcher, parent, NULL, launched, l);
}

void model_open_config(GtkWidget *from, model_open_failed failed)
{
    store_ensure_file();
    open_path(from, failed, "the config file", store_path(), false);
}

void model_reveal_config(GtkWidget *from, model_open_failed failed)
{
    store_ensure_file();
    open_path(from, failed, "the config folder", store_path(), true);
}

void model_open_log(GtkWidget *from, model_open_failed failed)
{
    const char *log = app_log_path();
    if (log[0]) open_path(from, failed, "the log", log, false);
}

/* ---------------------------------------------------------------- diagnostics */

static const char *env_or(const char *name, const char *fallback)
{
    const char *v = getenv(name);
    return v && v[0] ? v : fallback;
}

char *model_diagnostics(void)
{
    model_refresh();
    GString *s = g_string_new(NULL);
    g_autofree char *os = g_get_os_info(G_OS_INFO_KEY_PRETTY_NAME);
    g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
    g_string_append_printf(s, "i3-mouse %s on %s\n", app_version(), os ? os : "Linux");
    g_string_append_printf(s, "binary: %s\n", exe ? exe : "?");
    g_string_append_printf(s, "session: %s, desktop: %s, display: %s\n", env_or("XDG_SESSION_TYPE", "?"),
                           env_or("XDG_CURRENT_DESKTOP", "?"), env_or("DISPLAY", "none"));
    g_string_append_printf(s, "problem: %s\n", M.problem[0] ? M.problem : "none");
    g_string_append_printf(s, "keyboard: %s\n", M.keyboard_busy ? "held by another program" : "free");
    g_string_append_printf(s, "paused: %s, mode: %s\n", M.paused ? "yes" : "no", M.mode);
    g_string_append_printf(s, "front app: %s%s\n", M.front_app[0] ? M.front_app : "?",
                           M.front_excluded ? " (excluded)" : "");
    g_string_append(s, "taken by other programs: ");
    for (int i = 0; i < M.nconflicts; i++) g_string_append_printf(s, "%s%s", i ? ", " : "", M.conflicts[i]);
    g_string_append_printf(s, "%s\n", M.nconflicts ? "" : "none");
    g_string_append_printf(s, "compositor: %s\n", M.compositor ? "yes" : "no");
    g_string_append_printf(s, "tray icon: %s\n", !M.prefs.show_tray   ? "hidden in Settings"
                                                 : M.tray_available ? "shown"
                                                                    : "no tray (StatusNotifierWatcher) running");
    g_string_append_printf(s, "config: %s\n", M.config_path[0] ? M.config_path : "built-in");
    g_string_append_printf(s, "config error: %s\n", M.config_error[0] ? M.config_error : "none");
    g_string_append_printf(s, "open at login: %s%s\n", model_open_at_login() ? "yes" : "no",
                           model_open_at_login() && model_autostart_needs_exec() ? " (i3 needs an exec line)" : "");
    GdkDisplay *d = gdk_display_get_default();
    GListModel *monitors = d ? gdk_display_get_monitors(d) : NULL;
    for (guint i = 0; monitors && i < g_list_model_get_n_items(monitors); i++) {
        g_autoptr(GdkMonitor) m = g_list_model_get_item(monitors, i);
        GdkRectangle r;
        gdk_monitor_get_geometry(m, &r);
        g_string_append_printf(s, "display %u: %dx%d at %d,%d, scale %g\n", i + 1, r.width, r.height, r.x, r.y,
                               gdk_monitor_get_scale(m));
    }
    g_string_append_printf(s, "pointer scale: %g\n", app_scale());
    g_string_append_printf(s, "log: %s", app_log_path()[0] ? app_log_path() : "stderr");
    return g_string_free(s, FALSE);
}

void model_copy_diagnostics(void)
{
    g_autofree char *text = model_diagnostics();
    GdkDisplay *d = gdk_display_get_default();
    if (d) gdk_clipboard_set_text(gdk_display_get_clipboard(d), text);
}

/* ---------------------------------------------------------------- key capture */

static capture_purpose purpose;
static capture_event events[MODEL_MAX_KEY_EVENTS];
static int nevents;
static capture_done on_chord;
static gpointer on_chord_data;
static GtkWindow *owner_window;     /* weak */
static GtkWidget *owner_widget;     /* weak: the recorder's done(data) may belong to it */
static gulong owner_handlers[2], owner_widget_handler;

static void forget_owner(void)
{
    for (size_t i = 0; i < G_N_ELEMENTS(owner_handlers); i++) {
        if (owner_window && owner_handlers[i]) g_signal_handler_disconnect(owner_window, owner_handlers[i]);
        owner_handlers[i] = 0;
    }
    if (owner_widget && owner_widget_handler) g_signal_handler_disconnect(owner_widget, owner_widget_handler);
    owner_widget_handler = 0;
    g_clear_weak_pointer(&owner_window);
    g_clear_weak_pointer(&owner_widget);
}

/* Never keep listening once the user is in another window. */
static void owner_active_changed(GtkWindow *w, GParamSpec *p, gpointer data)
{
    (void)p; (void)data;
    if (!gtk_window_is_active(w)) model_capture_stop();
}

/* The window unmapped, or the owner widget is destroyed. */
static void owner_gone(GtkWidget *w, gpointer data)
{
    (void)w; (void)data;
    model_capture_stop();
}

/* Capture stops when the owner widget is destroyed or its window goes away.
 * Viewing also stops when the window stops being active. Recording grabs the
 * keyboard, which X may report to the window as losing focus (a grab on the
 * root does), so it otherwise stops only after one chord or Esc; while it runs
 * no other app gets a key anyway. */
static void watch_owner(GtkWidget *owner, bool while_active)
{
    forget_owner();
    if (!owner) return;
    g_set_weak_pointer(&owner_widget, owner);
    owner_widget_handler = g_signal_connect(owner, "destroy", G_CALLBACK(owner_gone), NULL);
    GtkRoot *root = gtk_widget_get_root(owner);
    if (!GTK_IS_WINDOW(root)) return;
    g_set_weak_pointer(&owner_window, GTK_WINDOW(root));
    owner_handlers[0] = g_signal_connect(root, "unmap", G_CALLBACK(owner_gone), NULL);
    if (while_active)
        owner_handlers[1] = g_signal_connect(root, "notify::is-active", G_CALLBACK(owner_active_changed), NULL);
}

static void received(keyid key, unsigned mods, bool down, int native)
{
    if (purpose == CAPTURE_VIEWING) {
        memmove(&events[1], &events[0], sizeof events[0] * (MODEL_MAX_KEY_EVENTS - 1));
        capture_event *e = &events[0];
        *e = (capture_event){key, mods, down, native, ""};
        if (key == KEY_NONE) snprintf(e->label, sizeof e->label, "keycode %d", native);
        else if (key_is_modifier(key)) snprintf(e->label, sizeof e->label, "%s", describe_key(key));
        else describe_chord(key, mods, e->label, sizeof e->label);
        if (nevents < MODEL_MAX_KEY_EVENTS) nevents++;
        model_changed();
    } else if (purpose == CAPTURE_RECORDING) {
        if (!down || key == KEY_NONE || key_is_modifier(key)) return;
        capture_done done = on_chord;
        gpointer data = on_chord_data;
        model_capture_stop();
        if (key == KEY_ESCAPE && mods == 0) return;
        if (done) done(key, mods, data);
    }
}

void model_capture_record(GtkWidget *owner, capture_done done, gpointer data)
{
    on_chord = done;
    on_chord_data = data;
    purpose = CAPTURE_RECORDING;
    watch_owner(owner, false);
    app_capture_keys(received, true);
    model_changed();
}

void model_capture_view(GtkWidget *owner)
{
    nevents = 0;
    purpose = CAPTURE_VIEWING;
    watch_owner(owner, true);
    app_capture_keys(received, false);
    model_changed();
}

void model_capture_stop(void)
{
    if (purpose == CAPTURE_NONE) return;
    purpose = CAPTURE_NONE;
    on_chord = NULL;
    on_chord_data = NULL;
    forget_owner();
    app_capture_keys(NULL, false);
    model_changed();
}

capture_purpose model_capture_purpose(void) { return purpose; }
GtkWidget *model_capture_owner(void) { return purpose == CAPTURE_NONE ? NULL : owner_widget; }

int model_capture_events(const capture_event **out)
{
    *out = events;
    return nevents;
}
