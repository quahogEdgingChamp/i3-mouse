// The app around the engine: the menu bar item, the main menu, events from the
// backend, and the entry points macos.m and main.c call (see app.h).
import AppKit
import SwiftUI

// MARK: - Entry points (app.h)

@_cdecl("ui_start")
public func ui_start() {
    let app = AppController.shared
    NSApp.delegate = app
    app.start()
}

@_cdecl("ui_event")
public func ui_event(_ event: Int32) {
    // events can arrive inside the key tap's callback; keep that callback quick
    DispatchQueue.main.async { AppController.shared.handle(event) }
}

// MARK: - The controller

final class AppController: NSObject, NSApplicationDelegate {
    static let shared = AppController()
    let model = AppModel.shared
    private let launched = Date()

    func start() {
        NSApp.mainMenu = MainMenu.build()
        model.refresh()
        model.store.watch()
        StatusItem.shared.update()
        migrateOldInstall()
        offerLoginItem()
        Updater.shared.start()
        if !model.trusted || !UserDefaults.standard.bool(forKey: "onboarded") {
            DispatchQueue.main.async { Windows.shared.show(.welcome) }
        }
    }

    func handle(_ event: Int32) {
        switch Int(event) {
        case Int(APP_EVENT_REOPEN):
            Windows.shared.show(model.trusted ? .settings : .welcome)
            return
        default: break
        }
        let oldMode = model.mode
        model.refresh()
        StatusItem.shared.update()
        switch Int(event) {
        case Int(ENGINE_EVENT_HELP):
            CheatSheet.shared.toggle()
        case Int(ENGINE_EVENT_MODE):
            if model.mode == "default" { CheatSheet.shared.hide() }
            else if CheatSheet.shared.isVisible || (model.cheatSheetOnEnter && oldMode == "default") { CheatSheet.shared.show() }
        case Int(APP_EVENT_PERMISSION):
            if model.trusted {
                Windows.shared.permissionGranted()
                SettingsState.shared.shortcutMessage = ""
            }
        default: break
        }
    }

    // Spotlight, Finder or the Dock opened us again: show something useful.
    func applicationShouldHandleReopen(_ sender: NSApplication, hasVisibleWindows flag: Bool) -> Bool {
        if Date().timeIntervalSince(launched) > 2 { Windows.shared.show(model.trusted ? .settings : .welcome) }
        return false
    }

    func applicationShouldTerminate(_ sender: NSApplication) -> NSApplication.TerminateReply {
        model.store.flush()
        engine_shutdown()
        return .terminateNow
    }

    /// A menu bar utility is expected to be there after a restart: the first time
    /// the installed app runs, it adds itself to Login Items (the welcome window
    /// and Settings can take it out again). Builds run from elsewhere don't.
    private func offerLoginItem() {
        let d = UserDefaults.standard
        guard !d.bool(forKey: "loginItemOffered"), Bundle.main.bundlePath.hasPrefix("/Applications/") else { return }
        d.set(true, forKey: "loginItemOffered")
        if !model.launchAtLogin { model.launchAtLogin = true }
    }

    /// 0.1 started at login through a LaunchAgent; the app is a login item now.
    private func migrateOldInstall() {
        let agent = NSHomeDirectory() + "/Library/LaunchAgents/local.i3mouse.plist"
        guard FileManager.default.fileExists(atPath: agent) else { return }
        try? FileManager.default.removeItem(atPath: agent)
        model.launchAtLogin = true
    }
}

// MARK: - Main menu (seen while a window is open)

enum MainMenu {
    static func build() -> NSMenu {
        let main = NSMenu()
        func sub(_ title: String, _ items: [NSMenuItem]) {
            let item = NSMenuItem(title: title, action: nil, keyEquivalent: "")
            let menu = NSMenu(title: title)
            items.forEach(menu.addItem)
            item.submenu = menu
            main.addItem(item)
        }
        func item(_ title: String, _ action: Selector?, _ key: String = "", _ mods: NSEvent.ModifierFlags = .command,
                  target: AnyObject? = nil) -> NSMenuItem {
            let i = NSMenuItem(title: title, action: action, keyEquivalent: key)
            i.keyEquivalentModifierMask = mods
            i.target = target
            return i
        }
        let actions = MenuActions.shared
        sub("i3-mouse", [
            item("About i3-mouse", #selector(MenuActions.about), target: actions),
            .separator(),
            item("Settings…", #selector(MenuActions.settings), ",", target: actions),
            .separator(),
            item("Hide i3-mouse", #selector(NSApplication.hide(_:)), "h"),
            item("Hide Others", #selector(NSApplication.hideOtherApplications(_:)), "h", [.command, .option]),
            item("Show All", #selector(NSApplication.unhideAllApplications(_:))),
            .separator(),
            item("Quit i3-mouse", #selector(MenuActions.quit), "q", target: actions),
        ])
        sub("Edit", [
            item("Undo", Selector(("undo:")), "z"),
            item("Redo", Selector(("redo:")), "z", [.command, .shift]),
            .separator(),
            item("Cut", #selector(NSText.cut(_:)), "x"),
            item("Copy", #selector(NSText.copy(_:)), "c"),
            item("Paste", #selector(NSText.paste(_:)), "v"),
            item("Select All", #selector(NSText.selectAll(_:)), "a"),
        ])
        let window = [
            item("Minimize", #selector(NSWindow.performMiniaturize(_:)), "m"),
            item("Close", #selector(NSWindow.performClose(_:)), "w"),
        ]
        sub("Window", window)
        sub("Help", [item("i3-mouse Help", #selector(MenuActions.help), "?", target: actions)])
        NSApp.windowsMenu = main.item(withTitle: "Window")?.submenu
        NSApp.helpMenu = main.item(withTitle: "Help")?.submenu
        return main
    }
}

/// Targets for menu items, shared by the main menu and the menu bar item.
final class MenuActions: NSObject {
    static let shared = MenuActions()
    let model = AppModel.shared

    @objc func about() { Windows.shared.show(.settings, pane: .about) }
    @objc func settings() { Windows.shared.show(.settings) }
    @objc func help() { Windows.shared.show(.help) }
    @objc func welcome() { Windows.shared.show(.welcome) }
    @objc func quit() { NSApp.terminate(nil) }
    @objc func update() { Updater.shared.install() }
    @objc func mouseMode() { app_enter_mode("normal") }
    @objc func hintMode() { app_enter_mode("hint") }
    @objc func gridMode() { app_enter_mode("grid") }
    @objc func leaveMode() { app_enter_mode("default") }
    @objc func togglePause() { app_set_paused(!app_paused()) }
    @objc func cheatSheet() { CheatSheet.shared.toggle(force: true) }
    @objc func reload() { engine_reload() }
    @objc func openConfig() {
        model.store.ensureFile()
        NSWorkspace.shared.open(URL(fileURLWithPath: model.store.path))
    }
    @objc func revealConfig() {
        model.store.ensureFile()
        NSWorkspace.shared.activateFileViewerSelecting([URL(fileURLWithPath: model.store.path)])
    }
    @objc func openLog() {
        NSWorkspace.shared.open(URL(fileURLWithPath: NSHomeDirectory() + "/Library/Logs/i3-mouse.log"))
    }
    @objc func copyDiagnostics() {
        NSPasteboard.general.clearContents()
        NSPasteboard.general.setString(Diagnostics.report(), forType: .string)
    }
    @objc func permission() { Windows.shared.show(.welcome) }
}

// MARK: - The menu bar item

final class StatusItem: NSObject, NSMenuDelegate {
    static let shared = StatusItem()
    private var item: NSStatusItem?
    let model = AppModel.shared

    func update() {
        if !model.showMenuBarIcon {
            if let item { NSStatusBar.system.removeStatusItem(item) }
            item = nil
            return
        }
        if item == nil {
            let i = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
            i.menu = NSMenu()
            i.menu?.delegate = self
            i.button?.imagePosition = .imageLeading
            item = i
        }
        guard let button = item?.button else { return }
        let glyph: StatusGlyph
        if !model.trusted { glyph = .needsPermission }
        else if model.secureInput { glyph = .locked }
        else if model.paused { glyph = .paused }
        else if model.mode != "default" { glyph = .active }
        else { glyph = .idle }
        button.image = statusImage(glyph)
        button.appearsDisabled = model.paused
        let modeTitle = model.mode == "default" ? "" : " " + Bindings.title(ofMode: model.mode)
        button.title = model.showModeName ? modeTitle : ""
        button.setAccessibilityLabel("i3-mouse, " + statusLine)
        button.toolTip = "i3-mouse: " + statusLine
    }

    var statusLine: String {
        if !model.trusted { return "needs permission" }
        if model.secureInput { return "keyboard locked by Secure Input" }
        if model.paused { return "paused" }
        if model.frontExcluded { return "off in this app" }
        if model.mode != "default" { return Bindings.title(ofMode: model.mode).lowercased() }
        return "ready"
    }

    // The menu is rebuilt each time it opens, so it always shows the live state.
    func menuNeedsUpdate(_ menu: NSMenu) {
        model.refresh()
        menu.removeAllItems()
        let a = MenuActions.shared
        func add(_ title: String, _ action: Selector?, chord: (key: keyid, mods: UInt32)? = nil,
                 state: Bool = false, enabled: Bool = true) {
            let i = NSMenuItem(title: title, action: action, keyEquivalent: "")
            i.target = a
            i.isEnabled = enabled && action != nil
            i.state = state ? .on : .off
            if let chord, let (k, m) = menuKey(chord.key, chord.mods) {
                i.keyEquivalent = k
                i.keyEquivalentModifierMask = m
            }
            menu.addItem(i)
        }
        func note(_ title: String, _ detail: String? = nil, action: Selector? = nil) {
            let i = NSMenuItem(title: title, action: action, keyEquivalent: "")
            i.target = a
            if let detail { if #available(macOS 14.4, *) { i.subtitle = detail } else { i.toolTip = detail } }
            i.isEnabled = action != nil
            menu.addItem(i)
        }

        let header = NSMenuItem(title: "i3-mouse — " + statusLine, action: nil, keyEquivalent: "")
        header.isEnabled = false
        menu.addItem(header)

        if !model.trusted {
            note("Allow i3-mouse to control the pointer…", "It needs the Accessibility permission", action: #selector(MenuActions.permission))
        } else if model.secureInput {
            let who = model.secureInputOwner.isEmpty ? "another app" : model.secureInputOwner
            note("Secure Input is on in \(who)", "macOS hides the keyboard from i3-mouse until it ends")
        }
        if !model.configError.isEmpty {
            note("Config error: " + model.configError, "i3-mouse keeps the settings that last loaded. Click to open the file.",
                 action: #selector(MenuActions.openConfig))
        }
        let updater = Updater.shared
        if let v = updater.release?.version {
            if updater.working { add("Updating to \(v)…", nil, enabled: false) }
            else { add("Update to \(v)…", #selector(MenuActions.update)) }
        }
        menu.addItem(.separator())

        let ready = model.trusted && !model.paused
        if model.mode == "default" {
            add("Mouse Mode", #selector(MenuActions.mouseMode), chord: Bindings.activation(for: "normal"), enabled: ready)
            add("Hint Mode", #selector(MenuActions.hintMode), chord: Bindings.activation(for: "hint"), enabled: ready)
            add("Grid Mode", #selector(MenuActions.gridMode), enabled: ready && Bindings.modeIndex("grid") > 0)
        } else {
            add("Back to Typing", #selector(MenuActions.leaveMode), chord: (KEY_ESCAPE, 0))
        }
        add("Pause i3-mouse", #selector(MenuActions.togglePause), state: model.paused)
        menu.addItem(.separator())
        add("Show Keys", #selector(MenuActions.cheatSheet))
        add("Help…", #selector(MenuActions.help))
        add("Settings…", #selector(MenuActions.settings))
        menu.addItem(.separator())
        add("Quit i3-mouse", #selector(MenuActions.quit))
    }
}

/// A chord as an NSMenuItem key equivalent, so menus show it the native way.
func menuKey(_ key: keyid, _ mods: UInt32) -> (String, NSEvent.ModifierFlags)? {
    var flags: NSEvent.ModifierFlags = []
    if mods & UInt32(MOD_SUPER) != 0 { flags.insert(.command) }
    if mods & UInt32(MOD_CTRL) != 0 { flags.insert(.control) }
    if mods & UInt32(MOD_ALT) != 0 { flags.insert(.option) }
    if mods & UInt32(MOD_SHIFT) != 0 { flags.insert(.shift) }
    let special: [keyid: Int] = [KEY_LEFT: NSLeftArrowFunctionKey, KEY_RIGHT: NSRightArrowFunctionKey,
                                 KEY_UP: NSUpArrowFunctionKey, KEY_DOWN: NSDownArrowFunctionKey,
                                 KEY_F1: NSF1FunctionKey, KEY_F2: NSF2FunctionKey, KEY_F3: NSF3FunctionKey,
                                 KEY_F4: NSF4FunctionKey, KEY_F5: NSF5FunctionKey, KEY_F6: NSF6FunctionKey,
                                 KEY_F7: NSF7FunctionKey, KEY_F8: NSF8FunctionKey, KEY_F9: NSF9FunctionKey,
                                 KEY_F10: NSF10FunctionKey, KEY_F11: NSF11FunctionKey, KEY_F12: NSF12FunctionKey]
    if let f = special[key], let u = UnicodeScalar(f) { return (String(Character(u)), flags) }
    switch key {
    case KEY_ESCAPE: return ("\u{1b}", flags)
    case KEY_RETURN: return ("\r", flags)
    case KEY_TAB: return ("\t", flags)
    case KEY_SPACE: return (" ", flags)
    case KEY_BACKSPACE: return ("\u{8}", flags)
    default:
        let ch = key_char(key)
        guard ch != 0 else { return nil }
        return (String(UnicodeScalar(UInt8(bitPattern: ch))), flags)
    }
}

extension keyid: @retroactive Hashable {}
