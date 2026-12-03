// i3-mouse --render-ui DIR: draws every window offscreen into PNG files, in
// light and dark, for checking a layout without clicking through the app and
// for the screenshots in docs/.
import AppKit
import SwiftUI

@_cdecl("ui_render")
public func ui_render(_ dirPtr: UnsafePointer<CChar>) {
    let dir = String(cString: dirPtr)
    _ = NSApplication.shared
    NSApp.setActivationPolicy(.accessory)
    try? FileManager.default.createDirectory(atPath: dir, withIntermediateDirectories: true)
    let model = AppModel.shared
    model.refresh()
    // show the app as it looks once set up (this process runs no key tap)
    let setUp = { model.trusted = true }
    setUp()

    func save(_ name: String, _ view: some View, _ size: NSSize, transparent: Bool = false) {
        for (suffix, appearance) in [("light", NSAppearance(named: .aqua)!), ("dark", NSAppearance(named: .darkAqua)!)] {
            let window = NSWindow(contentRect: NSRect(origin: .zero, size: size), styleMask: [.titled, .fullSizeContentView],
                                  backing: .buffered, defer: false)
            window.appearance = appearance
            window.titlebarAppearsTransparent = true
            if transparent {
                window.isOpaque = false
                window.backgroundColor = .clear
            }
            let host = NSHostingView(rootView: view.frame(width: size.width, height: size.height)
                .background(transparent ? Color.clear : Color(nsColor: .windowBackgroundColor)))
            host.frame = NSRect(origin: .zero, size: size)
            window.contentView = host
            host.layoutSubtreeIfNeeded()
            RunLoop.main.run(until: Date().addingTimeInterval(0.05))   // let SwiftUI settle
            host.layoutSubtreeIfNeeded()
            guard let rep = host.bitmapImageRepForCachingDisplay(in: host.bounds) else { continue }
            host.cacheDisplay(in: host.bounds, to: rep)
            let url = URL(fileURLWithPath: dir).appendingPathComponent("\(name)-\(suffix).png")
            try? rep.representation(using: .png, properties: [:])?.write(to: url)
        }
    }

    for pane in SettingsPane.allCases {
        SettingsNavigation.shared.pane = pane
        save("settings-\(pane.rawValue)", SettingsView(model: model, nav: SettingsNavigation.shared), NSSize(width: 780, height: 560))
    }
    save("help", HelpView(model: model), NSSize(width: 820, height: 620))
    model.trusted = false                 // the welcome window as a new user sees it
    save("welcome", WelcomeView(model: model), NSSize(width: 560, height: 600))
    setUp()
    for mode in ["normal", "hint", "grid", "scroll"] {
        model.mode = mode
        let v = CheatSheetView(model: model)
        let size = NSHostingView(rootView: v).fittingSize
        save("cheatsheet-\(mode)", v, size, transparent: true)
    }
    model.mode = "default"
    print("rendered into \(dir)")
}
