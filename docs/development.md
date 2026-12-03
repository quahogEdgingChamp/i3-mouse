# Development

## Layout

```
src/keys.c          physical key ids and their names
src/config.c        the i3-style parser, and config_get/config_edit for the Settings window
src/engine.c        modes, bindings, motion, hints, grid; portable C, no OS calls
src/platform.h      what a backend implements, and what it calls back
src/main.c          command line
src/macos/macos.m   macOS backend: event tap, synthetic mouse events, overlay windows,
                    permission and Secure Input watching, sleep/wake handling
src/macos/app.h     what the backend offers the Swift UI, and what the UI implements
src/macos/ui/       Swift: menu bar item, Settings, Help, Welcome, cheat sheet, model
src/x11/x11.c       X11 backend (compile-checked, not yet run)
tests/              engine and config tests against a fake platform
packaging/macos/    Info.plist, the icon renderer
scripts/            signing identity, release upload
```

The engine never calls the OS. A backend reads keys, passes them to
`input_key`, ticks the engine about 120 times a second while a mode is on, and
does what the engine asks: move the pointer, press buttons, scroll, draw the
overlay. Adding an OS means writing one file against `platform.h`.

On macOS the Swift UI sits on top of the backend. It changes settings only by
editing the config file (`config_edit` keeps comments and alignment), checking
the result parses, writing it, and asking the engine to reload. The file stays
the single source of truth.

## Building

Needs the Xcode Command Line Tools (`xcode-select --install`), not Xcode.

```sh
make            # build/i3-mouse
make test       # engine tests, with AddressSanitizer and UBSan
make app        # build/i3-mouse.app, signed
make install    # into /Applications, then open it
make dmg        # build/i3-mouse-VERSION.dmg
make shots      # render every window into build/shots, and the README images
```

Two things about the toolchain:

- **No `@State` in SwiftUI.** In the macOS 27 SDK it is a macro whose plugin
  only ships with Xcode, so it does not compile with the Command Line Tools.
  Keep view state in `@Observable` classes and use `@Bindable`. `@Environment`,
  `@AppStorage`, `@FocusState` and `@Binding` work.
- **No Icon Composer.** `actool` is Xcode-only, so the icon is drawn in code
  (`drawAppIcon` in `Brand.swift`) and turned into `AppIcon.icns` with
  `iconutil`. Its body follows Apple's 824/1024 grid, so macOS 26 and later show
  it without the grey frame they give non-conforming icons.

## Signing and the Accessibility permission

macOS ties the Accessibility permission to the app's code signature. An ad hoc
signature changes with every build, so each rebuild would lose the permission.
`scripts/signing-identity.sh` creates, once, a self-signed code-signing
certificate in its own keychain (`~/Library/Keychains/i3-mouse-signing.keychain-db`,
no password, no prompts) and the Makefile signs with it. The designated
requirement stays `identifier "local.i3mouse" and certificate leaf = H"…"`, so the
permission survives rebuilds. Check with:

```sh
codesign -d -r- build/i3-mouse.app
```

`make app SIGN=-` signs ad hoc instead. Deleting that keychain means the next
build gets a new certificate, and the permission has to be granted once more.

## Testing

- `make test` runs the engine and config tests (about 160 checks).
- `i3-mouse --selftest` drives the real pointer through every mode on this Mac
  and checks where it lands (needs the permission; run it through the app with
  `open -W /Applications/i3-mouse.app --args --selftest`).
- `i3-mouse --render-ui DIR` draws every window into PNG files, light and dark,
  for checking a layout without clicking through the app.
- `i3-mouse --doctor` prints the permission, Secure Input, config and display
  state.

## Releasing

1. Bump `I3M_VERSION` in `src/version.h` and add a section to `CHANGELOG.md`.
2. `make release` builds the DMG, tags `vVERSION`, and uploads the DMG as a
   release on the `origin` remote (Forgejo or Gitea API), with the changelog
   section as notes. Credentials come from git's credential helper.

## Robustness notes

These come from bugs other keyboard-driven pointer tools have hit; see
`research-notes.md` for sources.

- An active event tap left behind after the Accessibility permission is revoked
  can stall all input. The backend listens for `com.apple.tcc.access.changed`,
  also polls once a second, and removes the tap at once.
- A key-up can get lost (Secure Input, the lock screen, sleep). While a mode is
  on, held keys are compared with the hardware state ten times a second
  (`engine_sync_keys`), so the pointer can't keep gliding.
- The tap is re-enabled on both tap-disabled events, after wake (at once and
  again 3 s later) and after unlocking; modes end before sleep and lock.
- Secure Event Input hides every key from the tap. It is polled once a second;
  the menu bar shows a padlock and names the app that holds it.
