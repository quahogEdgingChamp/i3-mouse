// The sidebar of the Settings and Help windows: plain rows with a teal
// selection, the same in light and dark, focusable so the arrow keys move
// through it.
import SwiftUI

struct SidebarItem: View {
    let symbol: String
    let title: String
    let selected: Bool
    let action: () -> Void

    var body: some View {
        // a real Button, so VoiceOver, Full Keyboard Access and AXPress work
        Button(action: action) {
            HStack(spacing: 8) {
                Image(systemName: symbol)
                    .font(.system(size: 13, weight: .medium))
                    .foregroundStyle(selected ? Brand.tealColor : Color(nsColor: .secondaryLabelColor))
                    .frame(width: 22)
                Text(title)
                    .font(.system(size: 13.5, weight: selected ? .semibold : .regular))
                    .foregroundStyle(Color(nsColor: .labelColor))
                    .lineLimit(1)
                    .fixedSize(horizontal: true, vertical: false)
                Spacer(minLength: 0)
            }
            .padding(.horizontal, 8)
            .padding(.vertical, 6)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(RoundedRectangle(cornerRadius: 7, style: .continuous)
                .fill(selected ? Brand.tealColor.opacity(0.18) : Color.clear))
            .contentShape(Rectangle())
        }
        .buttonStyle(.plain)
        .accessibilityLabel(Text(title))
        .accessibilityAddTraits(selected ? .isSelected : [])
    }
}

/// A column of SidebarItems; ↑ and ↓ change the selection when it has focus.
struct SidebarList<Item: Hashable>: View {
    let items: [Item]
    let selection: Item?
    let symbol: (Item) -> String
    let title: (Item) -> String
    let select: (Item) -> Void

    var body: some View {
        VStack(spacing: 2) {
            ForEach(items, id: \.self) { item in
                SidebarItem(symbol: symbol(item), title: title(item), selected: item == selection) { select(item) }
            }
        }
        .padding(.horizontal, 10)
        .padding(.vertical, 4)
        .focusable()
        .focusEffectDisabled()
        .onMoveCommand { dir in
            guard let cur = selection, let i = items.firstIndex(of: cur) else { return }
            if dir == .up, i > 0 { select(items[i - 1]) }
            if dir == .down, i + 1 < items.count { select(items[i + 1]) }
        }
    }
}
