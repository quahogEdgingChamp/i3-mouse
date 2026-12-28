<p align="center">
  <img src="docs/images/icon.png" width="128" height="128" alt="i3-mouse icon">
</p>

<h1 align="center">i3-mouse</h1>

<p align="center">
  Move the pointer, click, scroll and drag without leaving the keyboard: modes, <code>hjkl</code>
  and an i3-style config. For macOS, for Linux with X11 and for Windows.<br>
  Built for a 36-key Corne with home-row mods, and at home on any keyboard.
</p>

<p align="center">
  <img src="docs/images/settings-general-dark.png" width="720" alt="The Settings window">
</p>

## What it does

i3-mouse stays out of the way until you press its shortcut (`⌘M` on a Mac,
`Super+M` on Linux, `Win+M` on Windows). Then the keys drive the pointer, and a ring around the cursor
shows that they do. `Esc` gives the keyboard back.

- **Mouse mode.** Hold `h j k l` to glide; the pointer accelerates. Hold `F` for
  faster or `D` for precise. `Space` clicks, `.` right-clicks, `v` drags.
- **Hints.** `f` covers the screen with two-letter labels. Type one and the
  pointer jumps there.
- **Grid.** `g` splits the screen; `h j k l` keep a half until the pointer is on
  target.
- **Scrolling.** `y` and `n` scroll, or `s` turns `h j k l` into a scroll wheel.
- **A cheat sheet one key away.** `?` shows every key of the mode you are in.

And around it, what a real desktop app needs:

- a menu bar item (macOS) or tray icon (Linux, Windows) that shows what i3-mouse is doing;
- a Settings window for speeds, hints, colours, shortcuts and apps to leave alone;
- a Help window with a guide and your current key bindings;
- a Welcome window that checks your setup the first time;
- open at login, from Spotlight or your app launcher;
- lock screens, sleep and lost key-ups can't leave it stuck, and it never holds
  the keyboard when a screen locker or password prompt needs it.

Keys are physical keys, so the bindings stay put in any keyboard layout.

## Install

### macOS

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

### Linux

**An X11 session: i3, or any other X11 desktop.** Wayland is not supported: an X11
program can't read the keyboard or move the pointer there.

On **Fedora**, download `i3-mouse-<version>-1.fc<NN>.x86_64.rpm` from the
**Releases** page and install it with `sudo dnf install ./i3-mouse-*.rpm`; it is
built on the Fedora version in its name. Elsewhere, build it from source. The
development files it needs:

```sh
# Fedora
sudo dnf install gcc make xxd gtk4-devel libadwaita-devel libX11-devel libXtst-devel libXi-devel \
    libXrandr-devel libXext-devel libXfixes-devel libXrender-devel libxcb-devel cairo-devel pango-devel
# Debian, Ubuntu
sudo apt install build-essential xxd libgtk-4-dev libadwaita-1-dev libx11-dev libxtst-dev libxi-dev \
    libxrandr-dev libxext-dev libxfixes-dev libxrender-dev libxcb1-dev libxcb-screensaver0-dev \
    libcairo2-dev libpango1.0-dev
```

Then:

```sh
git clone <this repository> i3-mouse && cd i3-mouse
make test      # engine tests
make install   # into ~/.local: the program, its desktop entry and icons; no root needed
```

Open **i3-mouse** from your app launcher, or run `i3-mouse`. The welcome window
checks your desktop: the session, whether the shortcut is free, the compositor and
the tray. Press `Super+M`.

<p align="center">
  <img src="docs/images/linux/settings-general-dark.png" width="720" alt="The Settings window on Linux, built with GTK 4 and libadwaita">
</p>

- **The tray icon on i3:** i3bar only shows the old kind of tray icon. Run a bridge
  such as [snixembed](https://git.sr.ht/~steef/snixembed). KDE shows it as is;
  GNOME needs the AppIndicator extension.
- **Start at login on i3:** i3 doesn't start autostart entries by itself. Add
  `exec --no-startup-id i3-mouse` to your i3 config (Settings › General shows the
  line). Other desktops use **Open at login**.
- **A compositor** (picom on i3) makes the ring, hints and grid see-through.
  Without one they still work, cut to shape.
- `make rpm` builds a Fedora package, `make UI=0` a version without windows or tray
  icon (keys and the config file only).

### Windows

**Windows 10 (version 1903) or later, or Windows 11, 64-bit.**

1. Download `i3-mouse-<version>-x64.exe` from the **Releases** page and open it. It
   is one file and needs nothing else. The first time, Windows may say it protected
   your PC, because the program is not signed with a paid certificate: click **More
   info**, then **Run anyway**.
2. The welcome window opens. Click **Install** to keep it: that copies i3-mouse to
   your Programs folder (`%LOCALAPPDATA%\Programs`) and adds it to the Start menu, to
   Windows' list of installed apps, and as the `i3-mouse` command to new terminals. No
   administrator rights are needed. Or don't, and run the file from where it is.

Press `Win+M`. That chord minimised all windows before; `Win+D` still shows the
desktop, and **Settings › General** records another shortcut if you miss it.

<p align="center">
  <img src="docs/images/windows/settings-general-dark.png" width="720" alt="The Settings window on Windows">
</p>

- **Programs that run as administrator** (Task Manager, some installers) keep their
  keys: Windows hides them from programs with fewer rights. The tray icon shows a
  padlock while one is in front. To use i3-mouse there too, choose **Restart as
  administrator** in Settings › General while it is, or in Help › Troubleshooting.
- **Each display's scale counts:** speeds and hints feel the same on a 150 % laptop
  and the 100 % monitor next to it.
- To remove it: Windows' Settings › Apps, or `i3-mouse --uninstall`. Your config stays.

<details>
<summary>Build from source instead</summary>

Needs a MinGW-w64 GCC with make, sh and xxd. [w64devkit](https://github.com/skeeto/w64devkit)
has all of it in one folder that needs no installation: unpack it and start
`w64devkit.exe`. MSYS2 works too, with its `gcc`, `make` and `xxd` packages.

```sh
git clone <this repository> i3-mouse && cd i3-mouse
make test      # engine tests
make install   # builds it, installs it as above and opens it
```
</details>

### Updating

i3-mouse looks for a newer release a minute after it starts and then once a day
(**Settings › About** turns that off, or checks now). When there is one, the menu
bar or tray menu offers **Update to X.Y.Z…**: one click installs it and restarts
i3-mouse. `i3-mouse --update` does the same from a terminal or a key binding.

- **macOS:** it downloads the disk image, checks that the new app is signed with
  the same certificate as the one you have, puts it in place of the old one and
  opens it. The Accessibility permission stays. A copy you build yourself is signed
  with your own certificate, so it takes only updates signed with that one too.
- **Linux, the Fedora package:** it downloads the new package, checks its
  signature, and installs it with `dnf`, which asks for your password. Without a
  password prompt (a bare i3 has one only if you run a polkit agent, such as
  `lxpolkit`), Settings › About shows the command to run in a terminal instead.
- **Linux, built from a git clone:** it runs `git pull` and `make install` in the
  folder it was built from, and leaves the folder alone if it has changes that
  aren't committed.

- **Windows:** it downloads the new program, checks its signature, puts it in place
  of the old one and starts it. Opening a newer download while an older i3-mouse
  runs offers the same.

Versions before 0.3.1 have no Update button: install 0.3.1 by hand once.

## Quick start

| Keys | Does |
|---|---|
| `⌘M` / `Super+M` / `Win+M` | mouse mode on or off |
| `h` `j` `k` `l` | move; hold to accelerate |
| hold `F` / hold `D` | faster / slower |
| `Space`, `.`, `,` | left, right, middle click |
| `Enter` | click and go back to typing |
| `v` | hold the button down to drag |
| `y` / `n` | scroll up / down |
| `f`, `⌘⇧M` / `Super+Shift+M` / `Win+Shift+M` | hints: type a label to jump |
| `g` | grid: halve the screen with `h j k l` |
| `?` | every key of the current mode |
| `Esc` | back to typing |

`⌘`, `Super` and `Win` chords still reach the app and the window manager while a mode
is on, so `⌘C`, `⌘Tab` and your i3 `$mod` bindings keep working, even mid-drag.

Every key of every mode, including the ones the cheat sheet leaves out, is in
[docs/keybindings.md](docs/keybindings.md).

<p align="center">
  <img src="docs/images/cheatsheet-normal-dark.png" width="480" alt="The cheat sheet shown by the ? key">
</p>

### From an i3 binding or a script

On Linux and Windows the running copy also takes commands, so i3, or on Windows
another hotkey tool, can own the shortcut:

```
bindsym $mod+m exec --no-startup-id i3-mouse --mode normal
```

A shortcut that i3 owns takes the focus from the window in front for a moment, and
Firefox then closes its popups. i3-mouse's own shortcut leaves them open.

`i3-mouse --mode NAME`, `--show settings|help|cheatsheet`, `--pause`, `--resume`
and `--quit` all go to the copy that runs.

## Make it yours

Open **Settings** from the menu bar item or the tray icon, or open i3-mouse again
from Spotlight, your app launcher or the Start menu.

<p align="center">
  <img src="docs/images/settings-appearance-light.png" width="720" alt="Appearance settings with a live preview">
</p>

Everything you change there is written to `~/.config/i3-mouse/config` (on Windows
`%USERPROFILE%\.config\i3-mouse\config`), a plain text file in i3 syntax that keeps
your comments. Edit it by hand for anything the window doesn't cover, such as new
bindings or your own modes; i3-mouse reloads it when you save.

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

On a Corne with home-row mods, `J K L` are Shift, Option (Alt) and Control when
held, so holding `j` would send Shift. While a mode is on, i3-mouse treats a held
right-hand modifier as the letter under it (`modtap RShift j`), so holding `j`
still moves down. Check yours in **Settings › Advanced › Key viewer** (or
`i3-mouse --keys` in a terminal): holding `J` should show *Right Shift*. Holding
NAV and using the arrows always works too.

## Troubleshooting

On macOS:

- **The shortcut does nothing.** Check the menu bar item. A `!` means the
  Accessibility permission is off. If it is on but not working, use **Settings ›
  Advanced › Reset Permission** and turn it on again.
- **A padlock in the menu bar.** A password field has turned on Secure Input,
  which hides the keyboard from every app like this one. The menu names the app.
  It ends when the field loses focus.

On Linux:

- **The shortcut does nothing.** Another program, usually an i3 `bindsym`, already
  uses it. **Settings › General** says so: record another shortcut, or bind it in
  i3 as above.
- **It closes a popup in Firefox.** An i3 `bindsym` does that, whatever it runs: let
  i3-mouse have the shortcut. Where GTK is older than 3.24.49, as on Debian 12,
  Firefox also needs `MOZ_USE_XINPUT2=1` in its environment.
- **A menu doesn't open in mouse mode.** Menus of GTK apps want the keyboard for
  themselves. Click with `Enter`, which lets go of it.
- **"This is a Wayland session."** Log in to an X11 session such as i3.
- **No tray icon.** See the tray notes under Install; the shortcut works without it.
- **A padlock on the tray icon.** A screen locker or password prompt holds the
  keyboard. i3-mouse leaves its modes when the screen locks, and after five
  minutes without a key, so a locker can always take the keyboard.

On Windows:

- **The shortcut does nothing.** Another program with a keyboard hook, usually a
  hotkey tool, may take it first: record another shortcut in **Settings › General**.
- **It stops in some windows, and the tray icon shows a padlock.** The program in
  front runs as administrator; see Install › Windows.
- **No tray icon.** Look behind the `^` arrow next to the clock and drag it out.

Everywhere:

- **A game or remote desktop needs every key.** Add it in **Settings › Apps**.
- **Anything else.** **Settings › Advanced › Copy Diagnostics**, `i3-mouse --doctor`
  in a terminal, or the log: `~/Library/Logs/i3-mouse.log` on macOS,
  `~/.local/state/i3-mouse/i3-mouse.log` on Linux,
  `%LOCALAPPDATA%\i3-mouse\i3-mouse.log` on Windows.

**Help** in the menu bar item or tray icon has the long version of all of this.

## Documentation

- [Keys](docs/keybindings.md): every default key in every mode, hidden ones included
- [Configuration](docs/configuration.md): syntax, every setting and command, examples
- [Development](docs/development.md): layout, building, testing, packaging, releasing
- [Changelog](CHANGELOG.md)

## Status

macOS, Linux (X11) and Windows are all finished for daily use. The core is portable
C with one backend per OS.

Ideas borrowed from [warpd](https://github.com/rvaiya/warpd) (normal, hint and grid
modes), [keynav](https://github.com/jordansissel/keynav) (bisecting the screen) and
Vimium (`f` for hints).

## License

Released under the [MIT License](LICENSE).
