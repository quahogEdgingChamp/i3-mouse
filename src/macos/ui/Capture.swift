// Reading keys for the shortcut recorder and the key viewer. While capturing,
// the backend sends every key here instead of to the engine (app_capture_keys),
// as physical key ids, so a recorded chord works in every keyboard layout.
import AppKit
import Observation

/// One key event as the key viewer shows it.
struct KeyEventInfo: Identifiable, Equatable {
    let id = UUID()
    let key: keyid
    let mods: UInt32
    let down: Bool
    let native: Int32
    var label: String {
        key == KEY_NONE ? "keycode \(native)" : (key_is_modifier(key) ? Keys.label(key) : Keys.chord(key, mods))
    }
}

@Observable
final class KeyCapture {
    static let shared = KeyCapture()

    enum Purpose { case none, recording, viewing }
    private(set) var purpose: Purpose = .none
    /// Recent events, newest first (viewing).
    private(set) var events: [KeyEventInfo] = []
    private var onChord: ((keyid, UInt32) -> Void)?

    private init() {
        // never keep listening once the user is in another app
        NotificationCenter.default.addObserver(forName: NSApplication.didResignActiveNotification, object: nil,
                                               queue: .main) { _ in KeyCapture.shared.stop() }
    }

    /// Records one chord: the first non-modifier key pressed. Esc alone cancels.
    func record(_ done: @escaping (keyid, UInt32) -> Void) {
        onChord = done
        purpose = .recording
        app_capture_keys(captureCallback, true)
    }

    /// Shows every key and modifier as it is pressed, without keeping them from apps.
    func view() {
        events = []
        purpose = .viewing
        app_capture_keys(captureCallback, false)
    }

    func stop() {
        guard purpose != .none else { return }
        purpose = .none
        onChord = nil
        app_capture_keys(nil, false)
    }

    fileprivate func received(_ key: keyid, _ mods: UInt32, _ down: Bool, _ native: Int32) {
        switch purpose {
        case .viewing:
            events.insert(KeyEventInfo(key: key, mods: mods, down: down, native: native), at: 0)
            if events.count > 12 { events.removeLast(events.count - 12) }
        case .recording:
            guard down, key != KEY_NONE, !key_is_modifier(key) else { return }
            let done = onChord
            stop()
            if key == KEY_ESCAPE && mods == 0 { return }
            done?(key, mods)
        case .none:
            break
        }
    }
}

private let captureCallback: app_key_fn = { key, mods, down, native in
    KeyCapture.shared.received(key, mods, down, native)
}
