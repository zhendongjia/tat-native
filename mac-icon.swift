// Generate the Finder icon at package time using the application's line motif.
import AppKit

let target = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
for points in [16, 32, 128, 256, 512] {
    for scale in 1...2 {
        let px = points * scale
        let image = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: px, pixelsHigh: px,
            bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
            colorSpaceName: .deviceRGB, bytesPerRow: 0, bitsPerPixel: 0)!
        NSGraphicsContext.saveGraphicsState()
        NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: image)
        let ctx = NSGraphicsContext.current!.cgContext
        ctx.scaleBy(x: CGFloat(px)/1024, y: CGFloat(px)/1024)
        let plate = NSBezierPath(roundedRect: NSRect(x: 100, y: 100, width: 824, height: 824),
                                 xRadius: 187, yRadius: 187)
        NSGradient(starting: NSColor(srgbRed: 0.06, green: 0.26, blue: 0.54, alpha: 1),
                   ending: NSColor(srgbRed: 0.10, green: 0.47, blue: 0.82, alpha: 1))!
            .draw(in: plate, angle: 90)
        for i in 0..<3 {
            let line = NSBezierPath()
            line.lineCapStyle = .round
            line.lineWidth = 78
            let y = CGFloat(698 - i * 186)
            line.move(to: NSPoint(x: 290, y: y))
            line.line(to: NSPoint(x: CGFloat(734 - i * 143), y: y))
            let mint = NSColor(srgbRed: 0.45, green: 0.94, blue: 0.87, alpha: 1)
            (i == 2 ? mint : .white).setStroke()
            line.stroke()
        }
        NSGraphicsContext.restoreGraphicsState()
        let name = "icon_\(points)x\(points)" + (scale == 2 ? "@2x" : "") + ".png"
        try image.representation(using: .png, properties: [:])!.write(to: target.appendingPathComponent(name))
    }
}
