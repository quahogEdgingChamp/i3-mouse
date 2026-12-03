// Settings panes that edit values: General, Movement, Scrolling, Hints, Appearance.
import AppKit
import ServiceManagement
import SwiftUI

// MARK: - General

struct GeneralPane: View {
    @Bindable var model: AppModel
    @Bindable private var s = SettingsState.shared

    var body: some View {
        PaneFrame(model: model, pane: .general, restore: restore) {
            Form {
                Section("Status") { statusRows }
                Section("Shortcuts") {
                    ShortcutRow(model: model, title: "Mouse mode", variable: "$toggle", mode: "normal")
                    ShortcutRow(model: model, title: "Hint mode", variable: "$hints", mode: "hint")
                }
                Section("Behaviour") { behaviourRows }
                Section("App") { appRows }
            }
            .formStyle(.grouped)
        }
    }

    private func restore() {
        model.restore(\.hintThen, "hint_then") { $0 }
        model.restore(\.hintClick, "hint_click") { $0 ? "yes" : "no" }
        model.restoreNumbers([(\.idleTimeout, "idle_timeout")])
    }

    // MARK: status

    private var status: (text: String, color: Color) {
        if !model.trusted { return ("Needs permission", .orange) }
        if model.paused { return ("Paused", .gray) }
        if model.secureInput {
            let owner = model.secureInputOwner
            return (owner.isEmpty ? "Secure Input is on" : "Secure Input is on in \(owner)", .orange)
        }
        return ("Ready", .green)
    }

    @ViewBuilder private var statusRows: some View {
        let st = status
        HStack(spacing: 8) {
            Circle().fill(st.color).frame(width: 9, height: 9)
            Text(st.text)
            Spacer()
            if !model.trusted {
                Button("Allow…") { Windows.shared.show(.welcome) }
            }
        }
        .accessibilityElement(children: .combine)
        ToggleRow(title: "Pause i3-mouse", caption: "While paused, every key goes to the apps.",
                  isOn: Binding(get: { model.paused },
                                set: { app_set_paused($0); model.refresh() }))
    }

    // MARK: behaviour

    private var hintThenOptions: [String] {
        var o = ["normal", "default"]
        if !o.contains(model.values.hintThen) { o.append(model.values.hintThen) }
        return o
    }

    private func hintThenTitle(_ mode: String) -> String {
        switch mode {
        case "normal": return "Stay in mouse mode"
        case "default": return "Back to typing"
        default: return "Go to " + Bindings.title(ofMode: mode).lowercased()
        }
    }

    private var idleOptions: [Double] {
        var o: [Double] = [0, 10, 30, 60, 300]
        if !o.contains(model.values.idleTimeout) { o.append(model.values.idleTimeout); o.sort() }
        return o
    }

    private func idleTitle(_ secs: Double) -> String {
        switch secs {
        case 0: return "Never"
        case 60: return "After 1 minute"
        case let x where x >= 120 && x.truncatingRemainder(dividingBy: 60) == 0: return "After \(Int(x / 60)) minutes"
        default: return "After \(plain(secs)) seconds"
        }
    }

    @ViewBuilder private var behaviourRows: some View {
        FormRow(title: "After choosing a hint") {
            Picker("After choosing a hint", selection: model.setting(\.hintThen, "hint_then") { $0 }) {
                ForEach(hintThenOptions, id: \.self) { Text(hintThenTitle($0)).tag($0) }
            }
            .labelsHidden()
            .fixedSize()
        }
        ToggleRow(title: "Click where the hint lands", isOn: model.flag(\.hintClick, "hint_click"))
        FormRow(title: "Leave mouse mode when idle") {
            Picker("Leave mouse mode when idle", selection: model.number(\.idleTimeout, "idle_timeout")) {
                ForEach(idleOptions, id: \.self) { Text(idleTitle($0)).tag($0) }
            }
            .labelsHidden()
            .fixedSize()
        }
    }

    // MARK: app

    @ViewBuilder private var appRows: some View {
        ToggleRow(title: "Open at login",
                  isOn: Binding(get: { model.launchAtLogin }, set: { model.launchAtLogin = $0 }))
        if model.launchAtLoginNeedsApproval {
            HStack {
                Text("macOS needs your approval to open i3-mouse at login.")
                    .font(.caption).foregroundStyle(.secondary)
                Spacer()
                Button("Open Login Items") { SMAppService.openSystemSettingsLoginItems() }
            }
        }
        ToggleRow(title: "Show in menu bar", caption: "When hidden, open i3-mouse again from Spotlight to get here.",
                  isOn: $model.showMenuBarIcon)
        ToggleRow(title: "Show the mode name in the menu bar", isOn: $model.showModeName)
        ToggleRow(title: "Show the keys when a mode starts", isOn: $model.cheatSheetOnEnter)
    }
}

/// Records a chord for `set $toggle` / `set $hints`.
private struct ShortcutRow: View {
    @Bindable var model: AppModel
    let title: String
    let variable: String
    let mode: String
    @Bindable private var s = SettingsState.shared

    private var recording: Bool { s.recordingVariable == variable && KeyCapture.shared.purpose == .recording }

    var body: some View {
        let editable = model.canEditShortcut(variable)
        let chord = model.activation(mode)
        let message = s.messageVariable == variable ? s.shortcutMessage : ""
        FormRow(title: title,
                caption: !message.isEmpty ? message : editable ? nil : "Set in your config file",
                captionColor: message.isEmpty ? .secondary : .orange) {
            if editable {
                Button(action: toggleRecording) {
                    if recording {
                        Text("Type a shortcut… (esc cancels)").foregroundStyle(Brand.tealColor)
                    } else if let chord {
                        Text(chord).font(.system(size: 13, weight: .medium, design: .rounded))
                    } else {
                        Text("Not set").foregroundStyle(.secondary)
                    }
                }
                .buttonStyle(.bordered)
                .help("Click, then press the new shortcut")
                .accessibilityLabel(Text(title))
                .accessibilityValue(Text(recording ? "Recording" : chord ?? "Not set"))
            } else if let chord {
                KeyCap(text: chord)
            } else {
                Text("Not set").foregroundStyle(.secondary)
            }
        }
    }

    private func toggleRecording() {
        if recording { KeyCapture.shared.stop(); return }
        s.messageVariable = variable
        guard model.trusted else {
            s.shortcutMessage = "Allow i3-mouse in Privacy & Security first; until then it cannot see keys."
            return
        }
        s.shortcutMessage = ""
        s.recordingVariable = variable
        let variable = variable
        let otherMode = variable == "$toggle" ? "hint" : "normal"
        KeyCapture.shared.record { key, mods in
            let state = SettingsState.shared
            if let problem = ShortcutRules.problem(key: key, mods: mods, otherMode: otherMode) {
                state.shortcutMessage = problem
                return
            }
            state.shortcutMessage = ""
            AppModel.shared.setShortcut(variable, key: key, mods: mods)
        }
    }
}

/// What a mode shortcut may be: it fires everywhere, so it must not type text,
/// steal a system shortcut, or clash with the other mode shortcut.
enum ShortcutRules {
    static func problem(key: keyid, mods: UInt32, otherMode: String) -> String? {
        let isFunctionKey = key.rawValue >= KEY_F1.rawValue && key.rawValue <= KEY_F12.rawValue
        let cmd = UInt32(MOD_SUPER), ctrl = UInt32(MOD_CTRL), alt = UInt32(MOD_ALT)
        if mods & (cmd | ctrl) == 0 && !isFunctionKey {
            return "Use ⌘ or ⌃ in it (⌥ and ⇧ alone type characters), or an F key."
        }
        let reserved: [(UInt32, keyid)] = [
            (cmd, KEY_Q), (cmd, KEY_W), (cmd, KEY_TAB), (cmd, KEY_SPACE), (cmd, KEY_C), (cmd, KEY_V),
            (cmd, KEY_X), (cmd, KEY_Z), (cmd, KEY_A), (cmd, KEY_H), (cmd, KEY_GRAVE), (cmd, KEY_COMMA),
            (ctrl, KEY_SPACE), (ctrl | alt, KEY_SPACE),
        ]
        if reserved.contains(where: { $0.0 == mods && $0.1 == key }) {
            return "\(Keys.chord(key, mods)) belongs to macOS or every app. Pick another."
        }
        if let other = Bindings.activation(for: otherMode), other.key == key, other.mods == mods {
            return "\(Keys.chord(key, mods)) already starts \(otherMode == "hint" ? "hint" : "mouse") mode."
        }
        return nil
    }
}

// MARK: - Movement

struct MovementPane: View {
    @Bindable var model: AppModel

    private static let modifiers: [UInt32] = [UInt32(MOD_SHIFT), UInt32(MOD_ALT), UInt32(MOD_CTRL), UInt32(MOD_SUPER), 0]

    var body: some View {
        PaneFrame(model: model, pane: .movement, restore: restore) {
            Form {
                Section {
                    SliderRow(title: "Speed",
                              caption: model.values.speed > model.values.maxSpeed
                                  ? "Above the top speed, so the top speed applies." : "How fast the pointer starts moving.",
                              value: model.number(\.speed, "speed"), range: 50...1500, step: 10) { "\(Int($0)) pt/s" }
                    SliderRow(title: "Top speed", caption: "The fastest it gets while a key is held.",
                              value: model.number(\.maxSpeed, "max_speed"), range: 200...6000, step: 50) { "\(Int($0)) pt/s" }
                    SliderRow(title: "Acceleration", caption: "How quickly it gets from speed to top speed.",
                              value: model.number(\.acceleration, "acceleration"), range: 0...10000, step: 100) { "\(Int($0)) pt/s²" }
                    SliderRow(title: "Tap step", caption: "A quick tap always moves at least this far.",
                              value: model.number(\.step, "step"), range: 1...100) { "\(Int($0)) pt" }
                }
                Section {
                    FormRow(title: "Hold for faster") { modifierPicker("Hold for faster", model.modifier(\.fastModifier, "fast_modifier")) }
                    SliderRow(title: "Faster by", value: model.number(\.fastMultiplier, "fast_multiplier"),
                              range: 1...10, step: 0.5) { "×" + plain($0) }
                    FormRow(title: "Hold for slower") { modifierPicker("Hold for slower", model.modifier(\.slowModifier, "slow_modifier")) }
                    SliderRow(title: "Slower by", value: model.number(\.slowMultiplier, "slow_multiplier"),
                              range: 0.05...1, step: 0.05) { "×" + plain($0) }
                } header: {
                    Text("Speed keys")
                } footer: {
                    Text("On a Corne with home-row mods, F is Shift and D is Option.")
                }
            }
            .formStyle(.grouped)
        }
    }

    private func modifierPicker(_ label: String, _ selection: Binding<UInt32>) -> some View {
        var options = Self.modifiers
        if !options.contains(selection.wrappedValue) { options.append(selection.wrappedValue) }
        return Picker(label, selection: selection) {
            ForEach(options, id: \.self) { Text(Keys.modifierName($0)).tag($0) }
        }
        .labelsHidden()
        .fixedSize()
    }

    private func restore() {
        model.restoreNumbers([(\.speed, "speed"), (\.maxSpeed, "max_speed"), (\.acceleration, "acceleration"),
                              (\.step, "step"), (\.fastMultiplier, "fast_multiplier"),
                              (\.slowMultiplier, "slow_multiplier")])
        let d = SettingsValues.defaults
        model.modifier(\.fastModifier, "fast_modifier").wrappedValue = d.fastModifier
        model.modifier(\.slowModifier, "slow_modifier").wrappedValue = d.slowModifier
    }
}

// MARK: - Scrolling

struct ScrollingPane: View {
    @Bindable var model: AppModel

    var body: some View {
        PaneFrame(model: model, pane: .scrolling, restore: restore) {
            Form {
                Section {
                    SliderRow(title: "Speed", caption: "How fast the page moves when a scroll key goes down.",
                              value: model.number(\.scrollSpeed, "scroll_speed"), range: 100...4000, step: 50) { "\(Int($0)) pt/s" }
                    SliderRow(title: "Top speed",
                              value: model.number(\.scrollMaxSpeed, "scroll_max_speed"), range: 500...10000, step: 100) { "\(Int($0)) pt/s" }
                    SliderRow(title: "Acceleration",
                              value: model.number(\.scrollAcceleration, "scroll_acceleration"), range: 0...20000, step: 100) { "\(Int($0)) pt/s²" }
                    SliderRow(title: "Tap step", caption: "A quick tap always scrolls at least this far.",
                              value: model.number(\.scrollStep, "scroll_step"), range: 5...200, step: 5) { "\(Int($0)) pt" }
                }
                Section {
                    ToggleRow(title: "Reverse direction", caption: "Swaps the scroll directions: the key that scrolled down now scrolls up.",
                              isOn: model.flag(\.scrollInvert, "scroll_invert"))
                }
            }
            .formStyle(.grouped)
        }
    }

    private func restore() {
        model.restoreNumbers([(\.scrollSpeed, "scroll_speed"), (\.scrollMaxSpeed, "scroll_max_speed"),
                              (\.scrollAcceleration, "scroll_acceleration"), (\.scrollStep, "scroll_step")])
        model.restore(\.scrollInvert, "scroll_invert") { $0 ? "yes" : "no" }
    }
}

// MARK: - Hints

struct HintsPane: View {
    @Bindable var model: AppModel
    @Bindable private var s = SettingsState.shared
    @FocusState private var charsFocused: Bool

    var body: some View {
        PaneFrame(model: model, pane: .hints, restore: restore, showsError: false) {
            Form {
                Section {
                    FormRow(title: "Characters",
                            caption: "The letters hints are made of. Put the easiest keys first; each may appear once.") {
                        TextField("Characters", text: Binding(get: { charsFocused ? s.hintDraft : model.values.hintChars },
                                                              set: { s.hintDraft = $0 }))
                            .labelsHidden()
                            .textFieldStyle(.roundedBorder)
                            .font(.system(size: 13, design: .monospaced))
                            .multilineTextAlignment(.leading)
                            .autocorrectionDisabled()
                            .frame(width: 270)
                            .focused($charsFocused)
                            .onSubmit(commit)
                    }
                    if !model.writeError.isEmpty {
                        Text(model.writeError).font(.caption).foregroundStyle(.red)
                    }
                    SliderRow(title: "Spacing", caption: "Distance between hints. It grows so labels stay two letters.",
                              value: model.number(\.hintSpacing, "hint_spacing"), range: 30...200, step: 5) { "\(Int($0)) pt" }
                    SliderRow(title: "Label size", value: model.number(\.hintFontSize, "hint_font_size"),
                              range: 9...28) { "\(Int($0)) pt" }
                }
                Section("Preview") { preview }
            }
            .formStyle(.grouped)
        }
        .onChange(of: charsFocused) { _, focused in
            if focused {
                s.hintDraft = model.values.hintChars
                s.hintDraftBase = s.hintDraft
            } else {
                commit()
            }
        }
        .onDisappear { if charsFocused { commit() } }
    }

    private func commit() {
        // only what was typed here: a Restore or an edit in the file meanwhile wins
        guard s.hintDraft != s.hintDraftBase else { return }
        let text = s.hintDraft.trimmingCharacters(in: .whitespaces).lowercased()
        s.hintDraftBase = s.hintDraft
        guard !text.isEmpty, text != model.values.hintChars else { return }
        model.setting(\.hintChars, "hint_chars") { $0 }.wrappedValue = text
    }

    private func restore() {
        s.hintDraft = SettingsValues.defaults.hintChars
        s.hintDraftBase = s.hintDraft
        charsFocused = false
        model.restore(\.hintChars, "hint_chars") { $0 }
        model.restoreNumbers([(\.hintSpacing, "hint_spacing"), (\.hintFontSize, "hint_font_size")])
    }

    private var preview: some View {
        let v = model.values
        let chars = Array(v.hintChars.uppercased())
        let a = String(chars.first ?? "A")
        let others = (1..<4).map { String(chars[safe: $0] ?? "S") }
        return ZStack {
            DesktopBackdrop()
            HStack(spacing: max(10, v.hintSpacing * 0.5)) {
                ForEach(others.indices, id: \.self) { i in
                    HintLabel(text: a + others[i], typed: 1, size: v.hintFontSize, values: v)
                }
            }
        }
        .frame(height: 74)
        .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(Text("Preview of hint labels"))
    }
}

// MARK: - Appearance

struct AppearancePane: View {
    @Bindable var model: AppModel

    var body: some View {
        PaneFrame(model: model, pane: .appearance, restore: restore) {
            VStack(spacing: 0) {
                AppearancePreview(values: model.values)
                    .padding(.horizontal, 26)
                    .padding(.bottom, 4)
                Form {
                    Section("Pointer ring") {
                        ColorPicker("Ring", selection: model.color(\.colorIndicator, "indicator"), supportsOpacity: true)
                        ColorPicker("Ring while dragging", selection: model.color(\.colorIndicatorDrag, "indicator_drag"),
                                    supportsOpacity: true)
                        SliderRow(title: "Ring size", value: model.number(\.indicatorSize, "indicator_size"),
                                  range: 10...60) { "\(Int($0)) pt" }
                    }
                    Section("Hint labels") {
                        ColorPicker("Hint background", selection: model.color(\.colorHintBg, "hint_bg"), supportsOpacity: true)
                        ColorPicker("Hint text", selection: model.color(\.colorHintFg, "hint_fg"), supportsOpacity: true)
                        ColorPicker("Typed letters", selection: model.color(\.colorHintTyped, "hint_typed"), supportsOpacity: true)
                    }
                    Section("Grid") {
                        ColorPicker("Grid", selection: model.color(\.colorGrid, "grid"), supportsOpacity: true)
                    }
                }
                .formStyle(.grouped)
            }
        }
    }

    private func restore() {
        model.restoreColor(\.colorIndicator, "indicator")
        model.restoreColor(\.colorIndicatorDrag, "indicator_drag")
        model.restoreColor(\.colorHintBg, "hint_bg")
        model.restoreColor(\.colorHintFg, "hint_fg")
        model.restoreColor(\.colorHintTyped, "hint_typed")
        model.restoreColor(\.colorGrid, "grid")
        model.restoreNumbers([(\.indicatorSize, "indicator_size")])
    }
}

/// What the overlay looks like with the chosen colours, on a stand-in desktop. Does not scroll.
private struct AppearancePreview: View {
    let values: SettingsValues

    var body: some View {
        let v = values
        let ring = Color(nsColor: rgbaColor(v.colorIndicator))
        let drag = Color(nsColor: rgbaColor(v.colorIndicatorDrag))
        let grid = Color(nsColor: rgbaColor(v.colorGrid))
        ZStack {
            DesktopBackdrop()
            HStack(spacing: 0) {
                stage("Pointer") {
                    ZStack {
                        Circle().strokeBorder(ring, lineWidth: 2.5).frame(width: v.indicatorSize, height: v.indicatorSize)
                        pointer
                    }
                }
                stage("Dragging") {
                    ZStack {
                        Circle().fill(drag.opacity(0.35)).frame(width: v.indicatorSize, height: v.indicatorSize)
                        Circle().strokeBorder(drag, lineWidth: 2.5).frame(width: v.indicatorSize, height: v.indicatorSize)
                        pointer
                    }
                }
                stage("Hints") {
                    HStack(spacing: 5) {
                        ForEach(["AS", "AD", "AF"], id: \.self) {
                            HintLabel(text: $0, typed: 1, size: min(v.hintFontSize, 15), values: v)
                        }
                    }
                }
                stage("Grid") {
                    ZStack {
                        Rectangle().strokeBorder(grid, lineWidth: 1.5)
                        Path { p in
                            p.move(to: CGPoint(x: 35, y: 0)); p.addLine(to: CGPoint(x: 35, y: 50))
                            p.move(to: CGPoint(x: 0, y: 25)); p.addLine(to: CGPoint(x: 70, y: 25))
                        }
                        .stroke(grid, lineWidth: 1)
                    }
                    .frame(width: 70, height: 50)
                }
            }
            .padding(.horizontal, 6)
        }
        .frame(height: 148)
        .clipShape(RoundedRectangle(cornerRadius: 12, style: .continuous))
        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.primary.opacity(0.12)))
        .accessibilityElement(children: .ignore)
        .accessibilityLabel(Text("Preview of the pointer ring, hint labels and grid"))
    }

    private var pointer: some View {
        Image(systemName: "cursorarrow")
            .font(.system(size: 17))
            .foregroundStyle(.white)
            .shadow(color: .black.opacity(0.5), radius: 1.5)
            .offset(x: 5, y: 6)
    }

    private func stage<C: View>(_ title: String, @ViewBuilder _ content: () -> C) -> some View {
        VStack(spacing: 10) {
            content().frame(height: 76)
            Text(title)
                .font(.caption.weight(.medium))
                .foregroundStyle(.white.opacity(0.8))
        }
        .frame(maxWidth: .infinity)
    }
}
