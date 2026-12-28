# Changelog

## [Unreleased]

### Fixed
- **Popups stay open on Linux.** `Super+M` closed whatever was open in Firefox: the
  popup of an extension such as Bitwarden, the extensions panel, the menu of a web
  page. Now the window in front doesn't notice when a mode starts, ends, or lets go
  of the keyboard for `Super`.
- On Linux a click holds the button for 40 ms. With no time at all between press and
  release, the first extension popup after Firefox started didn't take any keys.
- On Linux a shortcut that another program gives up works again by itself, as soon
  as another window gets the focus.

## [0.4.0] - 2026-12-25

i3-mouse comes to Windows: the same app for Windows 10 and 11, in one file that
needs no installation and no administrator rights.

### Added
- **Windows app.** The engine, config and keys of the other two systems, on a
  Windows backend: modes, hints, grid, scrolling, drags and the cheat sheet, drawn
  see-through; every display with its own scale. Home-row mods work as elsewhere,
  and a lone Alt or Win pressed for i3-mouse opens no menu.
- **Tray icon, Settings, Help and Welcome windows** like those on macOS and Linux,
  light and dark, usable from the keyboard and with a screen reader.
- **Install button** in the welcome window and Settings: puts i3-mouse in your
  Programs folder, the Start menu, Windows' list of apps, and new terminals as the
  `i3-mouse` command. `--install` and `--uninstall` do the same.
- **Commands to the running copy** as on Linux: `--mode`, `--show`, `--pause`,
  `--resume`, `--quit`, `--update`; and `--doctor`.
- **Programs that run as administrator** keep their keys on Windows. The tray icon
  and Settings say so, and offer to restart i3-mouse as administrator.
- The Update button on Windows, with the same release signature as on Linux.

### Fixed
- A config saved with a byte order mark or as UTF-16 loads, and changing a setting
  keeps Windows line ends, on every system.

## [0.3.1] - 2026-12-15

An Update button on both systems, so this is the last version to install by
hand; and scrolling that works in kitty on Linux.

### Added
- **Update button.** A minute after it starts and once a day, i3-mouse looks for
  a newer release; the menu bar or tray menu then offers **Update to X.Y.Z…**,
  and one click installs it and restarts. **Settings › About** shows what the
  last check found, checks now and turns the daily check off;
  `i3-mouse --update` does the same from a terminal. On macOS the new app must
  be signed with the same certificate as the old one; on Linux the Fedora
  package must carry the release signature, and a copy built from a git clone
  is pulled and built again.

### Fixed
- **Scrolling works in kitty on Linux.** kitty 0.46 to 0.49 ignores the wheel
  buttons that XTest sends whenever a mouse with smooth scrolling is plugged in,
  which is nearly always. Each wheel click now goes out through the scroll axis
  of a real mouse, the way that mouse's own wheel does, so every app takes it:
  checked in kitty, alacritty, konsole, urxvt and GTK 3 and 4 apps.
  `i3-mouse --doctor` says which way scrolling goes out.
- **A tap of a scroll key always scrolls**, by one click at least. A tap right
  after scrolling the other way, or right after moving the pointer, sometimes
  did nothing on Linux.

## [0.3.0] - 2026-12-05

i3-mouse comes to Linux: the same app for i3 and any other X11 desktop, with a
tray icon, Settings, Help and a welcome window. The macOS app is unchanged.

### Added
- **Linux (X11) app.** The engine, config and keys of the macOS app, on an X11
  backend: modes, hints, grid, scrolling and the cheat sheet, drawn see-through
  with a compositor and cut to shape without one; several monitors; HiDPI from
  `Xft.dpi`.
- **Tray icon** with the same states and menu as the macOS menu bar item, for
  i3bar (through snixembed), KDE, GNOME (AppIndicator) and other trays.
- **Settings, Help and Welcome windows** in GTK 4 and libadwaita, light and dark,
  with the teal accent. Welcome checks the desktop: the X11 session, whether
  another program (usually an i3 binding) already uses the shortcut, the
  compositor and the tray.
- **Commands to the running copy:** `i3-mouse --mode NAME`, `--show WHAT`,
  `--pause`, `--resume`, `--quit`, so an i3 `bindsym` can start a mode.
- **Screen lockers always get the keyboard:** modes end when logind locks or
  suspends, when the X screen saver starts, when a locker's window appears, and
  after five minutes without a key.
- `i3-mouse --doctor` on Linux; `make install` into `~/.local`, `make rpm`,
  `make dist`; `make UI=0` builds it without windows.
- **Downloads for Linux:** a Fedora 44 package (x86_64) and the source tarball
  come with the release, here and on GitHub.

### Fixed
- The core did not compile on Linux (glibc hides `strtok_r` and `M_SQRT1_2` under
  `-std=c11`).
- A `set $var` value too long to keep is now a config error instead of being cut
  short without a word.

## [0.2.1] - 2026-12-03

Fixes from a full review of 0.2.0, and from testing every control of the
installed app.

### Fixed
- A key whose release i3-mouse missed (an excluded app taking focus mid-press,
  a timed-out key tap, the permission switched off and on) could later look held
  in other apps. Every new key press now starts clean, and keys are re-read
  whenever i3-mouse could not see them.
- Upper-case hint characters were accepted but made hint mode unusable; they are
  now read as lower case.
- The shortcut recorder and the key viewer stop as soon as you switch to another
  app or window. A mode shortcut must use ⌘ or ⌃ (or be an F key), may not be a
  macOS shortcut such as ⌘Q, ⌘Tab or ⌃Space, and may not be the other mode's.
- Saving from Settings keeps a symlinked config (dotfiles) a symlink, keeps the
  file's permissions, and never rewrites a file that is not UTF-8.
- Edits from editors that save in place (nano, Sublime Text, `>>`) now reload
  the config too.
- `idle_timeout` no longer ends a mode while a key is held.
- Restore Defaults is no longer undone by the hint characters field; Appearance's
  Restore Defaults covers the ring size.
- The sidebars of Settings and Help work with VoiceOver and keyboard navigation.
- Help, Welcome and menu text corrected where it did not match the app.

## [0.2.0] - 2026-12-03

The macOS version becomes a real app: open it from Spotlight, set it up in a
Settings window, look things up in Help.

### Added
- **Menu bar item** that shows what i3-mouse is doing: ready, a mode is on,
  paused, Secure Input (with the app that holds it), or missing permission.
  Its menu turns modes on, pauses, and opens Settings, Help and the cheat sheet.
- **Settings window**: activation shortcuts (recorded from the keyboard),
  movement and scrolling speeds, hint characters and sizes, colours of the ring,
  hints and grid with a live preview, apps where i3-mouse stays off, a key viewer
  for home-row-mod keyboards, open at login. Changes are written into the config
  file, keeping its comments.
- **Help window**: getting started, every mode, the full cheat sheet of your
  current bindings, the config reference and troubleshooting.
- **Cheat sheet overlay**: press `?` in any mode to see its keys.
- **Welcome window** that walks through the Accessibility permission and the
  first keys.
- New settings: `hint_click` (click where a hint lands), `idle_timeout` (leave a
  mode after a quiet spell), `exclude_app` (apps that keep every key).
- New command: `help`.
- App icon, a signed app bundle in /Applications, a DMG, `make release`.
- `i3-mouse --doctor` prints what the app sees; `--uninstall` removes the login
  item and the permission entry.

### Changed
- The permission now survives updates: builds are signed with a stable local
  identity instead of an ad hoc signature.
- Open at login uses macOS Login Items instead of a LaunchAgent. Installing
  0.2.0 removes the old LaunchAgent and `~/Applications/I3Mouse.app`.
- A config file with an error no longer stops i3-mouse: it runs on the built-in
  settings and shows the error in the menu. Saving the file reloads it.
- The default config names the activation chords `$toggle` and `$hints`, so the
  Settings window can change them.

### Fixed
- Revoking the Accessibility permission while i3-mouse runs no longer risks
  stalling all input: the key tap is removed at once.
- A key-up lost to Secure Input, the lock screen or sleep no longer leaves the
  pointer gliding: held keys are checked against the hardware.
- The key tap is revived after sleep, wake and unlocking the screen; modes are
  left before the Mac sleeps or locks.
- Only one copy runs; opening it again shows Settings.

## [0.1.0] - 2026-12-02

First version: portable C core with an i3-style config, normal, hint, grid and
scroll modes, home-row-mod aliases, a macOS backend with a LaunchAgent, and an
X11 backend that is compile-checked only.
