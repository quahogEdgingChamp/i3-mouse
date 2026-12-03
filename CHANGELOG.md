# Changelog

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
