/* <windows.h> for this program; every file here includes this one instead.
 * winuser.h defines MOD_ALT and MOD_SHIFT for RegisterHotKey as 1 and 4, where
 * keys.h has 4 and 1. Left in place, they would silently swap Alt and Shift in
 * whatever was included in the wrong order. */
#ifndef I3M_WINDOWS_SDK_H
#define I3M_WINDOWS_SDK_H

#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#undef MOD_ALT
#undef MOD_SHIFT

#include "../keys.h"
_Static_assert(MOD_SHIFT == 1 && MOD_ALT == 4, "the modifier bits of keys.h");

#endif
