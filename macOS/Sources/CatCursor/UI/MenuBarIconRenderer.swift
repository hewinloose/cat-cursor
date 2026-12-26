import AppKit
import CoreGraphics
import CatCursorCore

/// Programmatic vector icon and mini-portrait renderer (zero external image assets or emojis).
@MainActor
public enum MenuBarIconRenderer {
    /// Crisp 18x18pt template silhouette for the macOS Menu Bar `NSStatusItem`.
    public static func makeMenuBarTemplateIcon(isPaused: Bool) -> NSImage {
        let size = NSSize(width: 18, height: 18)
        let img = NSImage(size: size, flipped: false) { rect in
            guard let ctx = NSGraphicsContext.current?.cgContext else { return false }
            ctx.saveGState()
            if isPaused {
                ctx.setAlpha(0.42)
            }

            // Stylized cat head silhouette with pointed ears & tiny curled tail hint
            let bodyPath = CGMutablePath()
            bodyPath.move(to: CGPoint(x: 3.2, y: 15.8)) // left ear tip
            bodyPath.addQuadCurve(to: CGPoint(x: 7.4, y: 12.2), control: CGPoint(x: 5.5, y: 14.5))
            bodyPath.addQuadCurve(to: CGPoint(x: 10.6, y: 12.2), control: CGPoint(x: 9.0, y: 12.7))
            bodyPath.addQuadCurve(to: CGPoint(x: 14.8, y: 15.8), control: CGPoint(x: 12.5, y: 14.5)) // right ear tip
            bodyPath.addQuadCurve(to: CGPoint(x: 15.6, y: 7.6), control: CGPoint(x: 16.0, y: 12.0))
            bodyPath.addQuadCurve(to: CGPoint(x: 9.0, y: 2.8), control: CGPoint(x: 14.8, y: 3.2))
            bodyPath.addQuadCurve(to: CGPoint(x: 2.4, y: 7.6), control: CGPoint(x: 3.2, y: 3.2))
            bodyPath.addQuadCurve(to: CGPoint(x: 3.2, y: 15.8), control: CGPoint(x: 2.0, y: 12.0))
            bodyPath.closeSubpath()

            ctx.setFillColor(NSColor.black.cgColor)
            ctx.addPath(bodyPath)
            ctx.fillPath()

            // Punch out crisp expressive eyes using destinationOut so Menu Bar template renders cleanly
            ctx.setBlendMode(.clear)
            if isPaused {
                // Sleeping horizontal slits when paused
                ctx.setStrokeColor(NSColor.black.cgColor)
                ctx.setLineWidth(1.5)
                ctx.setLineCap(.round)
                ctx.move(to: CGPoint(x: 5.1, y: 7.6))
                ctx.addLine(to: CGPoint(x: 7.5, y: 7.6))
                ctx.move(to: CGPoint(x: 10.5, y: 7.6))
                ctx.addLine(to: CGPoint(x: 12.9, y: 7.6))
                ctx.strokePath()
            } else {
                // Hollow ring eyes
                ctx.setStrokeColor(NSColor.black.cgColor)
                ctx.setLineWidth(1.35)
                ctx.strokeEllipse(in: CGRect(x: 4.8, y: 6.2, width: 3.1, height: 3.3))
                ctx.strokeEllipse(in: CGRect(x: 10.1, y: 6.2, width: 3.1, height: 3.3))
            }
            ctx.restoreGState()
            return true
        }
        img.isTemplate = true
        return img
    }

    /// Renders a sharp sticker-style cat badge `NSImage` for the app header or `.app` icon export.
    public static func makeStickerLogoImage(size: CGFloat, coat: CatCoat = .black) -> NSImage {
        let img = NSImage(size: NSSize(width: size, height: size), flipped: false) { rect in
            guard let ctx = NSGraphicsContext.current?.cgContext else { return false }
            let pose = CatAnimations.evaluate(clip: .sit, progress: 0.08, yaw: -.pi / 4.0)
            CatRenderer.draw(
                in: ctx,
                rect: rect,
                pose: pose,
                yaw: -.pi / 4.0,
                pixelsPerUnit: Double(size) * 0.44,
                options: CatRenderer.RenderOptions(
                    coat: coat,
                    showBones: false,
                    showShadow: true,
                    showPlatform: false,
                    stickerOutlineScale: 1.1
                )
            )
            return true
        }
        return img
    }
}
