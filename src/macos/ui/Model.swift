// The state every window shows, and the one way settings are changed: by
// editing the config file (config_edit), checking it parses, and reloading.
// The config file stays the single source of truth, readable and diffable.
import AppKit
import Observation
import ServiceManagement
import SwiftUI

/// Every value the settings window edits, read from the running config.
struct SettingsValues: Equatable {
    var speed = 300.0, maxSpeed = 1800.0, acceleration = 2400.0, step = 12.0
    var fastMultiplier = 3.0, slowMultiplier = 0.2
    var fastModifier: UInt32 = 1, slowModifier: UInt32 = 4
    var scrollSpeed = 800.0, scrollMaxSpeed = 4000.0, scrollAcceleration = 3000.0, scrollStep = 40.0
    var scrollInvert = false
    var hintChars = "asdfghjklqwertyuiopzxcvbnm"
    var hintSpacing = 70.0, hintFontSize = 13.0
    var hintThen = "normal"
    var hintClick = false
    var idleTimeout = 0.0
    var indicatorSize = 22.0
    var colorIndicator: UInt32 = 0x4cc3bcff, colorIndicatorDrag: UInt32 = 0xe3a84aff
    var colorHintBg: UInt32 = 0x15191dee, colorHintFg: UInt32 = 0xe6eaeeff
    var colorHintTyped: UInt32 = 0xe3a84aff, colorGrid: UInt32 = 0x4cc3bcff
    var excludeApps: [String] = []

    init() {}

    init(_ c: UnsafePointer<config>) {
        let p = c.pointee
        speed = p.speed; maxSpeed = p.max_speed; acceleration = p.acceleration; step = p.step
        fastMultiplier = p.fast_multiplier; slowMultiplier = p.slow_multiplier
        fastModifier = p.fast_modifier; slowModifier = p.slow_modifier
        scrollSpeed = p.scroll_speed; scrollMaxSpeed = p.scroll_max_speed
        scrollAcceleration = p.scroll_acceleration; scrollStep = p.scroll_step; scrollInvert = p.scroll_invert
        hintChars = c.string(\.hint_chars)
        hintSpacing = p.hint_spacing; hintFontSize = p.hint_font_size
        hintThen = Bindings.modeName(c, p.hint_then)
        hintClick = p.hint_click; idleTimeout = p.idle_timeout; indicatorSize = p.indicator_size
        colorIndicator = p.color_indicator; colorIndicatorDrag = p.color_indicator_drag
        colorHintBg = p.color_hint_bg; colorHintFg = p.color_hint_fg
        colorHintTyped = p.color_hint_typed; colorGrid = p.color_grid
        let apps = c.field(\.exclude_apps, as: CChar.self)
        excludeApps = (0..<Int(p.nexclude_apps)).map { String(cString: apps + $0 * 128) }
    }

    /// The built-in defaults, for "Reset".
    static var defaults: SettingsValues {
        var c = config()
        var err = [CChar](repeating: 0, count: 256)
        _ = config_parse(config_default_text(), &c, &err, Int32(err.count))
        return withUnsafePointer(to: &c) { SettingsValues($0) }
    }
}

@Observable
final class AppModel {
    static let shared = AppModel()

    // live state
    var mode = "default"
    var trusted = false
    var paused = false
    var secureInput = false
    var secureInputOwner = ""
    var frontApp = ""
    var frontExcluded = false

    // config
    var values = SettingsValues()
    var configPath = ""             // the file in use, "" for the built-in config
    var configError = ""            // why the file did not load, "" when fine
    var writeError = ""             // why the last change was refused
    var revision = 0                // bumps on every reload, for views that read the engine

    // preferences of the app itself (not part of the config file)
    var showMenuBarIcon: Bool = UserDefaults.standard.object(forKey: "showMenuBarIcon") as? Bool ?? true {
        didSet { UserDefaults.standard.set(showMenuBarIcon, forKey: "showMenuBarIcon"); StatusItem.shared.update() }
    }
    var showModeName: Bool = UserDefaults.standard.bool(forKey: "showModeName") {
        didSet { UserDefaults.standard.set(showModeName, forKey: "showModeName"); StatusItem.shared.update() }
    }
    var cheatSheetOnEnter: Bool = UserDefaults.standard.bool(forKey: "cheatSheetOnEnter") {
        didSet { UserDefaults.standard.set(cheatSheetOnEnter, forKey: "cheatSheetOnEnter") }
    }

    let store = ConfigStore()

    private init() { refresh() }

    /// Reads everything again from the engine and the backend.
    func refresh() {
        mode = String(cString: engine_mode_name())
        trusted = app_trusted()
        paused = app_paused()
        secureInput = app_secure_input()
        secureInputOwner = String(cString: app_secure_input_owner())
        frontApp = String(cString: app_front_app())
        frontExcluded = app_front_excluded()
        configPath = String(cString: engine_config_path())
        configError = String(cString: engine_last_error())
        if !store.hasPending, let c = engine_config() { values = SettingsValues(c) }
        revision += 1
    }

    // MARK: bindings for the settings window

    /// A binding that shows the value at once and writes it to the config shortly after.
    func setting<T>(_ path: WritableKeyPath<SettingsValues, T>, _ key: String,
                    _ format: @escaping (T) -> String) -> Binding<T> {
        Binding(get: { self.values[keyPath: path] },
                set: { v in
                    self.values[keyPath: path] = v
                    self.store.set(key, [format(v)])
                })
    }

    func number(_ path: WritableKeyPath<SettingsValues, Double>, _ key: String) -> Binding<Double> {
        setting(path, key) { ConfigStore.format($0) }
    }

    func flag(_ path: WritableKeyPath<SettingsValues, Bool>, _ key: String) -> Binding<Bool> {
        setting(path, key) { $0 ? "yes" : "no" }
    }

    func color(_ path: WritableKeyPath<SettingsValues, UInt32>, _ key: String) -> Binding<Color> {
        Binding(get: { Color(nsColor: rgbaColor(self.values[keyPath: path])) },
                set: { c in
                    let v = rgbaValue(NSColor(c))
                    self.values[keyPath: path] = v
                    self.store.set("color " + key, [String(format: "#%08x", v)])
                })
    }

    func modifier(_ path: WritableKeyPath<SettingsValues, UInt32>, _ key: String) -> Binding<UInt32> {
        setting(path, key) { bits in
            switch bits {
            case UInt32(MOD_SHIFT): return "Shift"
            case UInt32(MOD_CTRL): return "Ctrl"
            case UInt32(MOD_ALT): return "Alt"
            case UInt32(MOD_SUPER): return "Super"
            default: return "none"
            }
        }
    }

    var excludeApps: [String] {
        get { values.excludeApps }
        set { values.excludeApps = newValue; store.set("exclude_app", newValue) }
    }

    // MARK: shortcuts

    /// The chord that turns a mode on, from the running config.
    func activation(_ mode: String) -> String? {
        _ = revision
        return Bindings.activation(for: mode).map { Keys.chord($0.key, $0.mods) }
    }

    /// Whether the config defines `set $toggle` / `set $hints`, so a new chord can be written.
    func canEditShortcut(_ variable: String) -> Bool {
        store.get("set " + variable) != nil
    }

    func setShortcut(_ variable: String, key: keyid, mods: UInt32) {
        store.set("set " + variable, [Keys.configChord(key, mods)], now: true)
    }

    // MARK: launch at login

    var launchAtLogin: Bool {
        get { _ = revision; return SMAppService.mainApp.status == .enabled }
        set {
            do {
                if newValue { try SMAppService.mainApp.register() } else { try SMAppService.mainApp.unregister() }
                writeError = ""
            } catch {
                writeError = "Open at login: \(error.localizedDescription)"
            }
            revision += 1
        }
    }

    var launchAtLoginNeedsApproval: Bool {
        _ = revision
        return SMAppService.mainApp.status == .requiresApproval
    }
}

// MARK: - Colours

func rgbaColor(_ v: UInt32) -> NSColor {
    NSColor(srgbRed: CGFloat((v >> 24) & 0xff) / 255, green: CGFloat((v >> 16) & 0xff) / 255,
            blue: CGFloat((v >> 8) & 0xff) / 255, alpha: CGFloat(v & 0xff) / 255)
}

func rgbaValue(_ c: NSColor) -> UInt32 {
    let s = c.usingColorSpace(.sRGB) ?? c
    func b(_ x: CGFloat) -> UInt32 { UInt32((min(max(x, 0), 1) * 255).rounded()) }
    return b(s.redComponent) << 24 | b(s.greenComponent) << 16 | b(s.blueComponent) << 8 | b(s.alphaComponent)
}

// MARK: - The config file

/// Writes settings into the config file. Changes are collected for a moment
/// (a slider sends dozens), checked by parsing, written atomically, and then the
/// engine reloads. External edits to the file are picked up too.
final class ConfigStore {
    private var pending: [(key: String, values: [String])] = []
    private var flushWork: DispatchWorkItem?
    private var dirWatcher: DispatchSourceFileSystemObject?
    private var fileWatcher: DispatchSourceFileSystemObject?
    private var lastWritten: Data?

    var hasPending: Bool { !pending.isEmpty }

    /// The file the settings window writes: the one in use, or the usual place.
    var path: String {
        let p = String(cString: engine_config_path())
        if !p.isEmpty { return p }
        if let xdg = ProcessInfo.processInfo.environment["XDG_CONFIG_HOME"], !xdg.isEmpty {
            return xdg + "/i3-mouse/config"
        }
        return NSHomeDirectory() + "/.config/i3-mouse/config"
    }

    var fileExists: Bool { FileManager.default.fileExists(atPath: path) }

    /// The file itself: a config kept in a dotfiles repo is often a symlink, and
    /// writing through the link keeps it one.
    var realPath: String { URL(fileURLWithPath: path).resolvingSymlinksInPath().path }

    /// The config as text: the file, or the built-in default when there is none.
    /// nil when the file exists but is not UTF-8, so it is never rewritten blindly.
    func readText() -> String? {
        guard fileExists else { return String(cString: config_default_text()) }
        guard let data = FileManager.default.contents(atPath: realPath) else { return nil }
        return String(data: data, encoding: .utf8)
    }

    var text: String { readText() ?? String(cString: config_default_text()) }

    static func format(_ d: Double) -> String {
        d == d.rounded() && abs(d) < 1e9 ? String(Int(d)) : String(format: "%.3g", d)
    }

    func get(_ key: String) -> String? {
        var out = [CChar](repeating: 0, count: 512)
        return config_get(text, key, &out, Int32(out.count)) ? String(cString: out) : nil
    }

    func set(_ key: String, _ values: [String], now: Bool = false) {
        pending.removeAll { $0.key == key }
        pending.append((key, values))
        flushWork?.cancel()
        let work = DispatchWorkItem { [weak self] in self?.flush() }
        flushWork = work
        DispatchQueue.main.asyncAfter(deadline: .now() + (now ? 0 : 0.35), execute: work)
    }

    /// Writes all pending changes now. Returns false when the result would not parse.
    @discardableResult
    func flush() -> Bool {
        flushWork?.cancel()
        flushWork = nil
        guard !pending.isEmpty else { return true }
        guard var newText = readText() else {
            pending.removeAll()
            AppModel.shared.writeError = "Not saved: the config file is not UTF-8 text. Edit it by hand, or save it as UTF-8."
            AppModel.shared.refresh()
            return false
        }
        for edit in pending {
            let cvalues = edit.values.map { strdup($0) }
            defer { cvalues.forEach { free($0) } }
            var ptrs = cvalues.map { UnsafePointer<CChar>($0) }
            guard let out = ptrs.withUnsafeMutableBufferPointer({ buf in
                config_edit(newText, edit.key, buf.baseAddress, Int32(edit.values.count))
            }) else { continue }
            newText = String(cString: out)
            free(out)
        }
        pending.removeAll()

        var c = config()
        var err = [CChar](repeating: 0, count: 256)
        guard config_parse(newText, &c, &err, Int32(err.count)) else {
            AppModel.shared.writeError = "Not saved: " + String(cString: err)
            AppModel.shared.refresh()
            return false
        }
        do {
            try write(newText)
            AppModel.shared.writeError = ""
        } catch {
            AppModel.shared.writeError = "Could not write \(path): \(error.localizedDescription)"
            return false
        }
        engine_reload()
        return true
    }

    func write(_ newText: String) throws {
        let url = URL(fileURLWithPath: realPath)
        let fm = FileManager.default
        try fm.createDirectory(at: url.deletingLastPathComponent(), withIntermediateDirectories: true)
        let perms = (try? fm.attributesOfItem(atPath: url.path))?[.posixPermissions]
        let data = Data(newText.utf8)
        lastWritten = data
        try data.write(to: url, options: .atomic)
        if let perms { try? fm.setAttributes([.posixPermissions: perms], ofItemAtPath: url.path) }
        watch()
    }

    /// Makes sure a config file exists to edit by hand: a copy of the built-in one.
    func ensureFile() {
        guard !fileExists else { return }
        try? write(String(cString: config_default_text()))
        engine_reload()
    }

    /// Back to the built-in settings; the old file is kept next to it as config.bak.
    func resetToDefaults() {
        pending.removeAll()
        if fileExists {
            let real = realPath, bak = real + ".bak"
            try? FileManager.default.removeItem(atPath: bak)
            try? FileManager.default.copyItem(atPath: real, toPath: bak)   // the link, if any, stays
        }
        try? write(String(cString: config_default_text()))
        engine_reload()
    }

    /// Reloads when the file changes behind our back. The folder catches editors
    /// that save by replacing the file, the file itself those that write in place.
    func watch() {
        let dir = (realPath as NSString).deletingLastPathComponent
        if dirWatcher == nil, FileManager.default.fileExists(atPath: dir) {
            dirWatcher = source(dir, [.write, .rename, .delete])
        }
        armFileWatcher()
    }

    private func armFileWatcher() {
        fileWatcher?.cancel()
        fileWatcher = FileManager.default.fileExists(atPath: realPath)
            ? source(realPath, [.write, .extend, .attrib, .delete, .rename]) : nil
    }

    private func source(_ p: String, _ mask: DispatchSource.FileSystemEvent) -> DispatchSourceFileSystemObject? {
        let fd = open(p, O_EVTONLY)
        guard fd >= 0 else { return nil }
        let src = DispatchSource.makeFileSystemObjectSource(fileDescriptor: fd, eventMask: mask, queue: .main)
        src.setEventHandler { [weak self] in self?.fileChanged() }
        src.setCancelHandler { close(fd) }
        src.resume()
        return src
    }

    private var debounce: DispatchWorkItem?

    private func fileChanged() {
        debounce?.cancel()
        let work = DispatchWorkItem { [weak self] in
            guard let self else { return }
            self.armFileWatcher()                     // an atomic save replaced the file
            let now = FileManager.default.contents(atPath: self.realPath)
            if now != nil && now == self.lastWritten { return }   // our own write
            self.lastWritten = now
            engine_reload()
        }
        debounce = work
        DispatchQueue.main.asyncAfter(deadline: .now() + 0.25, execute: work)
    }
}
