# i3-mouse

Drive the mouse from the keyboard, the i3 way: modes, `hjkl`, and an i3-style
config file. Built for a 36-key Corne with home-row mods, and fine on any keyboard.

- **normal mode**: hold `h j k l` to glide the cursor (it accelerates), Space to click
- **hint mode**: labels cover the screen, type two letters and the cursor jumps there
- **grid mode**: `h j k l` halve the screen until the cursor is where you want it
- **scroll mode**: `h j k l` scroll smoothly

macOS works now. Linux (X11, for i3) is written but untested on a real machine; Windows is next. The core is portable
C with one small backend per OS.

## Install (macOS)

Needs the Xcode command line tools (`xcode-select --install`).

```sh
make test       # engine tests
make install    # builds I3Mouse.app into ~/Applications and starts it at login
```

macOS then asks for the **Accessibility** permission (System Settings → Privacy &
Security → Accessibility → I3Mouse; on macOS 27 and later the list is called **Device
Control and Data Access**). Turn it on. i3-mouse notices within a second; no
restart needed. Logs go to `~/Library/Logs/i3-mouse.log`. `make uninstall` removes it.

To try it without installing, run `./build/i3-mouse -v` from a terminal. The terminal
app then needs the Accessibility permission instead.

> **After every rebuild, macOS forgets the permission.** The app is signed ad hoc, and
> macOS ties the permission to the exact binary. Turn I3Mouse off and on again in the
> Accessibility list (or remove it with `-` and run `make install` again). To avoid this,
> create a self-signed code-signing certificate once in Keychain Access (Certificate
> Assistant → Create a Certificate → type *Code Signing*, name it `i3-mouse`), then
> `make install SIGN=i3-mouse`.

## Install (Linux, X11)

Written and compile-checked, **not yet run on a real X server**. Needs a compositor
(picom) for the transparent overlay.

```sh
# Debian/Ubuntu
sudo apt install libx11-dev libxtst-dev libxrandr-dev libxrender-dev libxft-dev libxext-dev libxi-dev pkg-config xxd
# Arch
sudo pacman -S libx11 libxtst libxrandr libxrender libxft libxext libxi pkgconf vim
make && make test && ./build/i3-mouse --selftest
```

Then add `exec --no-startup-id ~/path/to/i3-mouse` to your i3 config. If i3 already binds a
chord i3-mouse wants, i3-mouse logs "already grabbed by another client" at startup. In picom,
exclude `class_g = 'i3-mouse'` from shadows and fading.

## Using it

`$mod` is Cmd on macOS (your left outer thumb on the Corne), Super on Linux.

| Keys | Does |
|---|---|
| `$mod+m` | normal mode on / off |
| `$mod+Shift+m` | straight to hint mode (`F` is Shift, `M` on the other hand) |

**normal mode**

| Keys | Does |
|---|---|
| `h j k l`, arrows | move; hold to accelerate. Arrows mean NAV + `hjkl` works too |
| hold `F` (Shift) / `D` (Alt) | ×3 faster / ×0.2 for pixel-precise moves |
| `Space`, `m` | left click; tap again quickly for double / triple click |
| `,` / `.` | middle / right click |
| `Enter` | left click and leave the mode |
| `v` | hold the left button down (drag); `v` or `Space` drops it |
| `y` / `n` | scroll up / down (they sit above and below `h`) |
| `s` | scroll mode: `hjkl` scroll, `s` back |
| `f` | hint mode (like Vimium) |
| `g` | grid mode |
| `z` | cursor to the middle of the screen |
| `o` / `Shift+o` | cursor to the next / previous display |
| `Esc`, `i`, `q`, `$mod+m` | back to typing |

Keys you don't bind are swallowed while a mode is on, so nothing leaks into the app.
Chords with `$mod` still get through (`passthrough Super`), so Cmd+C, Cmd+V and Cmd+Tab
keep working mid-drag. `Esc` always leaves a mode, even one you configured badly.

**hint mode**: type the label. `Backspace` deletes a letter. After a hint the cursor is
in normal mode, so `Space` clicks and `Enter` clicks and leaves. Labels are always two
letters; on big screens they spread out to stay that way.

**grid mode**: `h` keeps the left half, `l` the right, `k` the top, `j` the bottom.
`Backspace` undoes, `o` moves to the next display, `Space` / `Enter` click.

### Home-row mods (why holding `j` works)

On your Corne, `J K L` are Shift, Alt and Ctrl when held. Holding `j` to move down would
send Shift, not `j`. So while a mouse mode is on, these lines make a held right-side
modifier act as the letter it lives on:

```
modtap RShift j
modtap RAlt   k
modtap RCtrl  l
```

This relies on the firmware sending the *right-hand* modifier for the right hand
(`RSFT_T(KC_J)`, not `LSFT_T(KC_J)`). Run `i3-mouse --keys` and hold `J`: you should see
`RShift`. If you see `LShift` instead, either change the keymap in Vial or hold NAV and
use the arrows, which always works. Taps never have this problem: a tapped `j` is a `j`.

Physical keys, not letters: bindings name keys by their place on a US QWERTY board, so
`h` stays on the same key when you switch to the Russian layout.

## Config

i3 syntax. Start from the built-in one:

```sh
mkdir -p ~/.config/i3-mouse
i3-mouse --print-config > ~/.config/i3-mouse/config
i3-mouse --check            # parse it and list the modes
```

Your file replaces the built-in one completely, as in i3. Reload with `Shift+r` in
normal mode, or `pkill -HUP i3-mouse`. A config with an error is reported and the old one
stays in use.

```
set $mod Super
speed 300
max_speed 1800
bindsym $mod+m mode normal

mode "normal" {
    bindsym h move left
    bindsym Return click left, mode default
    ...
}
```

[config/default.conf](config/default.conf) documents every command and setting. Modes
named `hint` and `grid` get the hint labels and the grid; any other name you make up is
a plain mode with the cursor ring.

## Troubleshooting

- **Nothing happens on `$mod+m`.** Check the Accessibility permission (see the rebuild note
  above) and the log. Some password fields turn on *Secure Input*, which hides all keys
  from every app like this one until the field loses focus.
- **The cursor doesn't move but modes switch.** The permission is stale: toggle it off/on.
- **Scrolling goes the wrong way.** Set `scroll_invert yes`.
- **Which key is which?** `i3-mouse --keys` prints every key and modifier you press.

## How it's built

```
src/keys.c       physical key ids and names
src/config.c     the i3-style parser
src/engine.c     modes, bindings, motion, hints, grid (portable, no OS calls)
src/platform.h   the contract a backend implements
src/macos/       Quartz event tap, synthetic mouse events, overlay windows
src/x11/         XGrabKey/XGrabKeyboard, XTest, ARGB overlay windows (Xft, XRender)
tests/           engine tests against a fake platform (make test, ASan + UBSan)
```

A backend reads keys, tells the engine, and draws what the engine asks for. Adding an OS
means writing one file against `platform.h`.

Ideas borrowed from [warpd](https://github.com/rvaiya/warpd) (normal/hint/grid modes),
[keynav](https://github.com/jordansissel/keynav) (bisecting the screen) and Vimium (`f`
for hints). `currenti3cfg` is the i3 config the default bindings are modelled on.

## Roadmap

- run the X11 backend on the i3 machine and fix what turns up; Windows backend
- hints on real buttons and links via the macOS Accessibility API, like Homerow
- a menu bar icon showing the current mode
