// Settings panes that show and manage things: Keys, Apps, Advanced, About.
import AppKit
import SwiftUI
import UniformTypeIdentifiers

// MARK: - Keys

struct KeysPane: View {
    @Bindable var model: AppModel
    @Bindable private var s = SettingsState.shared

    var body: some View {
        _ = model.revision                      // bindings come from the engine: refresh after a reload
        let modes = Bindings.modes()
        let mode = modes.contains(s.keysMode) ? s.keysMode : (modes.first ?? "default")
        let rows = Bindings.rows(forMode: Bindings.modeIndex(mode))
        let groups = rows.reduce(into: [String]()) { if !$0.contains($1.group) { $0.append($1.group) } }
        return PaneFrame(model: model, pane: .shortcuts) {
            VStack(spacing: 0) {
                HStack {
                    Picker("Mode", selection: Binding(get: { mode }, set: { s.keysMode = $0 })) {
                        ForEach(modes, id: \.self) { Text(title($0)).tag($0) }
                    }
                    .modifier(ModePickerStyle(count: modes.count))
                    .labelsHidden()
                    .fixedSize()
                    Spacer(minLength: 0)
                }
                .padding(.horizontal, 26)
                .padding(.bottom, 4)

                Form {
                    if rows.isEmpty {
                        Section { Text("No keys are bound in this mode.").foregroundStyle(.secondary) }
                    }
                    ForEach(groups, id: \.self) { group in
                        Section(group) {
                            ForEach(rows.filter { $0.group == group }) { row in
                                HStack(spacing: 12) {
                                    KeyCaps(keys: row.keys)
                                    Spacer(minLength: 8)
                                    Text(row.action).foregroundStyle(.secondary)
                                }
                                .accessibilityElement(children: .combine)
                            }
                        }
                    }
                }
                .formStyle(.grouped)
                .frame(maxHeight: .infinity)

                Divider()
                VStack(alignment: .leading, spacing: 10) {
                    HStack(spacing: 6) {
                        Caption("Key bindings live in the config file, in i3 syntax. See Help › Customizing.")
                        Button("Open Help") { Windows.shared.show(.help) }
                            .buttonStyle(.link)
                            .font(.caption)
                        Spacer(minLength: 0)
                    }
                    HStack {
                        Button("Edit Config File…") { MenuActions.shared.openConfig() }
                        Button("Reveal in Finder") { MenuActions.shared.revealConfig() }
                        Button("Reload") { MenuActions.shared.reload() }
                        Spacer()
                    }
                }
                .padding(.horizontal, 26)
                .padding(.vertical, 12)
            }
        }
    }

    private func title(_ mode: String) -> String { mode == "default" ? "Global" : Bindings.title(ofMode: mode) }
}

// MARK: - Apps

struct AppsPane: View {
    @Bindable var model: AppModel
    @Bindable private var s = SettingsState.shared

    var body: some View {
        PaneFrame(model: model, pane: .apps) {
            VStack(alignment: .leading, spacing: 10) {
                Text("Turn i3-mouse off in these apps").font(.headline)
                Caption("While one of these apps is in front, every key goes to it, even the mouse mode shortcut. Useful for games and remote desktops.")

                VStack(spacing: 0) {
                    ZStack {
                        if model.excludeApps.isEmpty {
                            VStack(spacing: 6) {
                                Image(systemName: "app.dashed").font(.system(size: 26)).foregroundStyle(.tertiary)
                                Text("No apps yet").foregroundStyle(.secondary)
                                Caption("Click + to choose an app.")
                            }
                        } else {
                            List(model.excludeApps, id: \.self, selection: $s.selectedApp) { id in
                                AppRow(bundleID: id)
                            }
                            .listStyle(.plain)
                            .scrollContentBackground(.hidden)
                        }
                    }
                    .frame(maxWidth: .infinity, maxHeight: .infinity)
                    .background(Color(nsColor: .controlBackgroundColor))

                    Divider()
                    HStack(spacing: 0) {
                        Button { add() } label: { Image(systemName: "plus").frame(width: 28, height: 24) }
                            .help("Add an app")
                            .accessibilityLabel(Text("Add an app"))
                        Divider().frame(height: 14)
                        Button { remove() } label: { Image(systemName: "minus").frame(width: 28, height: 24) }
                            .disabled(s.selectedApp == nil)
                            .help("Remove the selected app")
                            .accessibilityLabel(Text("Remove the selected app"))
                        Spacer()
                    }
                    .buttonStyle(.borderless)
                    .padding(.horizontal, 2)
                    .background(.bar)
                }
                .clipShape(RoundedRectangle(cornerRadius: 8, style: .continuous))
                .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.primary.opacity(0.14)))
            }
            .padding(.horizontal, 26)
            .padding(.top, 4)
            .padding(.bottom, 22)
        }
    }

    private func add() {
        let panel = NSOpenPanel()
        panel.allowedContentTypes = [.application]
        panel.allowsMultipleSelection = true
        panel.canChooseDirectories = false
        panel.directoryURL = URL(fileURLWithPath: "/Applications")
        panel.prompt = "Add"
        panel.message = "Choose apps that should keep all their keys."
        guard panel.runModal() == .OK else { return }
        var apps = model.excludeApps
        for url in panel.urls {
            if let id = Bundle(url: url)?.bundleIdentifier, !apps.contains(id) { apps.append(id) }
        }
        if apps != model.excludeApps { model.excludeApps = apps }
    }

    private func remove() {
        guard let id = s.selectedApp else { return }
        model.excludeApps.removeAll { $0 == id }
        s.selectedApp = nil
    }
}

private struct AppRow: View {
    let bundleID: String

    var body: some View {
        let url = NSWorkspace.shared.urlForApplication(withBundleIdentifier: bundleID)
        HStack(spacing: 10) {
            if let url {
                Image(nsImage: NSWorkspace.shared.icon(forFile: url.path)).resizable().frame(width: 24, height: 24)
            } else {
                Image(systemName: "questionmark.app").font(.system(size: 20)).foregroundStyle(.secondary)
                    .frame(width: 24, height: 24)
            }
            VStack(alignment: .leading, spacing: 0) {
                Text(url.map { FileManager.default.displayName(atPath: $0.path).replacingOccurrences(of: ".app", with: "") } ?? bundleID)
                if url == nil { Caption("Not installed") }
            }
            Spacer()
        }
        .padding(.vertical, 2)
        .tag(bundleID)
    }
}

// MARK: - Advanced

struct AdvancedPane: View {
    @Bindable var model: AppModel
    @Bindable private var s = SettingsState.shared
    private let capture = KeyCapture.shared

    var body: some View {
        PaneFrame(model: model, pane: .advanced) {
            Form {
                configSection
                keyViewerSection
                permissionSection
                Section("Diagnostics") {
                    HStack {
                        Button("Copy Diagnostics") { MenuActions.shared.copyDiagnostics() }
                        Button("Open Log") { MenuActions.shared.openLog() }
                        Spacer()
                    }
                }
            }
            .formStyle(.grouped)
        }
        .onDisappear { KeyCapture.shared.stop() }
        .alert("Reset all settings?", isPresented: $s.confirmReset) {
            Button("Reset", role: .destructive) { model.store.resetToDefaults() }
            Button("Cancel", role: .cancel) {}
        } message: {
            Text("i3-mouse goes back to its built-in settings, including the key bindings. Your current file is kept next to it as config.bak.")
        }
    }

    // MARK: config file

    private var configSection: some View {
        Section("Config file") {
            Text(model.configPath.isEmpty ? "Built-in (no file yet)" : model.configPath)
                .font(model.configPath.isEmpty ? .body : .system(size: 12, design: .monospaced))
                .foregroundStyle(.secondary)
                .textSelection(.enabled)
                .lineLimit(2)
                .truncationMode(.middle)
            if !model.configError.isEmpty {
                HStack(alignment: .firstTextBaseline, spacing: 8) {
                    Image(systemName: "exclamationmark.triangle.fill").foregroundStyle(.red)
                    Text("Your config has an error: \(model.configError)  i3-mouse keeps the settings that last loaded until it is fixed.")
                        .foregroundStyle(.red)
                        .fixedSize(horizontal: false, vertical: true)
                }
                .font(.callout)
            }
            HStack {
                Button("Open") { MenuActions.shared.openConfig() }
                Button("Reveal in Finder") { MenuActions.shared.revealConfig() }
                Button("Reload") { MenuActions.shared.reload() }
                Spacer()
                Button("Reset All Settings…", role: .destructive) { s.confirmReset = true }
            }
        }
    }

    // MARK: key viewer

    private var keyViewerSection: some View {
        let events = Array(capture.events.prefix(6))
        return Section {
            ToggleRow(title: "Show keys as you press them",
                      caption: "To find out what your keyboard sends: modifiers, home-row mods and layers. i3-mouse itself is off while this is on.",
                      isOn: Binding(get: { capture.purpose == .viewing },
                                    set: { if $0 { KeyCapture.shared.view() } else { KeyCapture.shared.stop() } }))
            if capture.purpose == .viewing {
                VStack(alignment: .leading, spacing: 0) {
                    if events.isEmpty {
                        Text("Press a key…").foregroundStyle(.secondary)
                    }
                    ForEach(events) { e in
                        HStack(spacing: 10) {
                            Text(e.label).font(.system(size: 13, weight: .medium, design: .rounded)).frame(width: 92, alignment: .leading)
                            Text(e.down ? "down" : "up").frame(width: 40, alignment: .leading)
                            Text("keycode \(e.native)")
                            Spacer()
                        }
                        .font(.caption.monospacedDigit())
                        .foregroundStyle(e.down ? .primary : .secondary)
                        .frame(height: 21)
                    }
                    Spacer(minLength: 0)
                }
                .frame(height: 6 * 21, alignment: .topLeading)
            }
        } header: {
            Text("Key viewer")
        } footer: {
            Text("Hold J on a home-row-mods keyboard: Right ⇧ means holding J, K and L moves the pointer.")
        }
    }

    // MARK: permission

    private var permissionSection: some View {
        Section("Permission") {
            HStack(spacing: 8) {
                Circle().fill(model.trusted ? Color.green : Color.orange).frame(width: 9, height: 9)
                Text(model.trusted ? "i3-mouse can control the pointer" : "i3-mouse is not allowed to control the pointer")
                Spacer()
            }
            .accessibilityElement(children: .combine)
            HStack {
                Button("Open Privacy & Security") { app_open_permission_pane() }
                Button("Reset Permission") { Permission.reset() }
                Spacer()
            }
        }
    }
}

// MARK: - About

struct AboutPane: View {
    @Bindable var model: AppModel
    @Bindable private var updater = Updater.shared

    var body: some View {
        VStack(spacing: 6) {
            Spacer()
            LogoView(size: 96)
                .padding(.bottom, 8)
            Text("i3-mouse").font(.system(size: 26, weight: .semibold))
            Text("Version \(String(cString: app_version()))").foregroundStyle(.secondary)
            updates
                .padding(.top, 6)
            Text("Keyboard control of the pointer, the i3 way.")
                .padding(.top, 14)
            HStack(spacing: 10) {
                Button("Help") { Windows.shared.show(.help) }
                Button("Welcome Window") { Windows.shared.show(.welcome) }
            }
            .padding(.top, 14)
            Spacer()
            Text("Ideas from warpd, keynav and Vimium.")
                .font(.caption)
                .foregroundStyle(.secondary)
                .padding(.bottom, 24)
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity)
    }

    private var updates: some View {
        let busy = updater.working || updater.state == .checking
        return VStack(spacing: 10) {
            HStack(spacing: 6) {
                if busy { ProgressView().controlSize(.mini) }
                Text(updater.statusText)
                    .multilineTextAlignment(.center)
                    .fixedSize(horizontal: false, vertical: true)
            }
            .font(.callout)
            .foregroundStyle(.secondary)
            .frame(maxWidth: 440, minHeight: 18)
            HStack(spacing: 10) {
                Button("Check for Updates") { updater.check() }
                    .disabled(busy)
                if let v = updater.release?.version {
                    Button("Update to \(v)") { updater.install() }
                        .buttonStyle(.borderedProminent)
                        .disabled(busy)
                }
            }
            Toggle("Check for updates automatically", isOn: $updater.automatic)
                .toggleStyle(.checkbox)
                .font(.callout)
        }
    }
}

/// Segments while the modes fit, a menu when someone has made many.
private struct ModePickerStyle: ViewModifier {
    let count: Int
    func body(content: Content) -> some View {
        if count <= 5 { content.pickerStyle(.segmented) } else { content.pickerStyle(.menu) }
    }
}
