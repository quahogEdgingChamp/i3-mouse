# Configuration

Most people never open the config file: the Settings window changes it for you.
This page is for everything else: new bindings, new modes, and the details.

## Where it lives

i3-mouse reads the first of these that exists:

1. the file in `$I3MOUSE_CONFIG`
2. `$XDG_CONFIG_HOME/i3-mouse/config`
3. `~/.config/i3-mouse/config`; on Windows that is `%USERPROFILE%\.config\i3-mouse\config`

With none of them, it uses the built-in config. To start your own, copy it:

```sh
mkdir -p ~/.config/i3-mouse
i3-mouse --print-config > ~/.config/i3-mouse/config
```

On Windows, **Settings › Advanced › Open** makes the copy and opens it. By hand, in
PowerShell:

```powershell
mkdir -Force ~\.config\i3-mouse
i3-mouse --print-config > ~\.config\i3-mouse\config
```

Your file replaces the built-in one completely, as in i3. The Settings window
creates this copy the first time you change something. Windows line ends, a byte
order mark and UTF-16 (which older PowerShells write) are all fine.

i3-mouse reloads the file when you save it. You can also reload with `Shift+R`
in mouse mode, from the menu bar item, or with `pkill -HUP i3-mouse` (not on Windows). If the file
has an error, i3-mouse keeps the settings it had, shows the error (with the line
number) in its menu, and `i3-mouse --check` prints it.

## Syntax

The syntax is i3's:

```
# a comment
set $mod Super
set $toggle $mod+m

speed      300
max_speed  1800

bindsym $toggle mode normal

mode "normal" {
    bindsym h      move left
    bindsym Return click left, mode default
}
```

- `set $name value` defines a variable; later lines use it as `$name`.
- `bindsym CHORD COMMAND` binds a chord. Outside a `mode` block it works while
  you type (the default mode); inside one, only while that mode is on.
- Chain commands with `,` or `;`. Up to four per binding.
- `#` starts a comment at the start of a line or after a space, when a space or
  the end of the line follows. `#4cc3bc` is a colour, not a comment.
- A later binding for the same chord replaces the earlier one.

### Chords

A chord is modifiers and one key joined with `+`: `Super+Shift+m`, `Ctrl+space`,
`Shift+slash`.

| Modifier | Aliases |
|---|---|
| `Super` | `Cmd`, `Command`, `Win`, `Mod4`, `Meta` |
| `Ctrl` | `Control` |
| `Alt` | `Option`, `Opt`, `Mod1` |
| `Shift` | |

Keys are **physical** keys, named by where they sit on a US QWERTY keyboard. A
binding on `h` stays on that key in any layout, Russian included.

| Keys | Names |
|---|---|
| letters, digits | `a` … `z`, `0` … `9` |
| punctuation | `minus` `equal` `bracketleft` `bracketright` `backslash` `semicolon` `apostrophe` `grave` `comma` `period` `slash` (or the characters themselves) |
| editing | `space` `Return` `Tab` `BackSpace` `Delete` `Escape` |
| navigation | `Left` `Right` `Up` `Down` `Home` `End` `Prior` (Page Up) `Next` (Page Down) |
| function keys | `F1` … `F12` |
| modifiers, by side | `LShift` `RShift` `LCtrl` `RCtrl` `LAlt` `RAlt` `LSuper` `RSuper` |

To see what a key is called, open Settings › Advanced › Key viewer, or run
`i3-mouse --keys` in Terminal.

## Modes

The default mode is the top level: i3-mouse does nothing there except watch for
its own chords. Every `mode "name" { … }` block is a mode. While a mode is on:

- keys bound in it run their commands;
- keys not bound are swallowed, so nothing types into the app by accident;
- chords with a `passthrough` modifier (Cmd, by default) still reach the app;
- `Escape` always leaves the mode, even when it is not bound.

Two mode names are special: a mode named `hint` shows the hint labels, and one
named `grid` shows the grid. Any other name is a plain mode with the ring around
the cursor.

## Commands

| Command | Does |
|---|---|
| `mode NAME`, `exit` | switch mode (`default` or `exit`: back to typing) |
| `move left\|right\|up\|down` | move the pointer while the key is held, accelerating |
| `scroll left\|right\|up\|down` | scroll while the key is held |
| `speed fast\|slow` | faster or slower while the key is held |
| `click [left\|right\|middle]` | click; quick repeats make double and triple clicks |
| `drag [left\|right\|middle]` | press the button and keep it down; again, or a click, releases it |
| `center` | pointer to the centre of its display |
| `screen next\|prev` | pointer to the centre of the next or previous display |
| `grid left\|right\|up\|down` | in a grid mode: keep that half |
| `grid undo\|reset` | in a grid mode: one step back, or start over |
| `hint undo` | in a hint mode: delete the last typed letter |
| `reload` | read the config again |
| `help` | show or hide the cheat sheet of the current mode |
| `nop` | swallow the key and do nothing |

## Settings

| Setting | Default | Meaning |
|---|---|---|
| `speed` | `300` | pointer speed when a move key goes down, in points per second |
| `max_speed` | `1800` | top pointer speed |
| `acceleration` | `2400` | how fast it gets there, points per second² |
| `step` | `12` | a tap moves at least this far, in points |
| `fast_modifier` | `Shift` | hold it while moving to go faster (`none` to turn off) |
| `slow_modifier` | `Alt` | hold it to go slower |
| `fast_multiplier` | `3` | how much faster |
| `slow_multiplier` | `0.2` | how much slower |
| `scroll_speed` | `800` | scrolling speed, points per second |
| `scroll_max_speed` | `4000` | top scrolling speed |
| `scroll_acceleration` | `3000` | |
| `scroll_step` | `40` | a tap scrolls at least this far |
| `scroll_invert` | `no` | scroll the other way |
| `modtap MOD KEY` | see below | while a mode is on, a held `MOD` acts as `KEY` |
| `passthrough` | `Super` | unbound chords with these modifiers reach the app in a mode |
| `hint_chars` | `asdfghjklqwertyuiopzxcvbnm` | letters for hint labels, in order of preference |
| `hint_spacing` | `70` | distance between labels; grows so labels stay two letters |
| `hint_font_size` | `13` | |
| `hint_then` | `normal` | the mode after choosing a hint |
| `hint_click` | `no` | also click where the hint lands |
| `idle_timeout` | `0` | leave a mode after this many seconds without a key; `0` never |
| `exclude_app ID` | none | while this app is in front, i3-mouse stays out of the way (bundle id on macOS, window class on Linux, as `xprop WM_CLASS` shows it, program file such as `mstsc.exe` on Windows; one line per app) |
| `indicator_size` | `22` | diameter of the ring around the cursor |
| `color ELEMENT #rrggbb[aa]` | | `indicator`, `indicator_drag`, `hint_bg`, `hint_fg`, `hint_typed`, `grid` |

To find an app's bundle id: `osascript -e 'id of app "Safari"'`.

## Home-row mods

Keyboards with home-row mods (common on split keyboards such as the Corne) turn
`J K L` into Shift, Option and Control when held. Holding `j` to move down would
then send Shift. `modtap` fixes this while a mode is on:

```
modtap RShift j
modtap RAlt   k
modtap RCtrl  l
```

It relies on the keyboard sending the *right-hand* modifier for right-hand keys
(`RSFT_T(KC_J)`, not `LSFT_T(KC_J)`). Check with the key viewer: holding `J`
should show *Right ⇧*. Taps are never affected: a tapped `j` is a `j`.

## Examples

Click as soon as a hint is chosen, then go back to typing, like Vimium:

```
hint_then  default
hint_click yes
```

A mode that only scrolls, on `Ctrl+Alt+s`:

```
bindsym Ctrl+Alt+s mode wheel

mode "wheel" {
    bindsym j scroll down
    bindsym k scroll up
    bindsym Escape mode default
}
```

Leave i3-mouse out of a game and a remote desktop:

```
exclude_app com.valvesoftware.steam      # macOS
exclude_app com.microsoft.rdc.macos
exclude_app steam                        # Linux
exclude_app org.remmina.Remmina
exclude_app mstsc.exe                    # Windows
exclude_app "Some Game.exe"              # quotes, when the name has a space
```
