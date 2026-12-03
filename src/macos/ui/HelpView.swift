// The Help window: a sidebar of topics and a readable page for each. The
// pages are in HelpPages.swift, the building blocks in HelpParts.swift.
import Observation
import SwiftUI

enum HelpTopic: String, CaseIterable, Identifiable {
    case start, mouse, hints, grid, scrolling, keys, homeRow, customizing, troubleshooting
    var id: String { rawValue }

    var title: String {
        switch self {
        case .start: return "Getting started"
        case .mouse: return "Mouse mode"
        case .hints: return "Hints"
        case .grid: return "Grid"
        case .scrolling: return "Scrolling"
        case .keys: return "All keys"
        case .homeRow: return "Home-row mods"
        case .customizing: return "Customizing"
        case .troubleshooting: return "Troubleshooting"
        }
    }

    var symbol: String {
        switch self {
        case .start: return "sparkles"
        case .mouse: return "cursorarrow.motionlines"
        case .hints: return "tag"
        case .grid: return "grid"
        case .scrolling: return "arrow.up.and.down.text.horizontal"
        case .keys: return "keyboard"
        case .homeRow: return "square.grid.3x1.below.line.grid.1x2"
        case .customizing: return "slider.horizontal.3"
        case .troubleshooting: return "lifepreserver"
        }
    }

    /// Words a search matches besides the title.
    var keywords: String {
        switch self {
        case .start: return "welcome intro first steps menu bar icon ring padlock paused permission modes esc question mark"
        case .mouse: return "move click double triple right middle drag drop select scroll centre center display monitor faster slower hold accelerate enter"
        case .hints: return "labels letters jump vimium f backspace layout russian click after choosing"
        case .grid: return "halve half bisect screen undo display precise covers"
        case .scrolling: return "scroll mode reverse natural direction accelerate wheel"
        case .keys: return "cheat sheet shortcuts bindings reference list every mode global typing"
        case .homeRow: return "corne split keyboard modtap shift option control held modifier key viewer nav layer qmk vial"
        case .customizing: return "config file settings bindsym set variable speed acceleration step modtap passthrough color indicator exclude_app idle_timeout hint_chars commands reference i3 syntax edit reload"
        case .troubleshooting: return "problem fix permission accessibility device control data access secure input password quarantine gatekeeper open anyway game remote desktop diagnostics log doctor reset wrong way"
        }
    }

    func matches(_ query: String) -> Bool {
        let words = query.lowercased().split(separator: " ")
        let hay = (title + " " + keywords).lowercased()
        return words.allSatisfy { hay.contains($0) }
    }
}

/// What the Help window remembers while it is open: the topic and the search.
@Observable
final class HelpState {
    static let shared = HelpState()
    var topic: HelpTopic? = .start
    var search = ""

    var visibleTopics: [HelpTopic] {
        let q = search.trimmingCharacters(in: .whitespaces)
        return q.isEmpty ? HelpTopic.allCases : HelpTopic.allCases.filter { $0.matches(q) }
    }
}

struct HelpView: View {
    @Bindable var model: AppModel
    @Bindable private var state = HelpState.shared

    var body: some View {
        NavigationSplitView {
            VStack(spacing: 0) {
                searchField
                    .padding(.horizontal, 12)
                    .padding(.top, 10)
                    .padding(.bottom, 6)
                if state.visibleTopics.isEmpty {
                    VStack(spacing: 6) {
                        Spacer()
                        Image(systemName: "magnifyingglass").font(.title2).foregroundStyle(.tertiary)
                        Text("No topics match “\(state.search)”.")
                            .font(.callout).foregroundStyle(.secondary).multilineTextAlignment(.center)
                        Spacer()
                    }
                    .padding(.horizontal, 16)
                } else {
                    ScrollView {
                        SidebarList(items: state.visibleTopics, selection: current, symbol: \.symbol,
                                    title: \.title) { state.topic = $0 }
                    }
                }
            }
            .navigationSplitViewColumnWidth(min: 190, ideal: 210, max: 260)
        } detail: {
            HelpPage(topic: current) {
                HelpPages.content(for: current, model: model)
            }
            .id(current)
        }
        .frame(minWidth: 640, minHeight: 460)
    }

    /// The topic on show: the chosen one, or the first match while searching.
    private var current: HelpTopic {
        if let t = state.topic, state.visibleTopics.contains(t) { return t }
        return state.visibleTopics.first ?? state.topic ?? .start
    }

    private var searchField: some View {
        HStack(spacing: 6) {
            Image(systemName: "magnifyingglass").foregroundStyle(.secondary).font(.system(size: 12))
            TextField("Search help", text: $state.search)
                .textFieldStyle(.plain)
            if !state.search.isEmpty {
                Button { state.search = "" } label: {
                    Image(systemName: "xmark.circle.fill").foregroundStyle(.secondary)
                }
                .buttonStyle(.plain)
                .accessibilityLabel("Clear search")
            }
        }
        .padding(.horizontal, 8)
        .padding(.vertical, 5)
        .background(RoundedRectangle(cornerRadius: 7, style: .continuous).fill(Color.primary.opacity(0.07)))
    }
}
