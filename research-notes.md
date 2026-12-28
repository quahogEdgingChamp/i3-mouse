# Research notes

Findings that held up, for whoever works on this next. Checked 2026-12-02 on
macOS 27.2.1, Command Line Tools only (Apple clang 21, Swift 6.4.2, SDK 27.2).

## Toolchain (local tests)
- SwiftUI builds with `swiftc` from the CLT, except `@State`: in SDK 27 it is a macro
  whose plugin (SwiftUIMacros) ships only with Xcode. `@Observable`/`@Bindable`,
  `@Environment`, `@AppStorage`, `@FocusState`, `@StateObject`, `@Binding` all work.
  Keep view state in `@Observable` models.
- `actool`/`ictool` are not in the CLT, so no Icon Composer `.icon`; ship an `.icns`
  made with `iconutil`.
- macOS 27: `NSMenuItem` images are hidden by default (`preferredImageVisibility`).

## Signing and permissions
- TCC keys the Accessibility grant to the designated requirement. Ad hoc DR is the
  cdhash, so every rebuild loses the grant. A self-signed identity gives
  `identifier "local.i3mouse" and certificate leaf = H"…"`, stable across rebuilds
  (verified locally with `codesign -d -r-`).
- A self-signed cert works for codesign even though it is untrusted
  (`CSSMERR_TP_NOT_TRUSTED`): sign by SHA-1 with `--keychain <file>`. A dedicated
  keychain with an empty password plus `security set-key-partition-list` needs no
  prompts (verified locally). Quinn (Apple DTS): forums thread 721745, 819406.
- Revoking Accessibility while an active session tap exists can hang all input
  (forums thread 844416, FB24619068, Sequoia to 27). Watch the permission
  (`com.apple.tcc.access.changed` Darwin notification, ~30 ms, as AltTab does, plus a
  poll) and tear the tap down at once.
- Gatekeeper: Sequoia removed Control-click > Open; use Privacy & Security > Open
  Anyway. Quarantined ad hoc code may be moved to Trash on Tahoe (eclecticlight
  2026-08-11). curl downloads carry no quarantine. Document
  `xattr -dr com.apple.quarantine`.

## App structure
- Settings window in an LSUIElement app: NSWindow + NSHostingController, switch to
  `.regular` while open and back to `.accessory` on close; `openSettings()` is
  unreliable on Tahoe (steipete 2025-06, DTS forums thread 836619).
- `applicationShouldHandleReopen` shows Settings (Stats ignores the first 2 s).
- Launch at login: `SMAppService.mainApp` (Rectangle); app must live in /Applications.
- Tap robustness (AltTab SleepWakeEvents.swift, ScreenLockEvents.swift): re-enable on
  both tap-disabled events, on didWake and screensDidWake (now and again after 3 s),
  and on `com.apple.screenIsUnlocked`; reset modal state afterwards. warpd lacks this
  and has "keyboard bricked" issues (#280, #255, #214).
- Secure Event Input: poll `IsSecureEventInputEnabled()`, show a lock on the menu bar
  icon (Mouseless 1.0).
- Nobody ships a "?" cheat-sheet overlay: a differentiator.

## Icons
- macOS 26+ puts non-conforming icons in a grey squircle. Local test on 27.2: both a
  full-bleed opaque square and an 824 px squircle on a transparent 1024 canvas show
  without the grey frame; the 824 squircle also gets the system glass highlight and
  stays right on older macOS. Use the 824 body.

## Design direction
- Settings: sidebar (NavigationSplitView), grouped forms, ~760x520, title follows the
  pane, restore the last pane. Appearance pane with a pinned live preview.
- Brand: slate #15191d, teal ring #4cc3bc, amber #e3a84a for drag/typed. The ring is
  the signature, in the icon, the menu bar icon and the overlay.
- Menu bar: template image, ring with a cursor tick; filled when a mode is on; lock
  badge for Secure Input.

## Verified on the installed app (2026-12-03, macOS 27.2.1)
- `SMAppService.mainApp.register()` works for the self-signed app in /Applications:
  status `.enabled`, no approval step.
- Reinstalling a rebuilt app signed with the same self-signed identity keeps the
  Accessibility grant ("permission granted" right after `make install`).
- The scripted selftest passes 8/8 through the app (`open -n -W i3-mouse.app --args
  --selftest`); from a terminal it is flaky only when the real mouse moves.
- UI checked live through the Accessibility API: shortcut recorder (records ⌃⌥M,
  rewrites `set $toggle` keeping the comment), the new chord starts mouse mode,
  key viewer, Apps list (+ via NSOpenPanel, exclusion works, −), Reset All with
  config.bak, Pause.
- For testing: `NSStatusItem` is not exposed as `AXExtrasMenuBar` on macOS 27 even
  though it shows. SwiftUI rows built with `onTapGesture` ignore `AXPress` (use a
  Button); switch values read through AX can lag behind the real state.

# Linux (X11)

Checked 2026-12-04 on Fedora 44: X.Org with i3 4.25.1 and picom, gcc 16.2,
glib 2.88.4, gtk4 4.22.5, libadwaita 1.9.4, cairo 1.18.6, pango 1.57.1.

## Toolchain (local tests)
- glibc hides `strtok_r` and `M_SQRT1_2` under `-std=c11`; build with `-D_DEFAULT_SOURCE`.
- GTK headers warn under `-Wpedantic` (gtkaccessiblehypertext.h, extra `;`): include
  them with `-isystem`.
- Fedora's gtk4 requires adwaita-icon-theme, so standard symbolic icon names are there.
- A test X server: Xvfb + i3 + i3bar (+ picom, + snixembed) on `dbus-run-session`.
  Unset `I3SOCK` first, or the nested i3 tries the real i3's socket and refuses to start.

## libadwaita
- Sidebar settings window: AdwApplicationWindow + AdwNavigationSplitView, panes as
  AdwPreferencesPage, AdwToolbarView bottom bar for Restore Defaults. AdwPreferencesWindow
  is deprecated (1.6); AdwPreferencesDialog has no fixed sidebar. AdwSidebar is new in
  1.9 and thinly documented; GtkListBox `.navigation-sidebar` is the safe choice.
  libadwaita NEWS (fetched 2026-12-04).
- Accent: CSS `:root { --accent-bg-color; --accent-fg-color; --accent-color }` (1.6+).
- Dark mode comes from the settings portal (this machine: `color-scheme` 1, prefer
  dark). No portal, no GSettings schema: light. A set `GTK_THEME` disables
  libadwaita's styling altogether (adw-style-manager.c).
- `gtk-application-prefer-dark-theme=true` in settings.ini makes libadwaita warn at
  start ("unsupported"); clear the GtkSettings property before it initialises.
- The GDK X11 backend is deprecated since GTK 4.17.4 (GTK blog 2025-02) but works,
  with no runtime warning.
- i3 floats a window with min == max size only if the hints are there when it first
  maps, and GTK sets them after mapping: set WM_NORMAL_HINTS on the X window before
  it maps (verified in the Xvfb + i3 sandbox, 2026-12-04).
- GTK resets LC_NUMERIC from the environment at init; the config parser uses strtod,
  so set LC_NUMERIC back to "C" after gtk_init (verified).
- GTK installs its own process-wide X error handler when it opens its display:
  chain ours to the previous one (XSetErrorHandler returns it) and forward errors of
  other connections, or BadAccess from XGrabKey goes unseen (verified).
- A keyboard grab by our own Xlib connection makes GDK see the window lose focus,
  unless it is on that very window (see X11 grabs and the focus): a shortcut recorder
  must not stop on focus-out while it holds the grab (verified).

## Tray
- i3bar speaks only XEmbed; snixembed bridges StatusNotifierItem into it. Left click
  calls Activate, right click asks for the DBusMenu (snixembed README, sr.ht).
- libayatana-appindicator-glib (2.0.x) exports menus as org.gtk.Menus, not DBusMenu,
  so snixembed can't show them; it is not in Fedora 44. Hand-roll SNI + DBusMenu with
  GDBus instead.
- snixembed ignores AttentionIconName: show states by changing IconName/IconPixmap.
- The GNOME AppIndicator extension recolours IconName "*-symbolic" (with
  IconThemePath) and shows IconPixmap as is (appIndicator.js). Unverified for KDE.
- snixembed (libdbusmenu-gtk3) segfaults in root_changed when a menu's
  LayoutUpdated arrives just as the item leaves the bus: quitting during a mode
  crashed it 2/2, toggling the item off within ~20 ms of on 4/5. Retire the tray
  before the state changes on quit, and keep the item up ≥ 1 s (verified 2026-12-04).
- snixembed ignores Status "Passive" (hide the item by closing its own D-Bus
  connection), never calls SecondaryActivate (middle click), and logs Gtk-CRITICAL
  for the dbusmenu "shortcut" property (no accel group): don't send it (verified).
- Trays recolour a symbolic icon by setting every shape's fill: draw glyphs as
  filled shapes, not strokes (a stroked ring became a disc; verified). Icon themes
  such as Breeze ship coloured art under the standard -symbolic names: ship own
  names for icons that must take the accent colour (verified).

## X11 input
- A keyboard grab left on when a screen locker starts locks the user out (warpd #194);
  i3lock gives up after its retries and leaves the screen unlocked. Leave modes and
  drop the grab on logind PrepareForSleep/Lock, ScreenSaver ActiveChanged, and when
  another client maps a full-screen override-redirect window.
- A chord i3 already binds makes XGrabKey fail with BadAccess (warpd #75); X can't say
  who holds a grab, so name the chord and suggest an i3 binding.
- XI2 device grabs: XIUngrabDevice on a disabled device (after a VT switch) crashes the
  X server (libXi issue #11). Use core grabs.
- XI2 raw key events arrive whatever grabs exist (XI 2.1+ spec), except with
  GrabModeSync grabs (xserver #876). Re-read held keys with XQueryKeymap as well.
- Without a compositor ARGB windows are opaque; cut them with a ShapeBounding mask
  (warpd does). Give overlays an empty input shape (keynav #79) and re-raise on every
  draw (warpd #134).
- Wayland: XTest from Xwayland reaches only X11 windows, unless the compositor routes
  it through libei with a portal prompt (KWin MR 5619): call Wayland unsupported.
- i3 maps a full-screen InputOnly override-redirect window while a border is
  dragged: ignore InputOnly windows when looking for screen lockers (verified).
- slock and xscreensaver grab before they map: only logind Lock, the X screen saver
  (MIT-SCREEN-SAVER, via xcb-screensaver, as xss-lock uses) or an idle limit can
  release the keyboard in time (verified with a slock-like test program).
- XI2 raw key events reach a client even while a screen locker holds the keyboard:
  a key viewer must stop listening while the screen is locked (verified).
- dbus-run-session reads the system's service files, so a test bus can start real
  desktop services (portals, ksecretd) with the real DISPLAY: give it a config with
  no service folders (verified).

## X11 grabs and the focus · checked 2026-12-28
X.Org 21.1.26, i3 4.25.1, GTK 3.24.52 and 4.22.5, Qt 6.11.3, Firefox 162.0, Chromium 159.
- A keyboard grab, active or by a chord, sends the focused window FocusOut (NotifyGrab)
  unless it is on that very window (xserver dix/events.c ActivateKeyboardGrab,
  dix/enterleave.c). GDK takes it as losing the focus (gdkdevicemanager-core-x11.c), and
  Firefox then closes every popup (nsWindow.cpp OnContainerFocusOutEvent; Mozilla bug
  1683145, open). i3's own bindsyms do it too (verified; i3 #1490).
- On the focused window itself, XInput 2 clients get nothing, core clients a FocusOut
  with a FocusIn right behind it. Firefox listens with XInput 2 from GTK 3.24.49 on;
  below that, or with MOZ_USE_XINPUT2=0, popups still close (verified with the latter);
  MOZ_USE_XINPUT2=1 turns it on (nsAppRunner.cpp). Debian 12 has GTK 3.24.38, Ubuntu
  24.04 has 3.24.41. Unverified there.
- Passive grabs are looked up from the root down, so one on the root beats one on the
  focused window, and nothing says that it came: try the root first, at every change
  of focus.
- X ends an active grab silently when its window is unmapped or destroyed. Grabbing
  again from the same client only moves the grab, without events on the same window.
- XGrabKeyboard returns GrabSuccess when its request failed with an X error: trap it.
- i3 sets the focus with the time of the last event it saw; X ignores a request older
  than the last change of focus. A test that sets the focus itself must then give i3 an
  event (verified).
- Chromium ignores focus events of grabs (x11_window.cc) and never lost its popups
  (verified). Qt waits 100 ms for a FocusIn, and its menus open during a mode (verified).
- GTK menus want a keyboard grab of their own: GtkMenu and combo boxes in GTK 3, every
  popover in GTK 4 don't open while a mode holds the keyboard (verified; keynav #36).
  They do with a click that leaves the mode, if the ungrab goes out before the release
  of the button: a delayed release sent first kept GTK 3 combo boxes shut (verified).
- Firefox loads an extension's popup on the press and shows it on the release. With
  nothing in between, the first popup after a start gets no keys: button held 0 ms, 11
  of 12 deaf; 12 ms, 2 of 6; 25 to 60 ms, 0 of 18; 40 ms from i3-mouse, 0 of 12.

## X11 scrolling · checked 2026-12-15
Fedora 44: X.Org 21.1.26, kitty 0.47.1, alacritty 0.17.0 (winit 0.30.13), GTK
4.22.5 and 3.24.52, Qt 6 (konsole), a libinput USB mouse.
- kitty 0.46-0.49 drops core buttons 4-7 whenever any enabled slave pointer has
  an XI2 scroll class: XTest wheel clicks (xdotool, warpd, us) do nothing.
  glfw/x11_window.c:2135-2138 at v0.47.1 (`if (!num_scroll_devices)`); kitty #9958;
  fixed in 0.50.0 (changelog, 2026-11-03). Real desktop test · checked 2026-12-15
- An Xvfb sandbox has no pointer with scroll axes, so the bug and the fix only
  show on a real desktop; `i3-mouse --doctor` names the device scrolling uses.
- XTest takes XI1 device events for any device (`XTestFakeDeviceMotionEvent` on
  a real mouse), and a relative step of its scroll axis comes out like that
  mouse's wheel: XI2 smooth-scroll motion, plus buttons 4-7 flagged
  XIPointerEmulated for core clients. Xext/xtest.c, dix/getevents.c 21.1.26;
  raw events checked on the real server · checked 2026-12-15
- X.Org bug: an XTest device motion whose first axis is not 0 arrives as 0
  (xtest.c stores values at `valuators[base + k]`, `valuator_mask_set_range`
  reads `valuators[i - first]`). Send from axis 0 with 0 for the rest: a raw
  event showed `[3]=0.0` for -600 before, `-600.0` after · checked 2026-12-15
- Clients measure scroll from the last axis value and forget it: GTK 3 and 4 on
  XI_Enter and DeviceChanged, kitty on LeaveNotify and non-grab FocusOut; the
  first event after that only sets it. A step of 0 first absorbs that. GTK 3
  makes a 0,0 delta a scroll-stop (`is_stop`); GTK 4 makes it a value120 0 for
  a mouse. gdkdevicemanager-xi2.c 3.24.52 / 4.22.5 · checked 2026-12-15
- Qt 6 re-reads the axis with XIQueryDevice on a DeviceChanged SlaveSwitch, so
  clicks the server took in before that read are lost; wait ~40 ms after the
  step that switches devices. `QT_FORCE_STDERR_LOGGING=1
  QT_LOGGING_RULES=qt.qpa.input.events=true` logs "scrolling device N moved
  from ... to ...". Real desktop test · checked 2026-12-15
- winit 0.30.13 re-reads the axes on XI_Enter and skips only XIPointerEmulated
  buttons, so alacritty takes both XTest buttons and device steps.
  event_processor.rs:1063, 1141-1166 · checked 2026-12-15
- Seeing what a GTK 4 app gets: `GDK_DEBUG=events` works in Fedora's release
  build; GTK 3's prints nothing there. Local test · checked 2026-12-15

## In-app updates · checked 2026-12-15
Fedora 44 (GLib 2.88, curl 8.18, OpenSSH 10.2, dnf5 5.4.8) and macOS 27.2.1.
- GitHub's `GET /repos/O/R/releases/latest` wants a User-Agent and allows 60
  unauthenticated requests an hour per IP; "latest" skips drafts and prereleases.
  Its assets carry a `digest` ("sha256:…") too. docs.github.com REST getting
  started and rate limits (fetched 2026-12-15); a real answer read by test_update
- GLib hands empty subprocess output (g_subprocess_communicate) as GBytes with
  NULL data, so g_strndup gives NULL: convert with a fallback. Local test (a
  GLib-CRITICAL from g_strchomp) · checked 2026-12-15
- `ssh-keygen -Y sign -n NS` / `-Y verify -f allowed_signers -I ID -n NS -s SIG
  < FILE` signs and checks a file with no new dependency; allowed_signers line:
  `ID namespaces="NS" ssh-ed25519 AAAA…`. Local test · checked 2026-12-15
- dnf5 5.4.8 on Fedora 44 upgrades an installed package from a local unsigned RPM
  with `dnf install -y ./new.rpm` (no gpgcheck for local files). Container test.
  Fedora 45 may refuse unsigned local RPMs (dnf5 issue #3042): unverified
- pkexec exits 126 when its prompt is dismissed and 127 when it can't
  authorize, which includes having no polkit agent (a bare i3 has none).
  pkexec(1) man page; the app's handling tested with a stand-in pkexec only
- macOS 27.2.1: a self-signed app (no Team ID) that swaps its own bundle in
  /Applications with `renamex_np(…, RENAME_SWAP)` gets no App Management prompt
  and no EPERM; the relaunched copy keeps the Accessibility grant and passes
  Gatekeeper. Apple's NSUpdateSecurityPolicy page speaks of Team IDs only.
  Real Mac test (no `kTCCServiceSystemPolicyAppBundles` request in the log)
- `SecStaticCodeCheckValidityWithErrors(staged, CheckAllArchitectures |
  StrictValidate | CheckNestedCode, <running app's designated requirement>)`
  refuses an ad hoc build (errSecCSReqFailed, -67050). Sparkle's
  SUCodeSigningVerifier does the same check. Real Mac test
- A URLSession download in a non-sandboxed app carries no quarantine xattr
  (eclecticlight 2025-12-08: quarantine is opt-in); the staged copy is cleaned
  of it anyway. Real Mac test: 0 xattrs
- `open --env VAR=value /Applications/X.app` passes the environment on 27.2.1, and
  App Transport Security let plain http to 127.0.0.1 through. Over SSH,
  `i3-mouse --doctor` reports Accessibility "not granted" (sshd is the
  responsible process): run it as `open -n -W --stdout F app --args --doctor`.
  Real Mac test

# Windows

Checked 2026-12-25 on Windows 11 26H2 (build 26300), one 2560x1440 display at
100 %, w64devkit 2.12.1 (GCC 16.2, mingw-w64, msvcrt). "Local test" is a small
program with a window of its own; `make test-input` repeats most of them.

## Keyboard hook (WH_KEYBOARD_LL)
- `RegisterRawInputDevices` for the keyboard, in the same process, stops the hook
  being called at all (0 calls against 2 without it). Local test, 2 runs each
- A swallowed key reaches no window and leaves `GetAsyncKeyState` up. Local test;
  Microsoft: the hook runs before the asynchronous state is updated.
  learn.microsoft.com lowlevelkeyboardproc (updated 2025-07-16)
- The hook is dropped without notice when it answers late; Windows 10 1709 and later
  cap the timeout at 1000 ms; Microsoft advises a thread of its own. Same page
- Win+M with M swallowed opens Start when Win goes up; a tap of VK 0xE8 before that
  prevents it, and stops a lone Alt from opening a menu bar. Local test. AutoHotkey
  sends its mask at the key-up of Win or Alt, from inside the hook (hook.cpp, v2
  branch, read 2026-12-25), and its docs recommend vkE8 over vk07 (Game Bar)
- Right Shift arrives as scan 0x36 with LLKHF_EXTENDED set. Local test. AltGr brings
  a fake left Ctrl of scan 0x21D, numpad keys fake Shifts of 0x22A and 0x236
  (AutoHotkey keyboard_mouse.h). Unverified here: no AltGr layout was tried
- Programs that run as administrator: no hook calls, and SendInput does nothing and
  doesn't say so (UIPI). `uiAccess` needs an Authenticode signature and Program Files.
  learn.microsoft.com SendInput (2025-07-01), uiauto-securityoverview (2026-02-19).
  Unverified here: lock screen, UAC prompt and an elevated window need a person

## Pointer
- `MOUSEEVENTF_ABSOLUTE | VIRTUALDESK`: Windows rounds down, so ceil(x * 65536 / width)
  hit 600 of 600 pixels; the usual x * 65535 / (width - 1) missed 2, rounding to
  nearest 400. `GetCursorPos` right after SendInput has the new place. Local test
- Wheel steps below 120 arrive, and are merged when a window reads them late.
  AutoHotkey sends whole notches only; i3-mouse sends lines (120 / lines per notch)
- Unverified: several displays with different scales (one display here; the engine's
  part has a test, `test_display_scale`)

## Building and the UI
- GCC 16.2 and mingw-w64 compile `gdiplus.h` as C, flat API included. 676 hint labels
  take 23 ms at 2560x1440. Local test
- `activeCodePage` UTF-8 in the manifest makes fopen, getenv and argv UTF-8 (1903+)
- A layered window of the whole display costs nothing while it stands still; in a
  mode the program used 0.5 % of one core, 0.00 % while typing, 7 MB. Local test
- An `IAccessible` with simple child ids is enough for names, values and actions
- A running program can be renamed but not overwritten: the updater and --uninstall
  rely on it. Local test
- `ssh-keygen -Y verify` of Windows' own OpenSSH reads the file from a redirected
  standard input unchanged; a byte added to the file fails. Local test

## Forgejo 15.0.7 · push mirror to GitHub
- `POST /repos/{owner}/{repo}/push_mirrors` with `use_ssh: true` makes Forgejo
  generate an ed25519 key and return its `public_key`; add that to GitHub as a
  write deploy key (`gh repo deploy-key add --allow-write`) and the mirror needs
  no personal token. The stored address is shown without `git@`; pushes still work.
  The server's own /swagger.v1.json (CreatePushMirrorOption) · checked 2026-12-05
- `sync_on_commit: true` pushes after every push to Forgejo; `POST
  .../push_mirrors-sync` forces one. It mirrors branches and tags only, not releases.
  Local test, GitHub refs identical after a sync · checked 2026-12-05
- `sync_on_commit` does not carry a branch deletion: a branch deleted on Forgejo
  stayed on GitHub until `POST …/push_mirrors-sync` (or the 8 h interval).
  Local test · checked 2026-12-15
- It goes one way: commits and a tag pushed straight to GitHub (0.4.0) never
  appeared on Forgejo. To repair, fetch them from GitHub and push branch and tag
  to Forgejo with one `git push --atomic`, before the next sync. Done 2026-12-25;
  that a sync would have overwritten them is unverified (repaired before it ran)
- A release asset downloads from its `browser_download_url` with basic auth;
  `GET .../releases/{id}/assets/{id}` returns the asset's JSON, not the file.
  Local test · checked 2026-12-05
