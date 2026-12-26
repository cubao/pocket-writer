import AppKit

enum Palette {
    static func color(_ light: Int, _ dark: Int) -> NSColor {
        func rgb(_ n: Int) -> NSColor {
            NSColor(srgbRed: CGFloat(n >> 16) / 255, green: CGFloat((n >> 8) & 255) / 255,
                    blue: CGFloat(n & 255) / 255, alpha: 1)
        }
        let day = rgb(light), night = rgb(dark)
        return NSColor(name: nil) { appearance in
            appearance.bestMatch(from: [.darkAqua, .aqua]) == .darkAqua ? night : day
        }
    }
    static let background = color(0xF7F8F8, 0x1D2022)
    static let surface = color(0xE5E9EB, 0x2B3034)
    static let ink = color(0x18272F, 0xF3F6F7)
    static let secondary = color(0x4E606C, 0xB3C1CA)
    static let key = color(0xFFFFFF, 0x454C52)
    static let function = color(0xF1F4F6, 0x383E43)
    static let edge = color(0xC6D0D6, 0x141619)
    static let teal = color(0x036858, 0x5BD9BC)
    static let highlight = color(0xD7F3EA, 0x18483E)
    static let alert = color(0xB43A18, 0xFF9F86)
    static let button = color(0x076B5B, 0x087C69)
}

func drawLabel(_ value: String, in rect: NSRect, font: NSFont, color: NSColor,
               centered: Bool = true) {
    let style = NSMutableParagraphStyle()
    style.alignment = centered ? .center : .left
    style.lineBreakMode = .byTruncatingTail
    let attr: [NSAttributedString.Key: Any] = [.font: font, .foregroundColor: color, .paragraphStyle: style]
    let height = (value as NSString).size(withAttributes: attr).height.rounded(.up)
    let box = NSRect(x: rect.minX, y: floor(rect.midY - height / 2), width: rect.width, height: height)
    (value as NSString).draw(in: box, withAttributes: attr)
}

func pill(_ rect: NSRect, radius: CGFloat, color: NSColor) {
    color.setFill()
    NSBezierPath(roundedRect: rect, xRadius: radius, yRadius: radius).fill()
}

final class KeyboardView: NSView {
    struct Cap {
        let code: UInt16
        let width: CGFloat
        let name: String
        let mod: UInt8
        init(_ code: UInt16, _ width: CGFloat = 1, _ name: String = "", _ mod: UInt8 = 0) {
            self.code = code
            self.width = width
            self.name = name
            self.mod = mod
        }
    }
    private static let rows: [[Cap]] = {
        func keys(_ codes: [UInt16]) -> [Cap] { codes.map { Cap($0) } }
        return [
            [Cap(53, 1.3, "esc"), Cap(122, 1.95, "F1  菜单"), Cap(120, 1.95, "F2  中英"),
             Cap(115, 1.45, "home"), Cap(119, 1.45, "end"), Cap(116, 1.55, "pg up"),
             Cap(121, 1.55, "pg dn"), Cap(117, 1.55, "delete"), Cap(126, 1.25, "↑")],
            keys([50, 18, 19, 20, 21, 23, 22, 26, 28, 25, 29, 27, 24]) + [Cap(51, 2, "⌫")],
            [Cap(48, 1.5, "tab")] + keys([12, 13, 14, 15, 17, 16, 32, 34, 31, 35, 33, 30]) + [Cap(42, 1.5)],
            [Cap(57, 1.8, "caps")] + keys([0, 1, 2, 3, 5, 4, 38, 40, 37, 41, 39]) + [Cap(36, 2.2, "return")],
            [Cap(56, 2.2, "shift", 2)] + keys([6, 7, 8, 9, 11, 45, 46, 43, 47, 44]) +
                [Cap(60, 2.8, "shift", 32)],
            [Cap(59, 1.5, "ctrl", 1), Cap(58, 1.5, "opt", 4), Cap(49, 6.5, "space"),
             Cap(61, 1.25, "opt", 64), Cap(62, 1.25, "ctrl", 16), Cap(123, 1, "←"),
             Cap(125, 1, "↓"), Cap(124, 1, "→")],
        ]
    }()
    private static let letters = Array("ABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890")
    private static let symbols: [UInt8: String] = [
        45: "-", 46: "=", 47: "[", 48: "]", 49: "\\", 51: ";", 52: "'", 53: "\u{60}",
        54: ",", 55: ".", 56: "/"
    ]
    var keyboard = Keyboard() { didSet { needsDisplay = true } }
    var enabled = false { didSet { needsDisplay = true } }
    var tap: (UInt16?, UInt8) -> Void = { _, _ in }
    var lostFocus: () -> Void = {}
    override var acceptsFirstResponder: Bool { enabled }
    override var isFlipped: Bool { true }
    override func resignFirstResponder() -> Bool {
        if enabled { lostFocus() }
        return true
    }

    private func label(_ cap: Cap) -> String {
        if !cap.name.isEmpty { return cap.name }
        let usage = Keys.map(Keys.usage[Int(cap.code)], dvorak: keyboard.dvorak,
                             modifiers: keyboard.modifiers)
        if (4...39).contains(usage) { return String(Self.letters[Int(usage) - 4]) }
        return Self.symbols[usage] ?? ""
    }

    private func eachCap(_ visit: (Cap, NSRect) -> Void) {
        let gap: CGFloat = 5, pad: CGFloat = 13
        let w = bounds.width - 2 * pad
        let h = floor((bounds.height - 2 * pad - gap * 5) / 6)
        for (i, row) in Self.rows.enumerated() {
            let unit = (w + gap) / row.reduce(0) { $0 + $1.width }
            var x = pad
            let y = pad + CGFloat(i) * (h + gap)
            for key in row {
                let next = x + unit * key.width
                visit(key, NSRect(x: x.rounded(), y: y, width: next.rounded() - x.rounded() - gap, height: h))
                x = next
            }
        }
    }

    override func draw(_ dirtyRect: NSRect) {
        pill(bounds, radius: 16, color: enabled ? Palette.teal : Palette.surface)
        pill(bounds.insetBy(dx: 2, dy: 2), radius: 14, color: Palette.surface)
        eachCap { key, box in
            let down = keyboard.held.contains { $0.position == key.code } || keyboard.modifiers & key.mod != 0
            let main = key.name.isEmpty
            let body = box.offsetBy(dx: 0, dy: down ? 1 : 0).insetBy(dx: 0, dy: 1)
            pill(body.offsetBy(dx: 0, dy: 1.5), radius: 7, color: Palette.edge)
            pill(body, radius: 7, color: down ? Palette.button : (main ? Palette.key : Palette.function))
            drawLabel(label(key), in: body,
                      font: .systemFont(ofSize: main ? 15 : 12, weight: main ? .medium : .semibold),
                      color: down ? .white : (main ? Palette.ink : Palette.secondary))
        }
    }

    override func mouseDown(with event: NSEvent) {
        guard enabled, let window, window.isKeyWindow, window.makeFirstResponder(self) else { return }
        let point = convert(event.locationInWindow, from: nil)
        eachCap { key, box in
            if box.contains(point) { tap(key.mod == 0 ? key.code : nil, key.mod) }
        }
    }
}
