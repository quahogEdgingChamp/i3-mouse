// Windows: Settings, Help and Welcome are ordinary titled windows; the cheat
// sheet is a floating panel that never takes focus. While a window is open the
// app shows in the Dock and Cmd-Tab, like any app; when the last one closes it
// goes back to being only a menu bar item.
import AppKit
import ServiceManagement
import SwiftUI

enum WindowKind: String { case settings, help, welcome }

/// The panes of the Settings window, in sidebar order.
enum SettingsPane: String, CaseIterable, Identifiable {
    case general, movement, scrolling, hints, appearance, shortcuts, apps, advanced, about
    var id: String { rawValue }
    var title: String {
        switch self {
        case .general: return "General"
        case .movement: return "Movement"
        case .scrolling: return "Scrolling"
        case .hints: return "Hints"
        case .appearance: return "Appearance"
        case .shortcuts: return "Keys"
        case .apps: return "Apps"
        case .advanced: return "Advanced"
        case .about: return "About"
        }
    }
    var symbol: String {
        switch self {
        case .general: return "gearshape"
        case .movement: return "cursorarrow.motionlines"
        case .scrolling: return "arrow.up.and.down.text.horizontal"
        case .hints: return "character.cursor.ibeam"
        case .appearance: return "paintpalette"
        case .shortcuts: return "keyboard"
        case .apps: return "app.badge.checkmark"
        case .advanced: return "wrench.and.screwdriver"
        case .about: return "info.circle"
        }
    }
}

/// Which pane the Settings window shows; kept across openings.
@Observable final class SettingsNavigation {
    static let shared = SettingsNavigation()
    var pane: SettingsPane = SettingsPane(rawValue: UserDefaults.standard.string(forKey: "settingsPane") ?? "") ?? .general {
        didSet { UserDefaults.standard.set(pane.rawValue, forKey: "settingsPane") }
    }
}

final class Windows: NSObject, NSWindowDelegate {
    static let shared = Windows()
    private var open: [WindowKind: NSWindow] = [:]

    func show(_ kind: WindowKind, pane: SettingsPane? = nil) {
        if let pane { SettingsNavigation.shared.pane = pane }
        let window = open[kind] ?? make(kind)
        open[kind] = window
        NSApp.setActivationPolicy(.regular)
        NSApp.activate()
        window.makeKeyAndOrderFront(nil)
        // cooperative activation may refuse once; asking again after the
        // policy change settles brings the window forward
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.15) {
            if !NSApp.isActive { NSApp.activate() }
            window.makeKeyAndOrderFront(nil)
        }
    }

    func close(_ kind: WindowKind) { open[kind]?.performClose(nil) }

    func isOpen(_ kind: WindowKind) -> Bool { open[kind]?.isVisible ?? false }

    /// The welcome window moves on by itself once the permission arrives.
    func permissionGranted() {
        NotificationCenter.default.post(name: .i3mPermissionGranted, object: nil)
    }

    private func make(_ kind: WindowKind) -> NSWindow {
        let model = AppModel.shared
        let root: AnyView
        let size: NSSize
        var style: NSWindow.StyleMask = [.titled, .closable, .fullSizeContentView]
        switch kind {
        case .settings:
            root = AnyView(SettingsView(model: model, nav: SettingsNavigation.shared))
            size = NSSize(width: 780, height: 560)
            style.insert(.miniaturizable)
        case .help:
            root = AnyView(HelpView(model: model))
            size = NSSize(width: 820, height: 620)
            style.formUnion([.miniaturizable, .resizable])
        case .welcome:
            root = AnyView(WelcomeView(model: model))
            size = NSSize(width: 560, height: 600)
        }
        let host = NSHostingController(rootView: root)
        host.sizingOptions = kind == .help ? [] : [.preferredContentSize]
        let w = NSWindow(contentRect: NSRect(origin: .zero, size: size), styleMask: style, backing: .buffered, defer: false)
        w.contentViewController = host
        w.setContentSize(size)
        w.title = kind == .settings ? "i3-mouse Settings" : kind == .help ? "i3-mouse Help" : "Welcome to i3-mouse"
        w.titlebarAppearsTransparent = kind != .help
        w.toolbarStyle = .unified
        w.isReleasedWhenClosed = false
        w.delegate = self
        w.setFrameAutosaveName("i3-mouse." + kind.rawValue)
        if kind == .help { w.minSize = NSSize(width: 640, height: 460) }
        if w.frame.origin == .zero { w.center() }
        return w
    }

    func windowWillClose(_ note: Notification) {
        guard let w = note.object as? NSWindow else { return }
        if let kind = open.first(where: { $0.value === w })?.key {
            if kind == .welcome { UserDefaults.standard.set(true, forKey: "onboarded") }
            if kind == .settings {
                AppModel.shared.store.flush()
                KeyCapture.shared.stop()      // never leave the recorder or key viewer listening
                SettingsState.shared.shortcutMessage = ""
            }
        }
        DispatchQueue.main.async {
            let anyOpen = self.open.values.contains { $0.isVisible && $0 !== w }
            if !anyOpen { NSApp.setActivationPolicy(.accessory) }
        }
    }
}

extension Notification.Name {
    static let i3mPermissionGranted = Notification.Name("i3mPermissionGranted")
}

// MARK: - Cheat sheet panel

/// The keys of the current mode, floating in a corner; "?" toggles it.
final class CheatSheet {
    static let shared = CheatSheet()
    private var panel: NSPanel?
    private var pinned = false        // opened from the menu: stays until closed

    var isVisible: Bool { panel?.isVisible ?? false }

    func toggle(force: Bool = false) {
        if isVisible { hide(); return }
        pinned = force
        show()
    }

    func show() {
        let model = AppModel.shared
        let view = CheatSheetView(model: model)
        let host = NSHostingView(rootView: view)
        let size = host.fittingSize
        let p = panel ?? makePanel()
        p.contentView = host
        p.setContentSize(size)
        // bottom right of the screen with the cursor, clear of the Dock
        let mouse = NSEvent.mouseLocation
        let screen = NSScreen.screens.first { NSMouseInRect(mouse, $0.frame, false) } ?? NSScreen.main
        if let vf = screen?.visibleFrame {
            var origin = NSPoint(x: vf.maxX - size.width - 24, y: vf.minY + 24)
            // don't sit under the cursor
            if NSRect(origin: origin, size: size).insetBy(dx: -40, dy: -40).contains(mouse) {
                origin.x = vf.minX + 24
            }
            p.setFrameOrigin(origin)
        }
        panel = p
        p.orderFrontRegardless()
    }

    func hide() {
        pinned = false
        panel?.orderOut(nil)
    }

    private func makePanel() -> NSPanel {
        let p = NSPanel(contentRect: NSRect(x: 0, y: 0, width: 300, height: 200),
                        styleMask: [.borderless, .nonactivatingPanel], backing: .buffered, defer: false)
        p.isOpaque = false
        p.backgroundColor = .clear
        p.hasShadow = true
        p.level = .screenSaver
        p.ignoresMouseEvents = true
        p.collectionBehavior = [.canJoinAllSpaces, .stationary, .fullScreenAuxiliary, .ignoresCycle]
        p.hidesOnDeactivate = false
        return p
    }
}

// MARK: - Diagnostics (--doctor, "Copy Diagnostics")

enum Diagnostics {
    static func report() -> String {
        let m = AppModel.shared
        m.refresh()
        let os = ProcessInfo.processInfo.operatingSystemVersionString
        var lines = [
            "i3-mouse \(String(cString: app_version())) on macOS \(os)",
            "app: \(Bundle.main.bundlePath)",
            "accessibility: \(AXIsProcessTrusted() ? "granted" : "not granted"), key tap: \(app_trusted() ? "running" : "off")",
            "secure input: \(m.secureInput ? "on" + (m.secureInputOwner.isEmpty ? "" : " (\(m.secureInputOwner))") : "off")",
            "paused: \(m.paused ? "yes" : "no"), mode: \(m.mode)",
            "front app: \(m.frontApp.isEmpty ? "?" : m.frontApp)\(m.frontExcluded ? " (excluded)" : "")",
            "config: \(m.configPath.isEmpty ? "built-in" : m.configPath)",
            "config error: \(m.configError.isEmpty ? "none" : m.configError)",
            "open at login: \(m.launchAtLogin ? "yes" : m.launchAtLoginNeedsApproval ? "needs approval" : "no")",
        ]
        for (i, s) in NSScreen.screens.enumerated() {
            lines.append("display \(i + 1): \(Int(s.frame.width))x\(Int(s.frame.height)) pt, scale \(s.backingScaleFactor)")
        }
        return lines.joined(separator: "\n")
    }
}

@_cdecl("ui_doctor")
public func ui_doctor() {
    _ = NSApplication.shared
    print(Diagnostics.report())
}

@_cdecl("ui_uninstall")
public func ui_uninstall() {
    try? SMAppService.mainApp.unregister()
    try? FileManager.default.removeItem(atPath: NSHomeDirectory() + "/Library/LaunchAgents/local.i3mouse.plist")
    let p = Process()
    p.executableURL = URL(fileURLWithPath: "/usr/bin/tccutil")
    p.arguments = ["reset", "Accessibility", "local.i3mouse"]
    try? p.run()
    p.waitUntilExit()
    print("i3-mouse: login item and Accessibility entry removed")
}
