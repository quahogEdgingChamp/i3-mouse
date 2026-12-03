// The floating cheat sheet: every key of the current mode, grouped, in two
// columns when there are many. Always dark, like the hint labels it sits with.
import SwiftUI

struct CheatSheetView: View {
    @Bindable var model: AppModel

    var body: some View {
        let mode = model.mode
        let rows = rowsForMode(mode)
        let groups = Dictionary(grouping: rows, by: \.group)
        let order = ["Hints", "Move", "Click", "Scroll", "Grid", "Modes", "Other"].filter { groups[$0] != nil }
        let half = (order.count + 1) / 2
        let columns = rows.count > 9 ? [Array(order.prefix(half)), Array(order.dropFirst(half))] : [order]

        VStack(alignment: .leading, spacing: 12) {
            HStack(spacing: 8) {
                Circle().strokeBorder(Brand.tealColor, lineWidth: 2.5).frame(width: 14, height: 14)
                Text(Bindings.title(ofMode: mode)).font(.system(size: 15, weight: .semibold))
                Spacer()
                Text("? hides this").font(.caption).foregroundStyle(.secondary)
            }
            HStack(alignment: .top, spacing: 26) {
                ForEach(Array(columns.enumerated()), id: \.offset) { _, col in
                    VStack(alignment: .leading, spacing: 12) {
                        ForEach(col, id: \.self) { g in
                            VStack(alignment: .leading, spacing: 5) {
                                Text(g.uppercased())
                                    .font(.system(size: 10, weight: .semibold))
                                    .foregroundStyle(Brand.tealColor)
                                ForEach(groups[g] ?? []) { row in
                                    HStack(spacing: 10) {
                                        KeyCaps(keys: row.keys).frame(minWidth: 84, alignment: .leading)
                                        Text(row.action).font(.system(size: 12.5)).foregroundStyle(.primary.opacity(0.85))
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        .padding(16)
        .frame(minWidth: 300, alignment: .leading)
        .fixedSize()
        .background(
            RoundedRectangle(cornerRadius: 14, style: .continuous)
                .fill(Color(nsColor: Brand.slate).opacity(0.94))
        )
        .overlay(RoundedRectangle(cornerRadius: 14, style: .continuous).strokeBorder(Color.white.opacity(0.1)))
        .environment(\.colorScheme, .dark)
    }

    private func rowsForMode(_ mode: String) -> [BindingRow] {
        var rows = Bindings.rows(forMode: Bindings.modeIndex(mode))
        if mode == "hint" {
            let chars = model.values.hintChars.uppercased()
            let sample = chars.prefix(3).map(String.init) + ["…"]
            rows.insert(BindingRow(keys: sample, action: "Type a label to jump there", group: "Hints"), at: 0)
        }
        // long lists: keep the first two keys of a row
        return rows.map { BindingRow(keys: Array($0.keys.prefix(3)), action: $0.action, group: $0.group) }
    }
}
