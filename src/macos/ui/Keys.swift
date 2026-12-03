// Keys, chords and bindings as people read them: "⌘M", "Space", "Move left".
import AppKit
import SwiftUI

enum Keys {
    /// The glyph or label printed on a key, for display.
    static func label(_ key: keyid) -> String {
        switch key {
        case KEY_RETURN: return "↩"
        case KEY_ESCAPE: return "esc"
        case KEY_TAB: return "⇥"
        case KEY_BACKSPACE: return "⌫"
        case KEY_DELETE: return "⌦"
        case KEY_SPACE: return "Space"
        case KEY_LEFT: return "←"
        case KEY_RIGHT: return "→"
        case KEY_UP: return "↑"
        case KEY_DOWN: return "↓"
        case KEY_HOME: return "↖"
        case KEY_END: return "↘"
        case KEY_PAGEUP: return "⇞"
        case KEY_PAGEDOWN: return "⇟"
        case KEY_CAPSLOCK: return "⇪"
        case KEY_LSHIFT: return "Left ⇧"
        case KEY_RSHIFT: return "Right ⇧"
        case KEY_LCTRL: return "Left ⌃"
        case KEY_RCTRL: return "Right ⌃"
        case KEY_LALT: return "Left ⌥"
        case KEY_RALT: return "Right ⌥"
        case KEY_LSUPER: return "Left ⌘"
        case KEY_RSUPER: return "Right ⌘"
        default:
            let ch = key_char(key)
            if ch != 0 { return String(UnicodeScalar(UInt8(bitPattern: ch))).uppercased() }
            return name(key)
        }
    }

    /// The name the config file uses ("m", "Return", "slash").
    static func name(_ key: keyid) -> String {
        guard let p = key_name(key) else { return "?" }
        return String(cString: p)
    }

    /// Modifier glyphs in Apple's order: ⌃ ⌥ ⇧ ⌘.
    static func modGlyphs(_ mods: UInt32) -> String {
        var s = ""
        if mods & UInt32(MOD_CTRL) != 0 { s += "⌃" }
        if mods & UInt32(MOD_ALT) != 0 { s += "⌥" }
        if mods & UInt32(MOD_SHIFT) != 0 { s += "⇧" }
        if mods & UInt32(MOD_SUPER) != 0 { s += "⌘" }
        return s
    }

    /// "⌘M", "⇧?" for Shift+slash reads better as "?".
    static func chord(_ key: keyid, _ mods: UInt32) -> String {
        let shift = UInt32(MOD_SHIFT)
        if mods & shift != 0, let shifted = shiftedSymbol(key) {
            return modGlyphs(mods & ~shift) + shifted
        }
        return modGlyphs(mods) + label(key)
    }

    /// The chord as the config file writes it: "Super+Shift+m".
    static func configChord(_ key: keyid, _ mods: UInt32) -> String {
        var parts: [String] = []
        if mods & UInt32(MOD_SUPER) != 0 { parts.append("Super") }
        if mods & UInt32(MOD_CTRL) != 0 { parts.append("Ctrl") }
        if mods & UInt32(MOD_ALT) != 0 { parts.append("Alt") }
        if mods & UInt32(MOD_SHIFT) != 0 { parts.append("Shift") }
        parts.append(name(key))
        return parts.joined(separator: "+")
    }

    private static func shiftedSymbol(_ key: keyid) -> String? {
        switch key {
        case KEY_SLASH: return "?"
        case KEY_1: return "!"
        case KEY_SEMICOLON: return ":"
        case KEY_EQUAL: return "+"
        case KEY_MINUS: return "_"
        default: return nil
        }
    }

    static func modifierName(_ bits: UInt32) -> String {
        switch bits {
        case 0: return "None"
        case UInt32(MOD_SHIFT): return "Shift"
        case UInt32(MOD_CTRL): return "Control"
        case UInt32(MOD_ALT): return "Option"
        case UInt32(MOD_SUPER): return "Command"
        default: return modGlyphs(bits)
        }
    }
}

// MARK: - Bindings for people

/// One line of a cheat sheet: every key that does the same thing, and what it does.
struct BindingRow: Identifiable, Hashable {
    var id: String { group + action }
    let keys: [String]          // display chords, e.g. ["H", "←"]
    let action: String          // "Move left"
    let group: String           // "Move", "Click", "Scroll", "Modes", "Other"
}

enum Bindings {
    static func modeName(_ c: UnsafePointer<config>, _ index: Int32) -> String {
        guard index >= 0, index < c.pointee.nmodes else { return "?" }
        return String(cString: c.field(\.modes, as: CChar.self) + Int(index) * 32)
    }

    static func modeIndex(_ name: String) -> Int32 {
        guard let c = engine_config() else { return -1 }
        return config_mode_index(c, name)
    }

    /// Friendly names for the modes of the default config.
    static func title(ofMode name: String) -> String {
        switch name {
        case "default": return "Typing"
        case "normal": return "Mouse mode"
        case "hint": return "Hint mode"
        case "grid": return "Grid mode"
        case "scroll": return "Scroll mode"
        default: return name.prefix(1).uppercased() + name.dropFirst()
        }
    }

    static func describe(_ cmd: command, _ c: UnsafePointer<config>) -> (String, String) {
        let dirs = ["left", "right", "up", "down"]
        let buttons = ["Left", "Right", "Middle"]
        let arg = Int(cmd.arg)
        switch cmd.type {
        case CMD_MODE:
            let m = modeName(c, cmd.arg)
            return m == "default" ? ("Back to typing", "Modes") : (title(ofMode: m), "Modes")
        case CMD_MOVE: return ("Move \(dirs[safe: arg] ?? "")", "Move")
        case CMD_SCROLL: return ("Scroll \(dirs[safe: arg] ?? "")", "Scroll")
        case CMD_SPEED: return (arg == Int(SPEED_FAST) ? "Faster while held" : "Slower while held", "Move")
        case CMD_CLICK: return ("\(buttons[safe: arg] ?? "Left") click", "Click")
        case CMD_DRAG: return ("Hold \((buttons[safe: arg] ?? "left").lowercased()) button (drag)", "Click")
        case CMD_CENTER: return ("Centre of the screen", "Move")
        case CMD_SCREEN: return (cmd.arg > 0 ? "Next display" : "Previous display", "Move")
        case CMD_GRID:
            let g = ["Keep the left half", "Keep the right half", "Keep the top half", "Keep the bottom half",
                     "Undo the last step", "Start over"]
            return (g[safe: arg] ?? "Grid", "Grid")
        case CMD_HINT: return ("Delete a typed letter", "Hints")
        case CMD_RELOAD: return ("Reload the config", "Other")
        case CMD_HELP: return ("Show these keys", "Other")
        case CMD_NOP: return ("Nothing", "Other")
        default: return ("", "Other")
        }
    }

    /// The bindings of one mode, keys that do the same merged into one row,
    /// in a stable order: Move, Click, Scroll, Grid, Hints, Modes, Other.
    static func rows(forMode mode: Int32) -> [BindingRow] {
        guard let c = engine_config() else { return [] }
        var order: [String] = []
        var keysFor: [String: [String]] = [:]
        var groupFor: [String: String] = [:]
        let binds = c.field(\.binds, as: binding.self)
        for i in 0..<Int(c.pointee.nbinds) {
            let b = binds[i]
            guard b.mode == mode, b.ncmds > 0 else { continue }
            var parts: [String] = []
            var group = "Other"
            for j in 0..<Int(b.ncmds) {
                let (text, g) = describe(b.cmd(j), c)
                if j == 0 { group = g }
                parts.append(j == 0 ? text : text.prefix(1).lowercased() + text.dropFirst())
            }
            let action = parts.joined(separator: ", then ")
            let key = group + "|" + action
            if keysFor[key] == nil { order.append(key); groupFor[key] = group }
            keysFor[key, default: []].append(Keys.chord(b.key, b.mods))
        }
        let groups = ["Move", "Click", "Scroll", "Grid", "Hints", "Modes", "Other"]
        return order
            .map { BindingRow(keys: keysFor[$0] ?? [], action: String($0.split(separator: "|", maxSplits: 1).last ?? ""),
                              group: groupFor[$0] ?? "Other") }
            .enumerated()
            .sorted { a, b in
                let ga = groups.firstIndex(of: a.element.group) ?? 99, gb = groups.firstIndex(of: b.element.group) ?? 99
                return ga != gb ? ga < gb : a.offset < b.offset
            }
            .map(\.element)
    }

    /// The chord in the default mode that enters `mode`, e.g. "⌘M" for "normal".
    static func activation(for mode: String) -> (key: keyid, mods: UInt32)? {
        guard let c = engine_config() else { return nil }
        let target = config_mode_index(c, mode)
        let binds = c.field(\.binds, as: binding.self)
        for i in 0..<Int(c.pointee.nbinds) where binds[i].mode == 0 && binds[i].ncmds > 0 {
            let first = binds[i].cmd(0)
            if first.type == CMD_MODE && first.arg == target { return (binds[i].key, binds[i].mods) }
        }
        return nil
    }

    /// Every mode name in the config, the default mode first.
    static func modes() -> [String] {
        guard let c = engine_config() else { return [] }
        return (0..<c.pointee.nmodes).map { modeName(c, $0) }
    }
}

extension Array {
    subscript(safe i: Int) -> Element? { indices.contains(i) ? self[i] : nil }
}

// C arrays inside structs come into Swift as huge tuples; read them in place instead.
extension UnsafePointer where Pointee == config {
    func field<T, E>(_ path: KeyPath<config, T>, as: E.Type) -> UnsafePointer<E> {
        UnsafeRawPointer(self).advanced(by: MemoryLayout<config>.offset(of: path)!).assumingMemoryBound(to: E.self)
    }
    func string<T>(_ path: KeyPath<config, T>) -> String { String(cString: field(path, as: CChar.self)) }
}

extension binding {
    func cmd(_ i: Int) -> command {
        var copy = cmds
        return withUnsafeBytes(of: &copy) { $0.load(fromByteOffset: i * MemoryLayout<command>.stride, as: command.self) }
    }
}

// MARK: - Keycap

/// A key as a small cap: "⌘M" becomes ⌘ M on separate caps when `split`.
struct KeyCap: View {
    let text: String
    var prominent = false

    var body: some View {
        Text(text)
            .font(.system(size: 12, weight: .medium, design: .rounded))
            .monospacedDigit()
            .lineLimit(1)
            .padding(.horizontal, 6)
            .frame(minWidth: 22, minHeight: 20)
            .background(
                RoundedRectangle(cornerRadius: 5, style: .continuous)
                    .fill(prominent ? Brand.tealColor.opacity(0.18) : Color.primary.opacity(0.07))
            )
            .overlay(
                RoundedRectangle(cornerRadius: 5, style: .continuous)
                    .strokeBorder(prominent ? Brand.tealColor.opacity(0.6) : Color.primary.opacity(0.16), lineWidth: 1)
            )
            .accessibilityLabel(Text(text))
    }
}

/// Several chords side by side, for one row of a cheat sheet.
struct KeyCaps: View {
    let keys: [String]
    var body: some View {
        HStack(spacing: 4) {
            ForEach(Array(keys.enumerated()), id: \.offset) { _, k in KeyCap(text: k) }
        }
    }
}
