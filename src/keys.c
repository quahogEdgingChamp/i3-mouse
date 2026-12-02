#include "keys.h"

#include <stddef.h>
#include <strings.h>

static const struct { keyid key; const char *name; char ch; } KEYS[] = {
    {KEY_A, "a", 'a'}, {KEY_B, "b", 'b'}, {KEY_C, "c", 'c'}, {KEY_D, "d", 'd'},
    {KEY_E, "e", 'e'}, {KEY_F, "f", 'f'}, {KEY_G, "g", 'g'}, {KEY_H, "h", 'h'},
    {KEY_I, "i", 'i'}, {KEY_J, "j", 'j'}, {KEY_K, "k", 'k'}, {KEY_L, "l", 'l'},
    {KEY_M, "m", 'm'}, {KEY_N, "n", 'n'}, {KEY_O, "o", 'o'}, {KEY_P, "p", 'p'},
    {KEY_Q, "q", 'q'}, {KEY_R, "r", 'r'}, {KEY_S, "s", 's'}, {KEY_T, "t", 't'},
    {KEY_U, "u", 'u'}, {KEY_V, "v", 'v'}, {KEY_W, "w", 'w'}, {KEY_X, "x", 'x'},
    {KEY_Y, "y", 'y'}, {KEY_Z, "z", 'z'},
    {KEY_0, "0", '0'}, {KEY_1, "1", '1'}, {KEY_2, "2", '2'}, {KEY_3, "3", '3'},
    {KEY_4, "4", '4'}, {KEY_5, "5", '5'}, {KEY_6, "6", '6'}, {KEY_7, "7", '7'},
    {KEY_8, "8", '8'}, {KEY_9, "9", '9'},
    {KEY_MINUS, "minus", '-'}, {KEY_EQUAL, "equal", '='},
    {KEY_LBRACKET, "bracketleft", '['}, {KEY_RBRACKET, "bracketright", ']'},
    {KEY_BACKSLASH, "backslash", '\\'}, {KEY_SEMICOLON, "semicolon", ';'},
    {KEY_APOSTROPHE, "apostrophe", '\''}, {KEY_GRAVE, "grave", '`'},
    {KEY_COMMA, "comma", ','}, {KEY_PERIOD, "period", '.'}, {KEY_SLASH, "slash", '/'},
    {KEY_SPACE, "space", ' '}, {KEY_RETURN, "Return", 0}, {KEY_TAB, "Tab", 0},
    {KEY_BACKSPACE, "BackSpace", 0}, {KEY_ESCAPE, "Escape", 0}, {KEY_DELETE, "Delete", 0},
    {KEY_LEFT, "Left", 0}, {KEY_RIGHT, "Right", 0}, {KEY_UP, "Up", 0}, {KEY_DOWN, "Down", 0},
    {KEY_HOME, "Home", 0}, {KEY_END, "End", 0}, {KEY_PAGEUP, "Prior", 0}, {KEY_PAGEDOWN, "Next", 0},
    {KEY_F1, "F1", 0}, {KEY_F2, "F2", 0}, {KEY_F3, "F3", 0}, {KEY_F4, "F4", 0},
    {KEY_F5, "F5", 0}, {KEY_F6, "F6", 0}, {KEY_F7, "F7", 0}, {KEY_F8, "F8", 0},
    {KEY_F9, "F9", 0}, {KEY_F10, "F10", 0}, {KEY_F11, "F11", 0}, {KEY_F12, "F12", 0},
    {KEY_LSHIFT, "LShift", 0}, {KEY_RSHIFT, "RShift", 0},
    {KEY_LCTRL, "LCtrl", 0}, {KEY_RCTRL, "RCtrl", 0},
    {KEY_LALT, "LAlt", 0}, {KEY_RALT, "RAlt", 0},
    {KEY_LSUPER, "LSuper", 0}, {KEY_RSUPER, "RSuper", 0},
    {KEY_CAPSLOCK, "Caps_Lock", 0},
};

/* Extra spellings accepted in config files (X keysym names, macOS names, symbols). */
static const struct { const char *alias; keyid key; } ALIASES[] = {
    {"-", KEY_MINUS}, {"=", KEY_EQUAL}, {"[", KEY_LBRACKET}, {"]", KEY_RBRACKET},
    {"\\", KEY_BACKSLASH}, {";", KEY_SEMICOLON}, {"'", KEY_APOSTROPHE}, {"`", KEY_GRAVE},
    {",", KEY_COMMA}, {".", KEY_PERIOD}, {"/", KEY_SLASH},
    {"Enter", KEY_RETURN}, {"Esc", KEY_ESCAPE}, {"Backspace", KEY_BACKSPACE},
    {"Page_Up", KEY_PAGEUP}, {"PageUp", KEY_PAGEUP}, {"Page_Down", KEY_PAGEDOWN},
    {"PageDown", KEY_PAGEDOWN},
    {"Shift_L", KEY_LSHIFT}, {"Shift_R", KEY_RSHIFT}, {"Control_L", KEY_LCTRL},
    {"Control_R", KEY_RCTRL}, {"Alt_L", KEY_LALT}, {"Alt_R", KEY_RALT},
    {"Super_L", KEY_LSUPER}, {"Super_R", KEY_RSUPER},
    {"LControl", KEY_LCTRL}, {"RControl", KEY_RCTRL},
    {"LOption", KEY_LALT}, {"ROption", KEY_RALT}, {"LCmd", KEY_LSUPER}, {"RCmd", KEY_RSUPER},
    {"LWin", KEY_LSUPER}, {"RWin", KEY_RSUPER},
};

static const struct { const char *name; unsigned bit; } MODS[] = {
    {"Shift", MOD_SHIFT}, {"Ctrl", MOD_CTRL}, {"Control", MOD_CTRL},
    {"Alt", MOD_ALT}, {"Option", MOD_ALT}, {"Opt", MOD_ALT}, {"Mod1", MOD_ALT},
    {"Super", MOD_SUPER}, {"Cmd", MOD_SUPER}, {"Command", MOD_SUPER},
    {"Win", MOD_SUPER}, {"Mod4", MOD_SUPER}, {"Meta", MOD_SUPER},
};

#define LEN(a) (sizeof(a) / sizeof((a)[0]))

keyid key_from_name(const char *name)
{
    for (size_t i = 0; i < LEN(KEYS); i++)
        if (!strcasecmp(KEYS[i].name, name)) return KEYS[i].key;
    for (size_t i = 0; i < LEN(ALIASES); i++)
        if (!strcasecmp(ALIASES[i].alias, name)) return ALIASES[i].key;
    return KEY_NONE;
}

const char *key_name(keyid k)
{
    for (size_t i = 0; i < LEN(KEYS); i++)
        if (KEYS[i].key == k) return KEYS[i].name;
    return "?";
}

unsigned mod_from_name(const char *name)
{
    for (size_t i = 0; i < LEN(MODS); i++)
        if (!strcasecmp(MODS[i].name, name)) return MODS[i].bit;
    return 0;
}

bool key_is_modifier(keyid k) { return k >= KEY_LSHIFT && k <= KEY_RSUPER; }

unsigned key_modifier_bit(keyid k)
{
    switch (k) {
    case KEY_LSHIFT: case KEY_RSHIFT: return MOD_SHIFT;
    case KEY_LCTRL:  case KEY_RCTRL:  return MOD_CTRL;
    case KEY_LALT:   case KEY_RALT:   return MOD_ALT;
    case KEY_LSUPER: case KEY_RSUPER: return MOD_SUPER;
    default: return 0;
    }
}

char key_char(keyid k)
{
    for (size_t i = 0; i < LEN(KEYS); i++)
        if (KEYS[i].key == k) return KEYS[i].ch;
    return 0;
}

keyid key_from_char(char c)
{
    if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    for (size_t i = 0; i < LEN(KEYS); i++)
        if (KEYS[i].ch && KEYS[i].ch == c) return KEYS[i].key;
    return KEY_NONE;
}
