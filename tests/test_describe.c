/* Tests for src/linux/describe.c: how keys, chords and bindings read on Linux. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/linux/describe.h"

#ifdef _WIN32
#define SUPER "Win"        /* the same key, by the name printed on it there */
#else
#define SUPER "Super"
#endif

static int failures, checks;
#define CHECK(cond) do { checks++; if (!(cond)) { failures++; \
    fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_STR(got, want) do { checks++; if (strcmp((got), (want))) { failures++; \
    fprintf(stderr, "%s:%d: got \"%s\", wanted \"%s\"\n", __FILE__, __LINE__, (got), (want)); } } while (0)

static config *parse(const char *text)
{
    config *c = malloc(sizeof *c);
    char err[256] = "";
    if (!c || !config_parse(text, c, err, sizeof err)) {
        fprintf(stderr, "config did not parse: %s\n", err);
        exit(2);
    }
    return c;
}

static const char *chord(keyid k, unsigned mods)
{
    static char buf[64];
    describe_chord(k, mods, buf, sizeof buf);
    return buf;
}

static const describe_row *find_row(const describe_row *rows, int n, const char *action)
{
    for (int i = 0; i < n; i++)
        if (!strcmp(rows[i].action, action)) return &rows[i];
    return NULL;
}

static int group_rank(const char *group)
{
    static const char *const order[] = {"Hints", "Move", "Click", "Scroll", "Grid", "Modes", "Other"};
    for (int i = 0; i < 7; i++)
        if (!strcmp(group, order[i])) return i;
    return -1;
}

static void test_keys(void)
{
    CHECK_STR(describe_key(KEY_M), "M");
    CHECK_STR(describe_key(KEY_5), "5");
    CHECK_STR(describe_key(KEY_SPACE), "Space");
    CHECK_STR(describe_key(KEY_RETURN), "Enter");
    CHECK_STR(describe_key(KEY_ESCAPE), "Esc");
    CHECK_STR(describe_key(KEY_TAB), "Tab");
    CHECK_STR(describe_key(KEY_BACKSPACE), "Backspace");
    CHECK_STR(describe_key(KEY_DELETE), "Delete");
    CHECK_STR(describe_key(KEY_LEFT), "←");
    CHECK_STR(describe_key(KEY_RIGHT), "→");
    CHECK_STR(describe_key(KEY_UP), "↑");
    CHECK_STR(describe_key(KEY_DOWN), "↓");
    CHECK_STR(describe_key(KEY_HOME), "Home");
    CHECK_STR(describe_key(KEY_END), "End");
    CHECK_STR(describe_key(KEY_PAGEUP), "PgUp");
    CHECK_STR(describe_key(KEY_PAGEDOWN), "PgDn");
    CHECK_STR(describe_key(KEY_F1), "F1");
    CHECK_STR(describe_key(KEY_F12), "F12");
    CHECK_STR(describe_key(KEY_CAPSLOCK), "Caps Lock");
    CHECK_STR(describe_key(KEY_COMMA), ",");
    CHECK_STR(describe_key(KEY_PERIOD), ".");
    CHECK_STR(describe_key(KEY_SLASH), "/");
    CHECK_STR(describe_key(KEY_SEMICOLON), ";");
    CHECK_STR(describe_key(KEY_APOSTROPHE), "'");
    CHECK_STR(describe_key(KEY_GRAVE), "`");
    CHECK_STR(describe_key(KEY_LBRACKET), "[");
    CHECK_STR(describe_key(KEY_RBRACKET), "]");
    CHECK_STR(describe_key(KEY_BACKSLASH), "\\");
    CHECK_STR(describe_key(KEY_MINUS), "-");
    CHECK_STR(describe_key(KEY_EQUAL), "=");
    CHECK_STR(describe_key(KEY_LSHIFT), "Left Shift");
    CHECK_STR(describe_key(KEY_RSHIFT), "Right Shift");
    CHECK_STR(describe_key(KEY_LCTRL), "Left Ctrl");
    CHECK_STR(describe_key(KEY_RCTRL), "Right Ctrl");
    CHECK_STR(describe_key(KEY_LALT), "Left Alt");
    CHECK_STR(describe_key(KEY_RALT), "Right Alt");
    CHECK_STR(describe_key(KEY_LSUPER), "Left " SUPER);
    CHECK_STR(describe_key(KEY_RSUPER), "Right " SUPER);

    /* every real key has a label, and nothing else is NULL or empty */
    for (int k = 0; k <= KEY_COUNT + 1; k++) {
        const char *s = describe_key((keyid)k);
        CHECK(s && *s);
    }
    CHECK_STR(describe_key(KEY_NONE), "?");
    CHECK_STR(describe_key(KEY_COUNT), "?");
    for (int k = KEY_A; k < KEY_COUNT; k++) CHECK(strcmp(describe_key((keyid)k), "?") != 0);
}

static void test_chords(void)
{
    CHECK_STR(chord(KEY_M, 0), "M");
    CHECK_STR(chord(KEY_M, MOD_SUPER), SUPER "+M");
    CHECK_STR(chord(KEY_M, MOD_SUPER | MOD_SHIFT), SUPER "+Shift+M");
    CHECK_STR(chord(KEY_ESCAPE, MOD_ALT | MOD_CTRL), "Ctrl+Alt+Esc");
    CHECK_STR(chord(KEY_ESCAPE, MOD_SHIFT | MOD_ALT | MOD_CTRL | MOD_SUPER), SUPER "+Ctrl+Alt+Shift+Esc");
    CHECK_STR(chord(KEY_O, MOD_SHIFT), "Shift+O");
    CHECK_STR(chord(KEY_SPACE, MOD_CTRL), "Ctrl+Space");

    /* a shifted symbol replaces Shift and the key */
    CHECK_STR(chord(KEY_SLASH, MOD_SHIFT), "?");
    CHECK_STR(chord(KEY_1, MOD_SHIFT), "!");
    CHECK_STR(chord(KEY_SEMICOLON, MOD_SHIFT), ":");
    CHECK_STR(chord(KEY_EQUAL, MOD_SHIFT), "+");
    CHECK_STR(chord(KEY_MINUS, MOD_SHIFT), "_");
    CHECK_STR(chord(KEY_SLASH, MOD_SUPER | MOD_SHIFT), SUPER "+?");
    CHECK_STR(chord(KEY_SLASH, 0), "/");
    CHECK_STR(chord(KEY_2, MOD_SHIFT), "Shift+2");

    /* a small buffer is cut, never overrun, and stays terminated */
    char small[6];
    describe_chord(KEY_M, MOD_SUPER | MOD_SHIFT, small, sizeof small);
    CHECK(strlen(small) < sizeof small);
    CHECK(!strncmp(small, SUPER "+Shift", strlen(small)));
    char one[1] = {'x'};
    describe_chord(KEY_M, 0, one, sizeof one);
    CHECK(one[0] == '\0');
    describe_chord(KEY_M, 0, one, 0);
}

static void test_parts(void)
{
    char p[DESCRIBE_MAX_PARTS][32];
    int n = describe_chord_parts(KEY_M, MOD_SUPER | MOD_SHIFT, p, DESCRIBE_MAX_PARTS);
    CHECK(n == 3);
    CHECK_STR(p[0], SUPER);
    CHECK_STR(p[1], "Shift");
    CHECK_STR(p[2], "M");

    n = describe_chord_parts(KEY_SLASH, MOD_SHIFT, p, DESCRIBE_MAX_PARTS);
    CHECK(n == 1);
    CHECK_STR(p[0], "?");

    n = describe_chord_parts(KEY_SPACE, 0, p, DESCRIBE_MAX_PARTS);
    CHECK(n == 1);
    CHECK_STR(p[0], "Space");

    n = describe_chord_parts(KEY_A, MOD_SUPER | MOD_CTRL | MOD_ALT | MOD_SHIFT, p, DESCRIBE_MAX_PARTS);
    CHECK(n == 5);
    CHECK_STR(p[0], SUPER);
    CHECK_STR(p[1], "Ctrl");
    CHECK_STR(p[2], "Alt");
    CHECK_STR(p[3], "Shift");
    CHECK_STR(p[4], "A");

    /* a short array gets the first parts only */
    n = describe_chord_parts(KEY_M, MOD_SUPER | MOD_SHIFT, p, 2);
    CHECK(n == 2);
    CHECK_STR(p[1], "Shift");
    CHECK(describe_chord_parts(KEY_M, 0, p, 0) == 0);
}

/* What describe_config_chord writes, config_parse must read back as the same chord. */
static void test_config_chords(void)
{
    char chord_text[64];
    describe_config_chord(KEY_M, MOD_SUPER | MOD_SHIFT, chord_text, sizeof chord_text);
    CHECK_STR(chord_text, "Super+Shift+m");
    describe_config_chord(KEY_RETURN, MOD_CTRL | MOD_ALT, chord_text, sizeof chord_text);
    CHECK_STR(chord_text, "Ctrl+Alt+Return");
    describe_config_chord(KEY_SLASH, MOD_SHIFT, chord_text, sizeof chord_text);
    CHECK_STR(chord_text, "Shift+slash");

    for (int k = KEY_A; k < KEY_COUNT; k++) {
        char text[2048] = "";
        size_t used = 0;
        for (unsigned mods = 0; mods < 16; mods++) {
            describe_config_chord((keyid)k, mods, chord_text, sizeof chord_text);
            used += (size_t)snprintf(text + used, sizeof text - used, "bindsym %s nop\n", chord_text);
        }
        config *c = parse(text);
        CHECK(c->nbinds == 16);
        for (unsigned mods = 0; mods < 16 && mods < (unsigned)c->nbinds; mods++) {
            CHECK(c->binds[mods].key == (keyid)k);
            CHECK(c->binds[mods].mods == mods);
        }
        free(c);
    }
}

static void test_modifiers(void)
{
    CHECK_STR(describe_modifier(0), "None");
    CHECK_STR(describe_modifier(MOD_SHIFT), "Shift");
    CHECK_STR(describe_modifier(MOD_CTRL), "Ctrl");
    CHECK_STR(describe_modifier(MOD_ALT), "Alt");
    CHECK_STR(describe_modifier(MOD_SUPER), SUPER);
    CHECK_STR(describe_modifier(MOD_SHIFT | MOD_ALT), "None");
}

static void test_mode_names(void)
{
    char t[64];
    describe_mode_title("default", t, sizeof t);
    CHECK_STR(t, "Typing");
    describe_mode_title("normal", t, sizeof t);
    CHECK_STR(t, "Mouse mode");
    describe_mode_title("hint", t, sizeof t);
    CHECK_STR(t, "Hint mode");
    describe_mode_title("grid", t, sizeof t);
    CHECK_STR(t, "Grid mode");
    describe_mode_title("scroll", t, sizeof t);
    CHECK_STR(t, "Scroll mode");
    describe_mode_title("resize", t, sizeof t);
    CHECK_STR(t, "Resize");
    describe_mode_title("Already", t, sizeof t);
    CHECK_STR(t, "Already");
    describe_mode_title("normal", t, 5);
    CHECK_STR(t, "Mous");

    config *c = parse(config_default_text());
    CHECK_STR(describe_mode_name(c, MODE_DEFAULT), "default");
    CHECK_STR(describe_mode_name(c, config_mode_index(c, "normal")), "normal");
    CHECK_STR(describe_mode_name(c, c->nmodes - 1), c->modes[c->nmodes - 1]);
    CHECK_STR(describe_mode_name(c, -1), "?");
    CHECK_STR(describe_mode_name(c, c->nmodes), "?");
    CHECK_STR(describe_mode_name(c, MAX_MODES + 5), "?");
    free(c);
}

static void test_rows_default(void)
{
    config *c = parse(config_default_text());
    describe_row rows[64];
    int normal = config_mode_index(c, "normal");
    int n = describe_rows(c, normal, rows, 64);
    CHECK(n > 10);

    const describe_row *left = find_row(rows, n, "Move left");
    CHECK(left != NULL);
    if (left) {
        CHECK(left->nkeys == 2 && left->nmore == 0);
        CHECK_STR(left->keys[0], "H");
        CHECK_STR(left->keys[1], "←");
        CHECK_STR(left->group, "Move");
    }
    const describe_row *enter = find_row(rows, n, "Left click, then back to typing");
    CHECK(enter != NULL);
    if (enter) {
        CHECK(enter->nkeys == 1);
        CHECK_STR(enter->keys[0], "Enter");
        CHECK_STR(enter->group, "Click");
    }
    const describe_row *click = find_row(rows, n, "Left click");
    CHECK(click != NULL);
    if (click) {
        CHECK(click->nkeys == 2);
        CHECK_STR(click->keys[0], "Space");
        CHECK_STR(click->keys[1], "M");
    }
    const describe_row *back = find_row(rows, n, "Back to typing");
    CHECK(back != NULL);
    if (back) {
        CHECK(back->nkeys == 4 && back->nmore == 0);
        CHECK_STR(back->keys[0], "Esc");
        CHECK_STR(back->keys[3], SUPER "+M");
        CHECK_STR(back->group, "Modes");
    }
    const describe_row *help = find_row(rows, n, "Show these keys");
    CHECK(help && help->nkeys == 1);
    if (help) CHECK_STR(help->keys[0], "?");
    const describe_row *prev = find_row(rows, n, "Previous display");
    CHECK(prev != NULL);
    if (prev) CHECK_STR(prev->keys[0], "Shift+O");
    const describe_row *drag = find_row(rows, n, "Hold left button (drag)");
    CHECK(drag != NULL);
    CHECK(find_row(rows, n, "Centre of the screen") != NULL);
    CHECK(find_row(rows, n, "Hint mode") != NULL);
    CHECK(find_row(rows, n, "Scroll mode") != NULL);
    CHECK(find_row(rows, n, "Reload the config") != NULL);

    /* groups come out in the fixed order, and each action appears once */
    int last = 0;
    for (int i = 0; i < n; i++) {
        int rank = group_rank(rows[i].group);
        CHECK(rank >= 0 && rank >= last);
        last = rank;
        for (int j = i + 1; j < n; j++) CHECK(strcmp(rows[i].action, rows[j].action) != 0);
    }
    CHECK_STR(rows[0].group, "Move");
    CHECK_STR(rows[n - 1].group, "Other");

    /* inside a group, config order: H before J before K before L */
    const describe_row *down = find_row(rows, n, "Move down"), *up = find_row(rows, n, "Move up"),
                       *right = find_row(rows, n, "Move right");
    CHECK(left && down && up && right && left < down && down < up && up < right);

    /* the hint mode has a Hints group, which comes first */
    n = describe_rows(c, config_mode_index(c, "hint"), rows, 64);
    CHECK(n == 3);
    CHECK_STR(rows[0].group, "Hints");
    CHECK_STR(rows[0].action, "Delete a typed letter");
    CHECK_STR(rows[0].keys[0], "Backspace");

    /* grid mode */
    n = describe_rows(c, config_mode_index(c, "grid"), rows, 64);
    const describe_row *keep = find_row(rows, n, "Keep the left half");
    CHECK(keep && keep->nkeys == 2);
    CHECK(find_row(rows, n, "Undo the last step") != NULL);
    CHECK(find_row(rows, n, "Mouse mode") != NULL);

    /* the room in out[] is respected, and a mode without bindings has no rows */
    n = describe_rows(c, normal, rows, 3);
    CHECK(n == 3);
    CHECK(describe_rows(c, normal, rows, 0) == 0);
    CHECK(describe_rows(c, 99, rows, 64) == 0);
    free(c);
}

static void test_rows_overflow(void)
{
    config *c = parse("bindsym a move left\nbindsym b move left\nbindsym c move left\nbindsym d move left\n"
                      "bindsym e move left\nbindsym f move left\nbindsym g click\nbindsym h scroll up, mode default\n"
                      "bindsym i nop\nbindsym j hint undo\nbindsym k speed fast\nbindsym l grid undo\n"
                      "bindsym m drag right\nbindsym n screen next\nbindsym o center\nbindsym p reload\n");
    describe_row rows[32];
    int n = describe_rows(c, MODE_DEFAULT, rows, 32);
    const describe_row *left = find_row(rows, n, "Move left");
    CHECK(left != NULL);
    if (left) {
        CHECK(left->nkeys == DESCRIBE_MAX_KEYS);
        CHECK(left->nmore == 2);
        CHECK_STR(left->keys[DESCRIBE_MAX_KEYS - 1], "D");
    }
    const describe_row *chain = find_row(rows, n, "Scroll up, then back to typing");
    CHECK(chain && !strcmp(chain->group, "Scroll"));
    CHECK(find_row(rows, n, "Left click") != NULL);
    CHECK(find_row(rows, n, "Nothing") != NULL);
    CHECK(find_row(rows, n, "Delete a typed letter") != NULL);
    CHECK(find_row(rows, n, "Faster while held") != NULL);
    CHECK(find_row(rows, n, "Undo the last step") != NULL);
    CHECK(find_row(rows, n, "Hold right button (drag)") != NULL);
    CHECK(find_row(rows, n, "Next display") != NULL);
    CHECK(find_row(rows, n, "Centre of the screen") != NULL);
    CHECK(find_row(rows, n, "Reload the config") != NULL);
    CHECK_STR(rows[0].group, "Hints");
    free(c);

    /* a custom mode is named with a capital */
    c = parse("mode \"resize\" {\n bindsym r mode resize\n}\nbindsym m mode resize\n");
    n = describe_rows(c, config_mode_index(c, "resize"), rows, 32);
    CHECK(n == 1);
    CHECK_STR(rows[0].action, "Resize");
    CHECK_STR(rows[0].group, "Modes");
    free(c);
}

static void test_activation(void)
{
    config *c = parse(config_default_text());
    keyid k = KEY_NONE;
    unsigned mods = 0;
    CHECK(describe_activation(c, "normal", &k, &mods));
    CHECK(k == KEY_M && mods == MOD_SUPER);
    CHECK_STR(chord(k, mods), SUPER "+M");
    CHECK(describe_activation(c, "hint", &k, &mods));
    CHECK(k == KEY_M && mods == (MOD_SUPER | MOD_SHIFT));
    CHECK_STR(chord(k, mods), SUPER "+Shift+M");

    k = KEY_Q;
    mods = 99;
    CHECK(!describe_activation(c, "nonsense", &k, &mods));
    CHECK(k == KEY_Q && mods == 99);
    /* grid and scroll are only reached from inside the mouse mode */
    CHECK(!describe_activation(c, "grid", &k, &mods));
    CHECK(!describe_activation(c, "scroll", &k, &mods));
    free(c);
}

int main(void)
{
    test_keys();
    test_chords();
    test_parts();
    test_config_chords();
    test_modifiers();
    test_mode_names();
    test_rows_default();
    test_rows_overflow();
    test_activation();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
