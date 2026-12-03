// The Settings window: a sidebar of panes, as in System Settings, and the
// pane itself as a grouped form. Every change is written to the config file.
import SwiftUI

struct SettingsView: View {
    @Bindable var model: AppModel
    @Bindable var nav: SettingsNavigation

    var body: some View {
        NavigationSplitView(columnVisibility: .constant(.all)) {
            List(selection: Binding<SettingsPane?>(get: { nav.pane }, set: { if let p = $0 { nav.pane = p } })) {
                ForEach(SettingsPane.allCases) { pane in
                    Label(pane.title, systemImage: pane.symbol).tag(pane)
                }
            }
            .listStyle(.sidebar)
            .navigationSplitViewColumnWidth(min: 190, ideal: 190, max: 190)
            .toolbar(removing: .sidebarToggle)
        } detail: {
            detail
                .frame(minWidth: 0, maxWidth: .infinity, minHeight: 0, maxHeight: .infinity)
                .background(WindowCloseWatcher { KeyCapture.shared.stop() })
        }
        .tint(Brand.tealColor)
        .frame(width: 780, height: 560)
        .onChange(of: nav.pane) { _, _ in
            // a recording or the key viewer belongs to the pane that started it
            KeyCapture.shared.stop()
            SettingsState.shared.shortcutMessage = ""
        }
    }

    @ViewBuilder private var detail: some View {
        switch nav.pane {
        case .general: GeneralPane(model: model)
        case .movement: MovementPane(model: model)
        case .scrolling: ScrollingPane(model: model)
        case .hints: HintsPane(model: model)
        case .appearance: AppearancePane(model: model)
        case .shortcuts: KeysPane(model: model)
        case .apps: AppsPane(model: model)
        case .advanced: AdvancedPane(model: model)
        case .about: AboutPane(model: model)
        }
    }
}
