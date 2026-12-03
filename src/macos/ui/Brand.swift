// Colours and the drawn marks of i3-mouse: the app icon (also rendered into
// AppIcon.icns by packaging/macos/make-icon.swift), the menu bar icon and the
// logo used in windows. The signature is the ring the overlay draws around the
// cursor: teal, with an amber centre, and four chevrons for hjkl.
import AppKit
import SwiftUI

enum Brand {
    static let slate = NSColor(srgbRed: 0x15 / 255.0, green: 0x19 / 255.0, blue: 0x1d / 255.0, alpha: 1)
    static let slateTop = NSColor(srgbRed: 0x26 / 255.0, green: 0x2e / 255.0, blue: 0x37 / 255.0, alpha: 1)
    static let teal = NSColor(srgbRed: 0x4c / 255.0, green: 0xc3 / 255.0, blue: 0xbc / 255.0, alpha: 1)
    static let tealLight = NSColor(srgbRed: 0x74 / 255.0, green: 0xda / 255.0, blue: 0xd2 / 255.0, alpha: 1)
    static let amber = NSColor(srgbRed: 0xe3 / 255.0, green: 0xa8 / 255.0, blue: 0x4a / 255.0, alpha: 1)
    static let mist = NSColor(srgbRed: 0xe6 / 255.0, green: 0xea / 255.0, blue: 0xee / 255.0, alpha: 1)

    static var tealColor: Color { Color(nsColor: teal) }
    static var amberColor: Color { Color(nsColor: amber) }
    static var slateColor: Color { Color(nsColor: slate) }
}

// MARK: - App icon

/// Draws the app icon into a square context of `size` points, y up. The body is
/// Apple's 824/1024 rounded square, so macOS 26+ shows it without a grey frame.
func drawAppIcon(_ ctx: CGContext, size: CGFloat) {
    ctx.saveGState()
    defer { ctx.restoreGState() }
    let u = size / 1024
    ctx.scaleBy(x: u, y: u)

    // body
    let body = CGRect(x: 100, y: 100, width: 824, height: 824)
    let shape = CGPath(roundedRect: body, cornerWidth: 185, cornerHeight: 185, transform: nil)
    ctx.saveGState()
    ctx.addPath(shape)
    ctx.clip()
    let bg = CGGradient(colorsSpace: CGColorSpace(name: CGColorSpace.sRGB),
                        colors: [Brand.slateTop.cgColor, Brand.slate.cgColor] as CFArray, locations: [0, 1])!
    ctx.drawLinearGradient(bg, start: CGPoint(x: 512, y: 924), end: CGPoint(x: 512, y: 100), options: [])
    // a faint teal light behind the ring
    let glow = CGGradient(colorsSpace: CGColorSpace(name: CGColorSpace.sRGB),
                          colors: [Brand.teal.withAlphaComponent(0.16).cgColor, Brand.teal.withAlphaComponent(0).cgColor] as CFArray,
                          locations: [0, 1])!
    ctx.drawRadialGradient(glow, startCenter: CGPoint(x: 512, y: 512), startRadius: 0,
                           endCenter: CGPoint(x: 512, y: 512), endRadius: 360, options: [])
    ctx.restoreGState()

    let c = CGPoint(x: 512, y: 512)

    // four chevrons, pointing out: h j k l
    ctx.setLineCap(.round)
    ctx.setLineJoin(.round)
    ctx.setLineWidth(30)
    ctx.setStrokeColor(Brand.mist.withAlphaComponent(0.92).cgColor)
    let d: CGFloat = 318, w: CGFloat = 44, h: CGFloat = 30
    for (dx, dy) in [(0.0, 1.0), (1.0, 0.0), (0.0, -1.0), (-1.0, 0.0)] {
        let tip = CGPoint(x: c.x + dx * (d + h), y: c.y + dy * (d + h))
        let base = CGPoint(x: c.x + dx * d, y: c.y + dy * d)
        let px = -dy, py = dx              // perpendicular
        ctx.move(to: CGPoint(x: base.x + px * w, y: base.y + py * w))
        ctx.addLine(to: tip)
        ctx.addLine(to: CGPoint(x: base.x - px * w, y: base.y - py * w))
        ctx.strokePath()
    }

    // the ring
    let r: CGFloat = 196
    let ringRect = CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r)
    ctx.saveGState()
    ctx.setLineWidth(64)
    ctx.addEllipse(in: ringRect)
    ctx.replacePathWithStrokedPath()
    ctx.clip()
    let ring = CGGradient(colorsSpace: CGColorSpace(name: CGColorSpace.sRGB),
                          colors: [Brand.tealLight.cgColor, Brand.teal.cgColor] as CFArray, locations: [0, 1])!
    ctx.drawLinearGradient(ring, start: CGPoint(x: 512, y: 512 + r + 32), end: CGPoint(x: 512, y: 512 - r - 32), options: [])
    ctx.restoreGState()

    // the cursor at its centre
    ctx.setFillColor(Brand.amber.cgColor)
    ctx.fillEllipse(in: CGRect(x: c.x - 54, y: c.y - 54, width: 108, height: 108))
}

// MARK: - Menu bar icon

enum StatusGlyph { case idle, active, paused, locked, needsPermission }

/// A template image for the menu bar: the ring, filled while a mode is on.
func statusImage(_ glyph: StatusGlyph) -> NSImage {
    let img = NSImage(size: NSSize(width: 18, height: 18), flipped: false) { _ in
        guard let ctx = NSGraphicsContext.current?.cgContext else { return false }
        let c = CGPoint(x: 9, y: 9)
        ctx.setStrokeColor(NSColor.black.cgColor)
        ctx.setFillColor(NSColor.black.cgColor)
        ctx.setLineCap(.round)
        let r: CGFloat = 5.6
        let ring = CGRect(x: c.x - r, y: c.y - r, width: 2 * r, height: 2 * r)

        func ticks() {
            ctx.setLineWidth(1.5)
            for (dx, dy) in [(0.0, 1.0), (1.0, 0.0), (0.0, -1.0), (-1.0, 0.0)] {
                ctx.move(to: CGPoint(x: c.x + dx * 6.9, y: c.y + dy * 6.9))
                ctx.addLine(to: CGPoint(x: c.x + dx * 8.4, y: c.y + dy * 8.4))
            }
            ctx.strokePath()
        }

        switch glyph {
        case .idle, .paused:
            ctx.setLineWidth(1.6)
            if glyph == .paused { ctx.setLineDash(phase: 0, lengths: [2.2, 1.9]) }
            ctx.strokeEllipse(in: ring)
            ctx.setLineDash(phase: 0, lengths: [])
            ctx.fillEllipse(in: CGRect(x: c.x - 1.7, y: c.y - 1.7, width: 3.4, height: 3.4))
            if glyph == .idle { ticks() }
        case .active:
            ctx.fillEllipse(in: ring.insetBy(dx: -0.8, dy: -0.8))
            ctx.setBlendMode(.clear)
            ctx.fillEllipse(in: CGRect(x: c.x - 1.9, y: c.y - 1.9, width: 3.8, height: 3.8))
            ctx.setBlendMode(.normal)
            ticks()
        case .locked:
            // a padlock: Secure Input keeps the keyboard from us
            ctx.setLineWidth(1.5)
            ctx.addArc(center: CGPoint(x: 9, y: 10.2), radius: 3, startAngle: 0, endAngle: .pi, clockwise: false)
            ctx.strokePath()
            let body = CGRect(x: 4.6, y: 3.2, width: 8.8, height: 7.2)
            ctx.addPath(CGPath(roundedRect: body, cornerWidth: 1.6, cornerHeight: 1.6, transform: nil))
            ctx.fillPath()
        case .needsPermission:
            ctx.setLineWidth(1.6)
            ctx.strokeEllipse(in: ring)
            ctx.setLineWidth(1.8)
            ctx.move(to: CGPoint(x: 9, y: 11.6))
            ctx.addLine(to: CGPoint(x: 9, y: 8.4))
            ctx.strokePath()
            ctx.fillEllipse(in: CGRect(x: 8.05, y: 5.4, width: 1.9, height: 1.9))
        }
        return true
    }
    img.isTemplate = true
    return img
}

// MARK: - Logo for windows

/// The app icon as a SwiftUI view, drawn rather than loaded, so it is sharp at any size.
struct LogoView: View {
    var size: CGFloat = 64
    var body: some View {
        Canvas { context, sz in
            context.withCGContext { cg in
                cg.translateBy(x: 0, y: sz.height)
                cg.scaleBy(x: 1, y: -1)
                drawAppIcon(cg, size: sz.width)
            }
        }
        .frame(width: size, height: size)
        .accessibilityHidden(true)
    }
}
