<p align="center">
  <img src="docs/images/icon.png" width="128" height="128" alt="i3-mouse icon">
</p>

<h1 align="center">i3-mouse</h1>

<p align="center">
  Move the pointer, click, scroll and drag without leaving the keyboard: modes, <code>hjkl</code>
  and an i3-style config.<br>
  Built for a 36-key Corne with home-row mods, and at home on any keyboard.
</p>

<p align="center">
  <img src="docs/images/settings-general-dark.png" width="720" alt="The Settings window">
</p>

## What it does

i3-mouse stays out of the way until you press its shortcut (`⌘M`). Then the keys
drive the pointer, and a ring around the cursor shows that they do. `Esc` gives
the keyboard back.

- **Mouse mode.** Hold `h j k l` to glide; the pointer accelerates. Hold `F` for
  faster or `D` for precise. `Space` clicks, `.` right-clicks, `v` drags.
- **Hints.** `f` covers the screen with two-letter labels. Type one and the
  pointer jumps there.
- **Grid.** `g` splits the screen; `h j k l` keep a half until the pointer is on
  target.
- **Scrolling.** `y` and `n` scroll, or `s` turns `h j k l` into a scroll wheel.
- **A cheat sheet one key away.** `?` shows every key of the mode you are in.

And around it, what a real Mac app needs:

- a menu bar item that shows what i3-mouse is doing;
- a Settings window for speeds, hints, colours, shortcuts and apps to leave alone;
- a Help window with a guide and your current key bindings;
- open at login, from Spotlight, from the menu bar;
- the permission survives updates, Secure Input is detected and explained, and
  sleep, lock screen and lost key-ups can't leave it stuck.

Keys are physical keys, so the bindings stay put in any keyboard layout.

## Install

**macOS 14 or later, Apple silicon.**

1. Download `i3-mouse-<version>.dmg` from this repository's **Releases** page,
   open it, and drag **i3-mouse** to **Applications**.
2. Open i3-mouse from Spotlight. The first time, macOS may say it can't verify the
   developer, because the app is not notarized by Apple. Open **System Settings ›
   Privacy & Security**, scroll down, and click **Open Anyway**. (Or, in Terminal:
   `xattr -dr com.apple.quarantine /Applications/i3-mouse.app`.)
3. The welcome window asks for the **Accessibility** permission, which lets
   i3-mouse read keys and move the pointer. Turn on i3-mouse in **System Settings ›
   Privacy & Security › Accessibility** (called *Device Control and Data Access* on
   macOS 27). The window notices by itself.

That's it: press `⌘M`.

<details>
<summary>Build from source instead</summary>

Needs the Xcode Command Line Tools (`xcode-select --install`), not Xcode.

```sh
git clone <this repository> i3-mouse && cd i3-mouse
make test      # engine tests
make install   # builds, signs, copies to /Applications and opens it
```

The first build creates a local signing certificate so that later builds keep
the Accessibility permission. See [docs/development.md](docs/development.md).
</details>

## Quick start

| Keys | Does |
|---|---|
| `⌘M` | mouse mode on or off |
| `h` `j` `k` `l` | move; hold to accelerate |
| hold `F` / hold `D` | faster / slower |
| `Space`, `.`, `,` | left, right, middle click |
| `Enter` | click and go back to typing |
| `v` | hold the button down to drag |
| `y` / `n` | scroll up / down |
| `f` or `⌘⇧M` | hints: type a label to jump |
| `g` | grid: halve the screen with `h j k l` |
| `?` | every key of the current mode |
| `Esc` | back to typing |

`⌘` chords still reach the app while a mode is on, so `⌘C` and `⌘Tab` keep
working, even mid-drag.

<p align="center">
  <img src="docs/images/cheatsheet-normal-dark.png" width="480" alt="The cheat sheet shown by the ? key">
</p>

## Make it yours

Open **Settings** from the menu bar item (or open i3-mouse again from Spotlight).

<p align="center">
  <img src="docs/images/settings-appearance-light.png" width="720" alt="Appearance settings with a live preview">
</p>

Everything you change there is written to `~/.config/i3-mouse/config`, a plain
text file in i3 syntax that keeps your comments. Edit it by hand for anything the
window doesn't cover, such as new bindings or your own modes; i3-mouse reloads it
when you save.

```
set $toggle $mod+m
speed      300
hint_click yes

mode "normal" {
    bindsym h move left
    bindsym Return click left, mode default
}
```

The full reference is in [docs/configuration.md](docs/configuration.md).

### Home-row mods

On a Corne with home-row mods, `J K L` are Shift, Option and Control when held,
so holding `j` would send Shift. While a mode is on, i3-mouse treats a held
right-hand modifier as the letter under it (`modtap RShift j`), so holding `j`
still moves down. Check yours in **Settings › Advanced › Key viewer**: holding `J`
should show *Right ⇧*. Holding NAV and using the arrows always works too.

## Troubleshooting

- **The shortcut does nothing.** Check the menu bar item. A `!` means the
  Accessibility permission is off. If it is on but not working, use **Settings ›
  Advanced › Reset Permission** and turn it on again.
- **A padlock in the menu bar.** A password field has turned on Secure Input,
  which hides the keyboard from every app like this one. The menu names the app.
  It ends when the field loses focus.
- **A game or remote desktop needs every key.** Add it in **Settings › Apps**.
- **Anything else.** **Settings › Advanced › Copy Diagnostics**, the log at
  `~/Library/Logs/i3-mouse.log`, or `i3-mouse --doctor` in Terminal.

**Help** in the menu bar item has the long version of all of this.

## Documentation

- [Configuration](docs/configuration.md): syntax, every setting and command, examples
- [Development](docs/development.md): layout, building, signing, testing, releasing
- [Changelog](CHANGELOG.md)

## Status

macOS is the focus and is finished for daily use. The core is portable C with one
small backend per OS: an X11 backend for i3 is written but has not run on a real
X server yet, and Windows is planned.

Ideas borrowed from [warpd](https://github.com/rvaiya/warpd) (normal, hint and grid
modes), [keynav](https://github.com/jordansissel/keynav) (bisecting the screen) and
Vimium (`f` for hints).

## License

Released under the [MIT License](LICENSE).
