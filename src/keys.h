/* Platform-neutral key ids.
 *
 * A key id names a *physical* key by where it sits on a US QWERTY board, not
 * the character it types. Every backend maps its native codes onto these, so a
 * binding such as "h" keeps working when the active layout is Russian. */
#ifndef I3M_KEYS_H
#define I3M_KEYS_H

#include <stdbool.h>

typedef enum {
    KEY_NONE = 0,
    KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F, KEY_G, KEY_H, KEY_I, KEY_J,
    KEY_K, KEY_L, KEY_M, KEY_N, KEY_O, KEY_P, KEY_Q, KEY_R, KEY_S, KEY_T,
    KEY_U, KEY_V, KEY_W, KEY_X, KEY_Y, KEY_Z,
    KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9,
    KEY_MINUS, KEY_EQUAL, KEY_LBRACKET, KEY_RBRACKET, KEY_BACKSLASH,
    KEY_SEMICOLON, KEY_APOSTROPHE, KEY_GRAVE, KEY_COMMA, KEY_PERIOD, KEY_SLASH,
    KEY_SPACE, KEY_RETURN, KEY_TAB, KEY_BACKSPACE, KEY_ESCAPE, KEY_DELETE,
    KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN,
    KEY_HOME, KEY_END, KEY_PAGEUP, KEY_PAGEDOWN,
    KEY_F1, KEY_F2, KEY_F3, KEY_F4, KEY_F5, KEY_F6, KEY_F7, KEY_F8, KEY_F9,
    KEY_F10, KEY_F11, KEY_F12,
    /* modifiers, by side */
    KEY_LSHIFT, KEY_RSHIFT, KEY_LCTRL, KEY_RCTRL, KEY_LALT, KEY_RALT,
    KEY_LSUPER, KEY_RSUPER, KEY_CAPSLOCK,
    KEY_COUNT
} keyid;

/* Modifier bits. Super is Cmd on macOS, the Windows key on Windows, Mod4 on X11. */
enum { MOD_SHIFT = 1, MOD_CTRL = 2, MOD_ALT = 4, MOD_SUPER = 8 };

keyid       key_from_name(const char *name);   /* case-insensitive; KEY_NONE if unknown */
const char *key_name(keyid k);                 /* canonical name */
unsigned    mod_from_name(const char *name);   /* 0 if not a modifier name */
bool        key_is_modifier(keyid k);
unsigned    key_modifier_bit(keyid k);         /* MOD_* for a modifier key, else 0 */
char        key_char(keyid k);                 /* unshifted US character, or 0 */
keyid       key_from_char(char c);             /* inverse of key_char (lower-case) */

#endif
