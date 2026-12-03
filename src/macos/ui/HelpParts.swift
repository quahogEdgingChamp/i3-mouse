// Building blocks of the Help pages: page frame, headings, text, key rows,
// callouts, steps and code.
import AppKit
import SwiftUI

/// One topic: a large title and a readable column, centred in the window.
struct HelpPage<Content: View>: View {
    let topic: HelpTopic
    @ViewBuilder var content: Content

    var body: some View {
        ScrollView {
            VStack(alignment: .leading, spacing: 20) {
                HStack(spacing: 12) {
                    Image(systemName: topic.symbol)
                        .font(.system(size: 17, weight: .semibold))
                        .foregroundStyle(Brand.tealColor)
                        .frame(width: 36, height: 36)
                        .background(RoundedRectangle(cornerRadius: 9, style: .continuous).fill(Brand.tealColor.opacity(0.15)))
                        .accessibilityHidden(true)
                    Text(topic.title)
                        .font(.system(size: 28, weight: .bold))
                        .accessibilityAddTraits(.isHeader)
                }
                content
            }
            .frame(maxWidth: 620, alignment: .leading)
            .padding(28)
            .frame(maxWidth: .infinity)
        }
    }
}

/// Body text with Markdown (bold, italics, `code`).
struct P: View {
    let text: String
    var secondary = false
    init(_ text: String, secondary: Bool = false) { self.text = text; self.secondary = secondary }
    var body: some View {
        Text(.init(text))
            .font(.system(size: 14))
            .lineSpacing(3)
            .foregroundStyle(secondary ? .secondary : .primary)
            .fixedSize(horizontal: false, vertical: true)
            .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// A section: heading, then its content.
struct HelpSection<Content: View>: View {
    let title: String
    @ViewBuilder var content: Content
    var body: some View {
        VStack(alignment: .leading, spacing: 10) {
            Text(title)
                .font(.system(size: 17, weight: .semibold))
                .padding(.top, 6)
                .accessibilityAddTraits(.isHeader)
            content
        }
        .frame(maxWidth: .infinity, alignment: .leading)
    }
}

/// Keys on the left, what they do on the right.
struct KeyRow: View {
    let keys: [String]
    let text: String
    var keyWidth: CGFloat = 112
    init(_ keys: [String], _ text: String, keyWidth: CGFloat = 112) {
        self.keys = keys; self.text = text; self.keyWidth = keyWidth
    }
    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 12) {
            KeyCaps(keys: keys).frame(width: keyWidth, alignment: .leading)
            Text(.init(text))
                .font(.system(size: 13.5))
                .lineSpacing(2)
                .fixedSize(horizontal: false, vertical: true)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
    }
}

/// A rounded panel for rows that belong together.
struct Card<Content: View>: View {
    var spacing: CGFloat = 10
    @ViewBuilder var content: Content
    var body: some View {
        VStack(alignment: .leading, spacing: spacing) { content }
            .padding(14)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(RoundedRectangle(cornerRadius: 10, style: .continuous).fill(Color.primary.opacity(0.04)))
            .overlay(RoundedRectangle(cornerRadius: 10, style: .continuous).strokeBorder(Color.primary.opacity(0.08)))
    }
}

/// A tip or note: subtle teal box with an icon.
struct Callout: View {
    let text: String
    var symbol = "lightbulb"
    var title: String?
    init(_ text: String, symbol: String = "lightbulb", title: String? = nil) {
        self.text = text; self.symbol = symbol; self.title = title
    }
    var body: some View {
        HStack(alignment: .top, spacing: 10) {
            Image(systemName: symbol)
                .font(.system(size: 14, weight: .medium))
                .foregroundStyle(Brand.tealColor)
                .frame(width: 20)
                .padding(.top, 1)
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 3) {
                if let title { Text(title).font(.system(size: 13.5, weight: .semibold)) }
                Text(.init(text))
                    .font(.system(size: 13.5))
                    .lineSpacing(2)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 0)
        }
        .padding(12)
        .frame(maxWidth: .infinity, alignment: .leading)
        .background(RoundedRectangle(cornerRadius: 10, style: .continuous).fill(Brand.tealColor.opacity(0.10)))
        .overlay(RoundedRectangle(cornerRadius: 10, style: .continuous).strokeBorder(Brand.tealColor.opacity(0.28)))
    }
}

/// A numbered step with a heading and a line of text.
struct Step: View {
    let number: Int
    let title: String
    var keys: [String] = []
    let text: String
    var body: some View {
        HStack(alignment: .top, spacing: 12) {
            Text("\(number)")
                .font(.system(size: 12, weight: .bold, design: .rounded))
                .foregroundStyle(.white)
                .frame(width: 24, height: 24)
                .background(Circle().fill(Brand.tealColor.opacity(0.9)))
                .accessibilityHidden(true)
            VStack(alignment: .leading, spacing: 5) {
                HStack(spacing: 8) {
                    Text(title).font(.system(size: 14, weight: .semibold))
                    if !keys.isEmpty { KeyCaps(keys: keys) }
                }
                Text(.init(text))
                    .font(.system(size: 13.5))
                    .foregroundStyle(.secondary)
                    .lineSpacing(2)
                    .fixedSize(horizontal: false, vertical: true)
            }
            Spacer(minLength: 0)
        }
    }
}

/// Monospaced text for config lines and commands.
struct CodeBlock: View {
    let text: String
    var body: some View {
        Text(text)
            .font(.system(size: 12.5, design: .monospaced))
            .lineSpacing(2)
            .textSelection(.enabled)
            .padding(12)
            .frame(maxWidth: .infinity, alignment: .leading)
            .background(RoundedRectangle(cornerRadius: 8, style: .continuous).fill(Color.primary.opacity(0.06)))
            .overlay(RoundedRectangle(cornerRadius: 8, style: .continuous).strokeBorder(Color.primary.opacity(0.08)))
    }
}

/// A name and what it means, for the settings and commands reference.
struct RefRow: View {
    let name: String
    let text: String
    var nameWidth: CGFloat = 150
    var mono = true
    var body: some View {
        HStack(alignment: .firstTextBaseline, spacing: 12) {
            Text(name)
                .font(mono ? .system(size: 12.5, weight: .medium, design: .monospaced)
                           : .system(size: 13, weight: .semibold))
                .frame(width: nameWidth, alignment: .leading)
            Text(.init(text))
                .font(.system(size: 13))
                .lineSpacing(2)
                .fixedSize(horizontal: false, vertical: true)
                .frame(maxWidth: .infinity, alignment: .leading)
        }
    }
}

/// A small menu bar icon with a label, for the icon legend.
struct StatusIconRow: View {
    let glyph: StatusGlyph
    let name: String
    let text: String
    var body: some View {
        HStack(alignment: .center, spacing: 12) {
            Image(nsImage: statusImage(glyph))
                .renderingMode(.template)
                .foregroundStyle(.primary)
                .frame(width: 36, height: 28)
                .background(RoundedRectangle(cornerRadius: 6, style: .continuous).fill(Color.primary.opacity(0.07)))
                .accessibilityHidden(true)
            Text("**\(name).** \(text)")
                .font(.system(size: 13.5))
                .fixedSize(horizontal: false, vertical: true)
            Spacer(minLength: 0)
        }
    }
}

/// Buttons that sit under a paragraph.
struct HelpButtons<Content: View>: View {
    @ViewBuilder var content: Content
    var body: some View {
        HStack(spacing: 10) { content; Spacer(minLength: 0) }
    }
}
