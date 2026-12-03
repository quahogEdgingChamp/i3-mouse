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
