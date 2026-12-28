# Development

## Layout

```
src/keys.c          physical key ids and their names
src/config.c        the i3-style parser, and config_get/config_edit for the Settings window
src/engine.c        modes, bindings, motion, hints, grid; portable C, no OS calls
src/update.c        version numbers and GitHub release documents, for the updaters
src/platform.h      what a backend implements, and what it calls back
src/main.c          command line
src/macos/macos.m   macOS backend: event tap, synthetic mouse events, overlay windows,
                    permission and Secure Input watching, sleep/wake handling
src/macos/app.h     what the backend offers the Swift UI, and what the UI implements
src/macos/ui/       Swift: menu bar item, Settings, Help, Welcome, cheat sheet, model,
                    the updater (Updater.swift)
src/linux/          Linux backend and app (X11):
  app.h             what the backend offers the UI, and what the UI implements
  x11.c             the X connection on the GLib main loop, pointer, log, problems
  keyboard.c        grabs on the focused window, conflicts, pause, excluded apps,
                    key capture, idle limit
  wheel.c           wheel clicks, through a real pointer's scroll axes
  overlay.c         ring, hints, grid and cheat sheet windows
  session.c         sleep, lock screen, screen savers and lockers
  doctor.c          i3-mouse --doctor
  describe.c        keys and bindings in words ("Super+Shift+M", "Move left")
  draw.c            every drawing, with cairo: shared by the overlay and Settings
  ui_headless.c     the app without GTK (make UI=0)
  ui/               GTK 4 + libadwaita: app, tray icon, model, config store,
                    widgets, Settings, Help, Welcome, --render-ui, the updater
                    (updater.c)
src/windows/        Windows backend and app (Win32, GDI+):
  app.h             what the backend offers the UI, and what the UI implements
  sdk.h             windows.h without the macros that clash with keys.h
  win.c             the engine's thread, displays, pointer, wheel, sleep and lock, log
  keyboard.c        the keyboard hook, which modifiers the apps see, excluded apps
  overlay.c         layered windows: ring, hints, grid, cheat sheet
  draw.c            every drawing, with GDI+: shared by the overlay and Settings
  doctor.c          i3-mouse --doctor
  ui/               view.c and parts.c, the drawn windows and what a page is made of;
                    access.c, what screen readers see of them; model, config store,
                    Settings, Help, Welcome, tray, updater, install.c, --render-ui
tests/              engine, config and naming tests; draw_shots.c renders every
                    drawing to PNG; ui_fake_backend.c runs the Linux UI without X11;
                    test_grabs.c and test_input.c send real keys to i3-mouse, on
                    Linux and on Windows
packaging/macos/    Info.plist, the icon renderer
packaging/linux/    desktop file, AppStream metadata, icon renderer, RPM spec
packaging/windows/  resources, manifest, icon renderer
scripts/            signing identity, release upload, x11-sandbox.sh
```

The engine never calls the OS. A backend reads keys, passes them to
`input_key`, ticks the engine about 120 times a second while a mode is on, and
does what the engine asks: move the pointer, press buttons, scroll, draw the
overlay. Adding an OS means writing a backend against `platform.h`.

On every system the user interface sits on top of the backend (Swift on macOS,
C with GTK 4 and libadwaita on Linux, C with Win32 on Windows, mirroring each
other). Windows also builds `src/linux/describe.c`, keys and bindings in words. It
changes settings only by editing the config file (`config_edit` keeps comments
and alignment), checking the result parses, writing it, and asking the engine to
reload. The file stays the single source of truth.

## Building on macOS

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

## Signing and the Accessibility permission (macOS)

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

## Testing on macOS

- `make test` runs the engine and config tests (about 170 checks).
- `i3-mouse --selftest` drives the real pointer through every mode on this Mac
  and checks where it lands (needs the permission; run it through the app with
  `open -W /Applications/i3-mouse.app --args --selftest`).
- `i3-mouse --render-ui DIR` draws every window into PNG files, light and dark,
  for checking a layout without clicking through the app.
- `i3-mouse --doctor` prints the permission, Secure Input, config and display
  state.

## Building on Linux

Needs gcc, make, xxd, and the development files of GTK 4, libadwaita, X11 (Xlib,
XTest, XInput, RandR, Xext, XFixes, XRender), XCB with its screensaver part,
cairo and pango; `make` names whatever is missing, with the Fedora and Debian
package names. The README lists them.

```sh
make            # build/i3-mouse, with the tray icon and windows
make UI=0       # the same without GTK: keys, overlay and config file only
make test       # engine and naming tests, with AddressSanitizer and UBSan
                # (SANITIZE= without the sanitizer runtimes)
make test-input # real keys, in the sandbox: see below
make install    # into PREFIX (~/.local), with the desktop file, metadata and icons
make uninstall  # also removes the login entry; the config stays
make shots      # render every window in the sandbox into build/shots; README images to docs/images/linux
make dist       # build/i3-mouse-VERSION.tar.gz
make rpm        # a Fedora RPM from that tarball
```

GTK's own headers are included as system headers (`-isystem`), so the build stays
warning-free under `-Wpedantic`.

## Testing on Linux without touching your desktop

i3-mouse grabs the keyboard, moves the pointer and adds a tray icon, so test it in
a private desktop:

```sh
scripts/x11-sandbox.sh -d :91 -c -t -- ./build/i3-mouse --selftest
```

The script starts Xvfb with i3 and its bar (`-c` adds picom, `-t` snixembed for a
tray) on a D-Bus session of its own that starts no desktop services, with a private
home and XDG config, state, data, cache and runtime folders, then runs the command
and removes it all, however it ends. Take screenshots inside with
`import -window root shot.png`. It refuses a display number already in use.

- `make test-input` presses real keys and checks what the windows there make of it:
  that the focused one never thinks it lost the focus and gets no key of a mode, that
  modes and shortcuts go on wherever the focus moves, that a screen locker gets the
  keyboard, and that a click is one a program can work with.
- `--selftest` drives the pointer through every mode and checks where it lands.
- `--render-ui DIR` draws every window, light and dark, into PNG files.
- `tests/ui_fake_backend.c` runs the GTK interface on a stand-in backend whose
  state (a problem, a busy keyboard, a taken shortcut, fake keys) can be changed
  while it runs; its header says how to build and drive it.
- `tests/draw_shots.c` renders every drawing (ring, hints, grid, cheat sheet,
  icon, tray glyphs) to PNG files.
- `--doctor` prints what the backend sees, also while another copy runs.

## Building on Windows

Needs a MinGW-w64 GCC with GNU make, sh and xxd. w64devkit has them all in one
folder: unpack it, start `w64devkit.exe` and `cd` here. Every library comes with
Windows. `.gitattributes` keeps LF line ends, which make and the embedded
`config/default.conf` need, whatever Git is set to.

```sh
make               # build/i3-mouse.exe
make test          # engine and naming tests; undefined behaviour traps
make test-input    # real keys, see below
make shots         # render every window into build/shots; README images to docs/images/windows
make install       # as the Install button does, then opens it
make uninstall
make exe           # build/i3-mouse-VERSION-x64.exe, stripped, and its .sig
```

The program has no console window; `app_console` attaches it to the terminal it was
started from. A terminal doesn't wait for such a program, so installing adds
`bin\i3-mouse.cmd`, for which it does.

## Testing on Windows

- `make test-input` starts i3-mouse with a config of its own and sends it real keys:
  what reaches a window, where the pointer goes, what stays held. It takes the
  desktop for some ten seconds, waits until nobody uses the PC, types only while
  its own window is in front and clicks only inside it. There is no private desktop
  to run it in: `SendInput` works only on the one you see.
- `--selftest` moves the pointer through every mode; `--render-ui DIR` draws every
  window into PNG files, without opening one; `--doctor` prints what the backend sees.
- `XDG_CONFIG_HOME` pointing at an empty folder gives a copy its own config and
  preferences. Only one copy runs at a time.
- The windows are drawn, so UI tests go through their accessible objects
  (`AccessibleObjectFromWindow`): the parts have names, values and actions.

## Testing the updaters

All read the release named in `src/version.h`. `I3M_UPDATE_URL` replaces it
(and then allows plain http), so a test serves its own:

```sh
python3 -m http.server --bind 127.0.0.1 8765    # in a folder with latest.json and the files it names
I3M_UPDATE_URL=http://127.0.0.1:8765/latest.json ./build/i3-mouse      # Linux, in the sandbox
open --env I3M_UPDATE_URL=http://127.0.0.1:8765/latest.json /Applications/i3-mouse.app   # macOS
i3-mouse --update                                # check now, install if newer
```

`latest.json` needs `tag_name` (`v0.3.99`), `html_url` and `assets` with `name`
and `browser_download_url`. On macOS the disk image must hold an app signed with
the same certificate as the running one: an ad hoc build (`SIGN=-`) can never
update, by design. On Linux `I3M_UPDATE_METHOD` (`source`, `package` or `hand`)
overrides how the copy counts as installed; the package path runs `pkexec`, so
put a stand-in `pkexec` first in `PATH` that only records its arguments and
exits with 127 (no agent), 126 (dismissed), 1 (dnf failed) or 0. A copy built
from a clone runs `make install` there: give it a scratch `PREFIX` in its
environment, and start it inside the sandbox, so the `--quit` that `make install`
sends reaches it and not a copy on the real desktop. On Windows, build the running
copy with `CFLAGS='-O2 -DRELEASE_KEY="\"ssh-ed25519 AAAA…\""'`, the public half of a
key made for the test, and sign the download with the other half.

## Releasing

1. Bump `I3M_VERSION` in `src/version.h`, add a section to `CHANGELOG.md` and a
   `<release>` to `packaging/linux/local.i3mouse.metainfo.xml`.
2. Commit and push. On Linux, from that commit, `make rpm` builds the Fedora
   package (its `%check` runs the tests and validates the desktop and metainfo
   files) and signs it with `~/.ssh/i3-mouse-release` into `.rpm.sig`: the Linux
   updater installs only a package with a good signature by that key (its public
   half is in `src/linux/ui/updater.c`; keep the private one backed up, since a
   new key means one release that people install by hand). Copy the `.rpm` and
   its `.sig` into `build/` on the Mac. A clean build in a container needs no
   packages on the host, but has no key: run `make sign` on the host afterwards.
   Run it in a fresh clone, since `make rpm` packages the commit, not the
   working tree:

   ```sh
   podman run --rm -v "$PWD:/src:Z" -w /src registry.fedoraproject.org/fedora:NN sh -c \
       'dnf -y install git make rpm-build $(sed -n "s/^BuildRequires: *//p" packaging/linux/i3-mouse.spec.in) && make rpm'
   ```

   On Windows, from the same commit, `make exe` builds
   `build/i3-mouse-VERSION-x64.exe` and signs it with the same key. Copy both files
   into `build/` on the Mac too.
3. On the Mac, `make release` builds the DMG and `make dist`'s source tarball,
   tags `vVERSION`, and uploads both, plus any `build/i3-mouse-VERSION-*.rpm`
   or `-x64.exe` and its `.sig`, as a release on the `origin` remote (Forgejo or Gitea API). The notes are
   the changelog section and how to install. Credentials come from git's
   credential helper. Run it again to replace the files or add the RPM later.
4. The public GitHub repository is a push mirror of the Forgejo one: every push
   to Forgejo goes on to GitHub, commits and tags alike, so push only to
   Forgejo, from every machine: work pushed to GitHub alone never comes back,
   and the mirror's next sync puts Forgejo's older state over it. A mirror doesn't carry releases, so `make release` waits for the tag
   to reach GitHub and makes the same release there with `gh`, which must be
   logged in to the GitHub account. It finds the mirror through the Forgejo API,
   or from `I3M_GITHUB=OWNER/REPO`. The in-app updaters read the GitHub copy,
   so a release reaches people only once it is there.

## Robustness notes

These come from bugs other keyboard-driven pointer tools have hit; see
`research-notes.md` for sources.

On macOS:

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

On Linux:

- A keyboard grab makes X tell the focused window that it lost the focus, and
  Firefox then closes its popups; only a grab on that very window goes unnoticed.
  So the shortcuts and the modes grab there and follow the focus. The root window is
  for when no window has the focus or that window can't take the grab. X drops such
  a grab without a word when its window goes: every change of focus takes it again.
- A click's release is held back for 40 ms, by the X server (XTest's delay), which
  then also holds back whatever we send later. So it goes out last: a menu that
  opens on the press must find the keyboard free when the click leaves the mode.
- A keyboard grab held while a screen locker starts keeps the locker from
  locking (i3lock gives up and leaves the screen unlocked). Modes end and the
  grab goes when logind locks or suspends, when a ScreenSaver service or the X
  server's own screen saver starts, when another program maps a full-screen
  window, and after five minutes without a key.
- Key capture (the shortcut recorder, the key viewer) is suspended while the
  screen is locked and never falls back to watching keys when another program
  holds the keyboard, so it can't see a password.
- A chord another client already grabs (usually an i3 `bindsym`) is reported in
  Settings, Welcome, the tray menu and `--doctor`, with the i3 binding as the
  way out.
- The X error handler chains to GDK's, so conflicts are seen whichever was
  installed first; a lost X server ends i3-mouse quietly (status 0).
- snixembed crashes inside libdbusmenu when a tray menu changes just as its app
  leaves the bus: on quit the tray icon is retired before modes end, and it stays
  up at least a second after it appears.

On Windows:

- Windows waits for the keyboard hook on every key of every program, and drops a
  hook that answers late without a word. The hook has a thread that does nothing
  slow: what a key makes i3-mouse send or draw waits until the hook has answered.
  When that thread was held up all the same, the hook is set again.
- A process that registers for raw keyboard input gets no hook calls any more, so
  raw input can't watch over the hook.
- Which keys the apps saw is asked of Windows, not remembered: a swallowed key
  leaves `GetAsyncKeyState` up. A key-up passes exactly when the system thinks the
  key is down, so a key that slipped past the hook can't stay stuck.
- Win or Alt let go after a swallowed key would open Start or a menu bar: an
  unassigned key (`0xE8`) goes in between.
- The lock screen and UAC prompts run on another desktop: modes end, every key
  counts as up, and a mouse button that couldn't be let go there is let go after.
- `winuser.h` defines `MOD_ALT` and `MOD_SHIFT` with each other's meaning in
  `keys.h`: include `sdk.h`, never `windows.h`.
