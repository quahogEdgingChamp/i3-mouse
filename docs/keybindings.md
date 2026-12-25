# Keys

Every key i3-mouse uses out of the box, from the built-in config
([`config/default.conf`](../config/default.conf)).

The `?` cheat sheet lists the keys bound in the mode you are in, a few per
action. It leaves out the keys that work without a line of their own: Shift
and Alt with any key, right-hand modifiers that act as letters, `Esc`, and what
happens to every other key. This page has all of them.

**How to read it**

- `Mod` is `⌘` Command on macOS, `Super` (the Windows key, `Mod4`) on Linux and `Win`
  on Windows.
- `Alt` is `⌥` Option on macOS.
- Keys are physical keys, named by where they sit on a US QWERTY board. `h` stays
  on the same key in the Russian layout. `?` is `Shift` + the `/` key.
- *Typing* means no mode is on: every key goes to your apps. *Mouse mode* is the
  mode called `normal` in the config.

## Modes at a glance

| From | Key | To |
|---|---|---|
| Typing | `Mod+M` | Mouse mode |
| Typing | `Mod+Shift+M` | Hint mode |
| Mouse mode | `f` | Hint mode |
| Mouse mode | `g` | Grid mode |
| Mouse mode | `s` | Scroll mode |
| Scroll mode | `s` | Mouse mode |
| Grid mode | `g` or `Tab` | Mouse mode, the cursor stays where the grid put it |
| Hint mode | a label | Mouse mode, the cursor on the label's spot |
| Any mode | `Esc`, `Mod+M` | Typing |
| Mouse mode | `i`, `q` | Typing |
| Scroll mode | `i` | Typing |
| Mouse, scroll, grid mode | `Return` | Left click, then Typing |

Grid and scroll mode have no shortcut from Typing. Use `g` or `s` from mouse
mode, **Grid Mode** in the menu bar item or tray icon, or bind one yourself (see
[Changing the keys](#changing-the-keys)).

## Typing (no mode on)

| Key | Does |
|---|---|
| `Mod+M` | Mouse mode on |
| `Mod+Shift+M` | Hint mode on |

Every other key goes to your apps as usual.

## Mouse mode

### Move

| Key | Does |
|---|---|
| `h` `j` `k` `l` | Move left, down, up, right |
| `←` `↓` `↑` `→` | The same, for a NAV layer |
| two of them at once | Move diagonally |
| `z` | Cursor to the centre of the current display |
| `o` | Cursor to the centre of the next display |
| `Shift+o` | Cursor to the centre of the previous display |

A tap moves 12 points. Held, the cursor starts at 300 points a second and
speeds up to 1800 in about 0.6 seconds.

### Faster and slower

| Hold | With a move or scroll key |
|---|---|
| `Shift` | 3 times faster (on the Corne, hold `F`) |
| `Alt` | 5 times slower, for pixel-precise moves (on the Corne, hold `D`) |
| `Shift+Alt` | Both: 0.6 times the speed |

Hold the modifier before or during the move; it works in scroll mode too. Use the
left-hand `Shift` and `Alt`: while a mode is on, the right-hand ones act as
letters (see [Right-hand modifiers](#right-hand-modifiers-are-letters)).

### Click

| Key | Does |
|---|---|
| `Space` or `m` | Left click |
| `,` | Middle click |
| `.` | Right click |
| `Return` | Left click, then back to typing |

Press a click key again quickly, at the same spot, for a double click; a third
time for a triple click. That selects a word, then a line. "Quickly" is your
system's double-click speed.

Hold `Shift` or `Alt` with a click key and the click carries it: `Shift+Space`
is a Shift-click (extends a selection), `Alt+Space` an Alt- or Option-click.

### Drag

| Key | Does |
|---|---|
| `v` | Press the left button and keep it down; the ring turns amber |
| `v`, `Space` or `m` | Let go of it |

While you drag:

- move with `h j k l` as usual, or jump: `f` and a label, or `g` and the grid,
  carry the drag across the screen. Back in mouse mode, `v` or `Space` drops it.
  In grid mode, `Space` drops it where the grid put the cursor.
- `Mod` chords still reach the app: drag over text, then `Mod+C` to copy it.
- leaving the mode (`Esc`, `i`, `q`, `Mod+M`) lets go of the button.

### Scroll

| Key | Does |
|---|---|
| `y` | Scroll up while held |
| `n` | Scroll down while held |
| `s` | Scroll mode: `h j k l` scroll instead of move |

### Other

| Key | Does |
|---|---|
| `f` | Hint mode |
| `g` | Grid mode |
| `?` | Show or hide the cheat sheet |
| `Shift+r` | Reload the config file |
| `Esc`, `i`, `q`, `Mod+M` | Back to typing |

## Scroll mode

| Key | Does |
|---|---|
| `h` `j` `k` `l` | Scroll left, down, up, right while held |
| `←` `↓` `↑` `→` | The same |
| `Shift` / `Alt` held | Scroll faster / slower |
| `Space` | Left click |
| `Return` | Left click, then back to typing |
| `?` | Show or hide the cheat sheet |
| `s` | Back to mouse mode |
| `Esc`, `i`, `Mod+M` | Back to typing |

A tap scrolls 40 points; held, scrolling speeds up from 800 to 4000 points a
second. `q`, `y`, `n`, `m`, `,`, `.`, `f`, `g` and `v` do nothing here.

## Hint mode

Labels cover every display. Each is two letters from
`asdfghjklqwertyuiopzxcvbnm`.

| Key | Does |
|---|---|
| a label's letters | Jump there, then mouse mode. No click: press `Space` next |
| `Backspace` | Delete the last letter you typed |
| `?` | Show or hide the cheat sheet |
| `Esc`, `Mod+M` | Back to typing, the cursor stays put |

- A letter that starts no label throws away what you typed, so you can start over.
- `Shift` or `Alt` + a letter types it too. `Ctrl` + a letter does nothing;
  `Mod` + a letter goes to the app.
- `i` and `q` are label letters here, so they type and don't leave.
- Every other key does nothing.
- So: `f`, two letters, `Space` clicks anywhere on the screen in four keys.

## Grid mode

Entering it, the grid is the whole display under the cursor, and the cursor
jumps to its centre. Each step keeps one half and puts the cursor in its centre.

| Key | Does |
|---|---|
| `h` or `←` | Keep the left half |
| `l` or `→` | Keep the right half |
| `k` or `↑` | Keep the top half |
| `j` or `↓` | Keep the bottom half |
| `Backspace` | Go back one step: the previous, larger area, cursor in its centre |
| `o` | Next display; the grid starts again there, full size |
| `Space` or `m` | Left click |
| `,` | Middle click |
| `.` | Right click |
| `Return` | Left click, then back to typing |
| `?` | Show or hide the cheat sheet |
| `g` or `Tab` | Mouse mode, to finish with `h j k l` |
| `Esc`, `Mod+M` | Back to typing |

- `Backspace` again and again goes back step by step to the whole display. On the
  whole display it only puts the cursor back in the centre.
- Halving stops when a half would be under 2 pixels.
- `Shift` and `Alt` change nothing here: `Shift+h` keeps the left half,
  `Shift+o` goes to the *next* display (grid mode has no "previous").
- `z`, `y`, `n`, `v`, `s`, `f`, `i` and `q` do nothing here.

## In every mode

These hold in mouse, scroll, hint and grid mode alike.

**`Esc` always leaves.** It goes back to typing in every mode, even a mode of your
own that forgot to bind it, and even with a broken config.

**`Mod` chords reach the app.** A `Mod` chord with no binding in the mode goes
through: `⌘C`, `⌘V`, `⌘Tab`, `⌘Space`, on Linux your i3 `$mod` bindings, and on
Windows chords such as `Win+Shift+S`. That
includes `Mod+Shift+M`: from mouse mode it reaches the app, so use `f` for hints.

**Everything else is swallowed.** Any other key or chord without a binding does
nothing, so nothing you press leaks into the app below. That includes `Ctrl`
chords. Modifier keys alone always reach the system, except on Windows: there the
ones that mean faster, slower or a letter are kept from the apps while a mode is on,
or a lone `Alt` would open their menu bar. A click or a chord still carries them.

**`Shift` and `Alt` fall through.** A key pressed with `Shift`, `Alt` or both does
what it does without them, unless that chord has its own binding (`Shift+o`,
`Shift+r`, `?`). The modifier stays held while it works: moves and scrolls go
faster or slower, clicks become Shift- or Alt-clicks, and `Shift+Return` is a
Shift-click that leaves the mode.

### Right-hand modifiers are letters

While any mode is on, holding a right-hand modifier presses the letter under it on
a home-row-mods keyboard:

| Hold | Acts as | Mouse mode | Scroll mode | Grid mode | Hint mode |
|---|---|---|---|---|---|
| Right `Shift` | `j` | move down | scroll down | bottom half | types `j` |
| Right `Alt` | `k` | move up | scroll up | top half | types `k` |
| Right `Ctrl` | `l` | move right | scroll right | right half | types `l` |

On a Corne with home-row mods, holding `J`, `K` or `L` sends those modifiers, so
this is what keeps holding `j` moving the cursor down. On an ordinary keyboard it
means the right `Shift` key moves down, right `Alt` (AltGr) moves up and right
`Ctrl` moves right. In Typing, they are plain modifiers.

`i3-mouse --keys`, or **Settings › Advanced › Key viewer**, shows what your
keyboard sends.

## Without a key

- The cheat sheet follows you from mode to mode and closes when you go back to
  typing. **Settings** can show it each time a mode starts.
- A real mouse or trackpad keeps working during a mode; the keys carry on from
  wherever it left the cursor.
- Linux: after five minutes without a key, the mode ends and i3-mouse lets go of
  the keyboard, so a screen locker can take it. Locking the screen also ends it.
- `idle_timeout` can end a mode after some seconds without a key. It is `0`, off,
  by default.
- **Pause i3-mouse** in the menu bar item or tray icon gives every key back to
  your apps, `Mod+M` included. It has no key.
- Apps added in **Settings › Apps** keep every key while they are in front,
  `Mod+M` included. The list is empty by default.
- Windows: locking the PC, sleep and the prompts that ask for permission end the
  mode. While a program that runs as administrator is in front, Windows hides the
  keyboard from i3-mouse and no key works. A padlock shows on the tray icon.
- macOS: while a password field has Secure Input on, macOS hides the keyboard from
  i3-mouse and no key works. A padlock shows on the menu bar icon.

## In i3-mouse's own windows

Settings, Help and Welcome are ordinary windows.

| macOS | Linux | Windows | Does |
|---|---|---|---|
| `⌘,` | `Ctrl+,` | `Ctrl+,` | Settings |
| `⌘?` | `F1` | `F1` | Help |
| `⌘W` | `Ctrl+W` | `Ctrl+W`, `Alt+F4` | Close the window |
| `⌘Q` | `Ctrl+Q` | | Quit i3-mouse |
| `⌘H`, `⌥⌘H` | | | Hide i3-mouse, hide the others |
| | `Ctrl+F` | `Ctrl+F` | Search, in the Help window |

On macOS the Edit menu has the usual `⌘Z`, `⇧⌘Z`, `⌘X`, `⌘C`, `⌘V`, `⌘A`.

## Changing the keys

**Settings › General** records new chords for mouse mode and hint mode. Every
other key lives in the config file: copy the built-in one with
`i3-mouse --print-config > ~/.config/i3-mouse/config` and edit it. Some commands
have no default key, for example:

```
bindsym $mod+g mode grid      # grid mode straight from typing
bindsym $mod+s mode scroll    # scroll mode straight from typing

mode "grid" {
    bindsym r grid reset      # back to the whole display in one key
    bindsym Shift+o screen prev
}
```

A second `mode "grid" {` block adds to the first, so these lines can go at the
end of your copy. Your file replaces the built-in one completely. On Linux, i3 can also own the shortcut:
`bindsym $mod+g exec --no-startup-id i3-mouse --mode grid`.

[Configuration](configuration.md) has the syntax, every command and every setting.
