// Pieces shared by the panes of the Settings window: the view-local state
// (@State needs a macro plugin the Command Line Tools do not ship, so it lives
// in one small observable object), form rows, the pane frame with its
// "Restore Defaults" bar, and the desktop-like backdrop of the previews.
import AppKit
import SwiftUI

/// State that belongs to the window rather than to the config.
@Observable
final class SettingsState {
    static let shared = SettingsState()

    // General
    var recordingVariable = ""          // "$toggle", "$hints" while a shortcut is being recorded
    var shortcutMessage = ""
    var messageVariable = ""            // the shortcut the message is about

    // Hints
    var hintDraft = ""
    var hintDraftBase = ""              // the value when editing began

    // Keys
    var keysMode = "normal"

    // Apps
    var selectedApp: String?

    // Advanced
    var confirmReset = false
}

// MARK: - Form rows

/// A row of a grouped form: the title (and a caption under it) on the left, the control on the right.
struct FormRow<Control: View>: View {
    let title: String
    var caption: String?
    var captionColor: Color = .secondary
    @ViewBuilder var control: Control

    var body: some View {
        LabeledContent {
            control
        } label: {
            VStack(alignment: .leading, spacing: 2) {
                Text(title)
                if let caption {
                    Text(caption)
                        .font(.caption)
                        .foregroundStyle(captionColor)
                        .fixedSize(horizontal: false, vertical: true)
                }
            }
        }
    }
}

/// A slider with its value, with units, on the right.
struct SliderRow: View {
    let title: String
    var caption: String?
    @Binding var value: Double
    let range: ClosedRange<Double>
    var step = 1.0
    let format: (Double) -> String

    var body: some View {
        FormRow(title: title, caption: caption) {
            HStack(spacing: 10) {
                // rounded here, so the slider shows no tick marks
                Slider(value: Binding(get: { value },
                                      set: { value = ($0 / step).rounded() * step }),
                       in: range)
                    .frame(width: 190)
                    .accessibilityLabel(Text(title))
                Text(format(value))
                    .monospacedDigit()
                    .foregroundStyle(.secondary)
                    .frame(width: 82, alignment: .trailing)
            }
        }
    }
}

struct ToggleRow: View {
    let title: String
    var caption: String?
    @Binding var isOn: Bool

    var body: some View {
        FormRow(title: title, caption: caption) {
            Toggle(title, isOn: $isOn).labelsHidden().toggleStyle(.switch)
        }
    }
}

struct Caption: View {
    let text: String
    init(_ text: String) { self.text = text }
    var body: some View {
        Text(text)
            .font(.caption)
            .foregroundStyle(.secondary)
            .fixedSize(horizontal: false, vertical: true)
    }
}

func plain(_ v: Double) -> String { String(format: "%g", v) }

// MARK: - Pane frame

/// The title of the pane, its content, and a bar with "Restore Defaults" at the bottom right.
struct PaneFrame<Content: View>: View {
    @Bindable var model: AppModel
    let pane: SettingsPane
    var restoreTitle = "Restore Defaults"
    var restore: (() -> Void)?
    var showsError = true
    @ViewBuilder var content: Content

    var body: some View {
        VStack(spacing: 0) {
            Text(pane.title)
                .font(.title2.weight(.semibold))
                .frame(maxWidth: .infinity, alignment: .leading)
                .padding(.horizontal, 26)
                .padding(.top, 6)
                .padding(.bottom, 8)
            content
            if restore != nil || (showsError && !model.writeError.isEmpty) {
                Divider()
                HStack(alignment: .firstTextBaseline, spacing: 12) {
                    if showsError && !model.writeError.isEmpty {
                        Text(model.writeError)
                            .font(.caption)
                            .foregroundStyle(.red)
                            .lineLimit(2)
                    }
                    Spacer(minLength: 0)
                    if let restore {
                        Button(restoreTitle, action: restore)
                    }
                }
                .padding(.horizontal, 26)
                .padding(.vertical, 12)
            }
        }
        .frame(maxWidth: .infinity, maxHeight: .infinity, alignment: .top)
    }
}

// MARK: - Restoring defaults

extension AppModel {
    /// Writes the built-in value of one setting.
    func restore<T>(_ path: WritableKeyPath<SettingsValues, T>, _ key: String, _ format: @escaping (T) -> String) {
        setting(path, key, format).wrappedValue = SettingsValues.defaults[keyPath: path]
    }

    func restoreNumbers(_ items: [(WritableKeyPath<SettingsValues, Double>, String)]) {
        let d = SettingsValues.defaults
        for (path, key) in items { number(path, key).wrappedValue = d[keyPath: path] }
    }

    /// Writes the built-in colour exactly, without a round trip through NSColor.
    func restoreColor(_ path: WritableKeyPath<SettingsValues, UInt32>, _ key: String) {
        let v = SettingsValues.defaults[keyPath: path]
        values[keyPath: path] = v
        store.set("color " + key, [String(format: "#%08x", v)])
    }
}

// MARK: - Previews

/// Something like a desktop wallpaper, for the previews to sit on.
struct DesktopBackdrop: View {
    var body: some View {
        LinearGradient(colors: [Color(red: 0.16, green: 0.24, blue: 0.42),
                                Color(red: 0.42, green: 0.30, blue: 0.54),
                                Color(red: 0.80, green: 0.50, blue: 0.46)],
                       startPoint: .topLeading, endPoint: .bottomTrailing)
    }
}

/// A hint label as the overlay draws it: the typed letters in one colour, the rest in another.
struct HintLabel: View {
    let text: String
    var typed = 0
    let size: Double
    let values: SettingsValues

    var body: some View {
        HStack(spacing: 0) {
            ForEach(Array(text.enumerated()), id: \.offset) { i, ch in
                Text(String(ch).uppercased())
                    .foregroundStyle(Color(nsColor: rgbaColor(i < typed ? values.colorHintTyped : values.colorHintFg)))
            }
        }
        .font(.system(size: size, weight: .semibold, design: .monospaced))
        .padding(.horizontal, size * 0.4)
        .padding(.vertical, size * 0.2)
        .background(RoundedRectangle(cornerRadius: 4, style: .continuous)
            .fill(Color(nsColor: rgbaColor(values.colorHintBg))))
    }
}

// MARK: - Window events

/// Calls `onClose` when the window this view is in closes or stops being the key
/// window, or the app stops being active: a recorder or key viewer must never
/// keep listening behind the user's back.
struct WindowCloseWatcher: NSViewRepresentable {
    let onClose: () -> Void

    func makeNSView(context: Context) -> NSView { WatcherView(onClose) }
    func updateNSView(_ view: NSView, context: Context) {}

    final class WatcherView: NSView {
        private let onClose: () -> Void
        private var tokens: [NSObjectProtocol] = []

        init(_ onClose: @escaping () -> Void) {
            self.onClose = onClose
            super.init(frame: .zero)
        }
        required init?(coder: NSCoder) { fatalError() }

        override func viewDidMoveToWindow() {
            tokens.forEach(NotificationCenter.default.removeObserver)
            tokens = []
            guard let window else { return }
            let nc = NotificationCenter.default
            for (name, object) in [(NSWindow.willCloseNotification, window as AnyObject?),
                                   (NSWindow.didResignKeyNotification, window as AnyObject?),
                                   (NSApplication.didResignActiveNotification, nil)] {
                tokens.append(nc.addObserver(forName: name, object: object, queue: .main) { [weak self] _ in self?.onClose() })
            }
        }

        deinit { tokens.forEach(NotificationCenter.default.removeObserver) }
    }
}
