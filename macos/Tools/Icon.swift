import AppKit

let folder = URL(fileURLWithPath: CommandLine.arguments[1])
try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
for point in [16, 32, 128, 256, 512] {
    for scale in [1, 2] {
        let size = point * scale
        let surface = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: size, pixelsHigh: size,
                                       bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                                       colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
        let ctx = NSGraphicsContext(bitmapImageRep: surface)!
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = ctx
        ctx.cgContext.scaleBy(x: CGFloat(size) / 1024, y: CGFloat(size) / 1024)
        let edge = NSBezierPath(roundedRect: NSRect(x: 97, y: 97, width: 830, height: 830),
                                xRadius: 194, yRadius: 194)
        let shadow = NSShadow()
        shadow.shadowBlurRadius = 23
        shadow.shadowOffset = NSSize(width: 0, height: -13)
        shadow.shadowColor = NSColor.black.withAlphaComponent(0.28)
        NSGraphicsContext.saveGraphicsState()
        shadow.set()
        NSColor.black.setFill()
        edge.fill()
        NSGraphicsContext.restoreGraphicsState()
        NSGradient(starting: NSColor(srgbRed: 0.045, green: 0.61, blue: 0.52, alpha: 1),
                   ending: NSColor(srgbRed: 0.01, green: 0.24, blue: 0.25, alpha: 1))!.draw(in: edge, angle: -70)
        NSColor.white.setFill()
        for i in 0..<5 {
            for j in 0..<2 {
                let rect = NSRect(x: 209 + 124 * i, y: 462 + 125 * j, width: 104, height: 97)
                NSBezierPath(roundedRect: rect, xRadius: 21, yRadius: 21).fill()
            }
        }
        NSColor(srgbRed: 0.64, green: 1, blue: 0.83, alpha: 1).setFill()
        NSBezierPath(roundedRect: NSRect(x: 333, y: 337, width: 352, height: 97), xRadius: 21, yRadius: 21).fill()
        NSGraphicsContext.restoreGraphicsState()
        let suffix = scale == 2 ? "@2x" : ""
        try surface.representation(using: .png, properties: [:])!.write(
            to: folder.appendingPathComponent("icon_\(point)x\(point)\(suffix).png"))
    }
}
