// First launch, and whenever the permission is missing: one card to get the
// Accessibility permission, one to try the keys, and the login item switch.
import AppKit
import SwiftUI

struct WelcomeView: View {
    @Bindable var model: AppModel

    var body: some View {
        VStack(spacing: 0) {
            VStack(spacing: 10) {
                LogoView(size: 76)
                Text("Welcome to i3-mouse")
                    .font(.system(size: 22, weight: .semibold))
                Text("Move the pointer, click, scroll and drag without leaving the keyboard.")
                    .font(.callout)
                    .foregroundStyle(.secondary)
                    .multilineTextAlignment(.center)
            }
            .padding(.top, 34)
            .padding(.bottom, 22)

            VStack(spacing: 12) {
                PermissionCard(model: model)
                TryCard(model: model)
            }
            .padding(.horizontal, 28)

            Spacer(minLength: 16)

            HStack {
                Toggle("Open at login", isOn: Binding(get: { model.launchAtLogin }, set: { model.launchAtLogin = $0 }))
                    .toggleStyle(.checkbox)
                Spacer()
                Button("Show Help") { Windows.shared.show(.help) }
                Button(model.trusted ? "Done" : "Later") { Windows.shared.close(.welcome) }
                    .keyboardShortcut(.defaultAction)
            }
            .padding(.horizontal, 28)
            .padding(.bottom, 22)
        }
        .frame(width: 560, height: 600)
    }
}

private struct StepCard<Content: View>: View {
    let number: Int
    let title: String
    let done: Bool
    @ViewBuilder var content: Content

    var body: some View {
        HStack(alignment: .top, spacing: 14) {
            ZStack {
                Circle()
                    .fill(done ? Brand.tealColor : Color.primary.opacity(0.08))
                    .frame(width: 26, height: 26)
                if done {
                    Image(systemName: "checkmark").font(.system(size: 12, weight: .bold)).foregroundStyle(.white)
                } else {
                    Text("\(number)").font(.system(size: 13, weight: .semibold)).foregroundStyle(.secondary)
                }
            }
            VStack(alignment: .leading, spacing: 8) {
                Text(title).font(.headline)
                content
            }
            Spacer(minLength: 0)
        }
        .padding(16)
        .background(RoundedRectangle(cornerRadius: 12, style: .continuous).fill(Color.primary.opacity(0.045)))
        .overlay(RoundedRectangle(cornerRadius: 12, style: .continuous).strokeBorder(Color.primary.opacity(0.08)))
    }
}

private struct PermissionCard: View {
    @Bindable var model: AppModel
    var body: some View {
        StepCard(number: 1, title: model.trusted ? "i3-mouse can control the pointer" : "Allow i3-mouse to control the pointer",
                 done: model.trusted) {
            if model.trusted {
                Text("The Accessibility permission is on. You can change it any time in System Settings.")
                    .font(.callout).foregroundStyle(.secondary)
            } else {
                Text("Turn on **i3-mouse** in System Settings › Privacy & Security › **Accessibility** (called *Device Control and Data Access* on macOS 27). This window moves on by itself.")
                    .font(.callout).foregroundStyle(.secondary)
                    .fixedSize(horizontal: false, vertical: true)
                HStack(spacing: 10) {
                    Button("Open System Settings") { app_request_permission() }
                        .buttonStyle(.borderedProminent)
                        .tint(Brand.tealColor)
                    ProgressView().controlSize(.small)
                    Text("Waiting…").font(.caption).foregroundStyle(.secondary)
                }
                DisclosureGroup("Switched on, but still waiting?") {
                    VStack(alignment: .leading, spacing: 6) {
                        Text("macOS can keep an old entry from an earlier copy of the app. Reset it, then turn i3-mouse on again.")
                            .font(.caption).foregroundStyle(.secondary)
                            .fixedSize(horizontal: false, vertical: true)
                        Button("Reset Permission") { Permission.reset() }
                            .controlSize(.small)
                    }
                    .padding(.top, 4)
                }
                .font(.caption)
            }
        }
    }
}

private struct TryCard: View {
    @Bindable var model: AppModel
    var body: some View {
        let toggle = model.activation("normal") ?? "⌘M"
        StepCard(number: 2, title: "Try it", done: false) {
            VStack(alignment: .leading, spacing: 7) {
                step([toggle], "mouse mode: a ring circles the pointer")
                step(["H", "J", "K", "L"], "move it; hold \(Keys.modGlyphs(model.values.fastModifier)) for faster, \(Keys.modGlyphs(model.values.slowModifier)) for slower")
                step(["Space"], "click; F shows labels to jump anywhere")
                step(["?"], "every key of the mode you are in")
                step(["esc"], "back to typing")
            }
            .opacity(model.trusted ? 1 : 0.72)
        }
    }

    private func step(_ keys: [String], _ text: String) -> some View {
        HStack(spacing: 8) {
            KeyCaps(keys: keys).frame(minWidth: 124, alignment: .leading)
            Text(text).font(.callout).foregroundStyle(.secondary)
        }
    }
}

enum Permission {
    /// Forgets the Accessibility entries for this app, then asks again.
    static func reset() {
        let id = Bundle.main.bundleIdentifier ?? "local.i3mouse"
        let p = Process()
        p.executableURL = URL(fileURLWithPath: "/usr/bin/tccutil")
        p.arguments = ["reset", "Accessibility", id]
        try? p.run()
        p.waitUntilExit()
        app_request_permission()
    }
}
