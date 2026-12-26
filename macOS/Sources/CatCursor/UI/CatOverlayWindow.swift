import AppKit
import CatCursorCore

/// Independent zero-lag floating dot panel pinned directly to the real macOS pointer hotspot,
/// matching the `#dot` target on catcursor.space (or a glowing red laser dot).
@MainActor
public final class PointerDotWindow {
    private let panel: NSPanel
    private let dotView: PointerDotView
    private let windowSize: CGFloat = 34
    private var isVisible = false

    public init() {
        let frame = NSRect(x: 0, y: 0, width: windowSize, height: windowSize)
        panel = NSPanel(
            contentRect: frame,
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false
        panel.ignoresMouseEvents = true
        panel.hidesOnDeactivate = false
        panel.isFloatingPanel = true
        panel.level = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.cursorWindow)) - 1)
        panel.collectionBehavior = [
            .canJoinAllSpaces,
            .fullScreenAuxiliary,
            .stationary,
            .ignoresCycle
        ]

        dotView = PointerDotView(frame: NSRect(origin: .zero, size: frame.size))
        dotView.wantsLayer = true
        dotView.layer?.backgroundColor = NSColor.clear.cgColor
        panel.contentView = dotView
    }

    public func hide() {
        if isVisible {
            panel.orderOut(nil)
            isVisible = false
        }
    }

    public func update(pointerScreenPos: CGPoint, style: PointerDotStyle, enabled: Bool) {
        guard enabled, style != .off else {
            hide()
            return
        }

        let origin = CGPoint(
            x: round(pointerScreenPos.x - windowSize * 0.5),
            y: round(pointerScreenPos.y - windowSize * 0.5)
        )
        if panel.frame.origin != origin {
            panel.setFrameOrigin(origin)
        }

        if dotView.style != style {
            dotView.style = style
            dotView.needsDisplay = true
        }

        if !isVisible {
            panel.orderFrontRegardless()
            isVisible = true
        }
    }
}

private final class PointerDotView: NSView {
    var style: PointerDotStyle = .classic

    override var isOpaque: Bool { false }

    override func draw(_ dirtyRect: NSRect) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.clear(bounds)

        let center = CGPoint(x: bounds.midX, y: bounds.midY)
        switch style {
        case .off:
            return

        case .classic:
            // Classic catcursor.space dot: crisp #050505 circle with bright white rim + subtle drop shadow
            ctx.saveGState()
            let r: CGFloat = 5.4
            let shadowRect = CGRect(x: center.x - r - 2.4, y: center.y - r - 3.2, width: (r + 2.4) * 2, height: (r + 2.4) * 2)
            ctx.setFillColor(CGColor(srgbRed: 0, green: 0, blue: 0, alpha: 0.14))
            ctx.fillEllipse(in: shadowRect)

            let dotRect = CGRect(x: center.x - r, y: center.y - r, width: r * 2, height: r * 2)
            ctx.setFillColor(CGColor(srgbRed: 0.02, green: 0.02, blue: 0.02, alpha: 0.98))
            ctx.setStrokeColor(CGColor(srgbRed: 1, green: 1, blue: 1, alpha: 0.98))
            ctx.setLineWidth(2.6)
            ctx.fillEllipse(in: dotRect)
            ctx.strokeEllipse(in: dotRect)
            ctx.restoreGState()

        case .laser:
            // Playful glowing red laser pointer dot!
            ctx.saveGState()
            let cs = CGColorSpaceCreateDeviceRGB()
            let haloColors: [CGColor] = [
                CGColor(srgbRed: 0.98, green: 0.22, blue: 0.22, alpha: 0.52),
                CGColor(srgbRed: 0.98, green: 0.22, blue: 0.22, alpha: 0.0)
            ]
            if let grad = CGGradient(colorsSpace: cs, colors: haloColors as CFArray, locations: [0.0, 1.0]) {
                ctx.drawRadialGradient(
                    grad,
                    startCenter: center,
                    startRadius: 2.0,
                    endCenter: center,
                    endRadius: 14.5,
                    options: []
                )
            }
            let r: CGFloat = 5.0
            let dotRect = CGRect(x: center.x - r, y: center.y - r, width: r * 2, height: r * 2)
            ctx.setFillColor(CGColor(srgbRed: 0.96, green: 0.19, blue: 0.22, alpha: 1.0))
            ctx.setStrokeColor(CGColor(srgbRed: 1, green: 1, blue: 1, alpha: 0.95))
            ctx.setLineWidth(2.0)
            ctx.fillEllipse(in: dotRect)
            ctx.strokeEllipse(in: dotRect)

            // Tiny bright specular core
            let cr: CGFloat = 1.9
            ctx.setFillColor(CGColor(srgbRed: 1, green: 0.92, blue: 0.92, alpha: 0.95))
            ctx.fillEllipse(in: CGRect(x: center.x - cr, y: center.y - cr, width: cr * 2, height: cr * 2))
            ctx.restoreGState()
        }
    }
}

/// Transparent, click-through floating NSPanel that tracks the cat across all Spaces and displays.
@MainActor
public final class CatOverlayWindow {
    public static let basePixelsPerUnit: Double = 46.0

    private let panel: NSPanel
    private let canvasView: CatOverlayCanvasView
    private var panelSize: CGFloat = 260

    public init() {
        let frame = NSRect(x: 0, y: 0, width: 260, height: 260)
        panel = NSPanel(
            contentRect: frame,
            styleMask: [.borderless, .nonactivatingPanel],
            backing: .buffered,
            defer: false
        )
        panel.isOpaque = false
        panel.backgroundColor = .clear
        panel.hasShadow = false
        panel.ignoresMouseEvents = true
        panel.hidesOnDeactivate = false
        panel.isFloatingPanel = true
        panel.level = NSWindow.Level(rawValue: Int(CGWindowLevelForKey(.cursorWindow)))
        panel.collectionBehavior = [
            .canJoinAllSpaces,
            .fullScreenAuxiliary,
            .stationary,
            .ignoresCycle
        ]

        canvasView = CatOverlayCanvasView(frame: NSRect(origin: .zero, size: frame.size))
        canvasView.wantsLayer = true
        canvasView.layer?.backgroundColor = NSColor.clear.cgColor
        panel.contentView = canvasView
    }

    public func show() {
        panel.orderFrontRegardless()
    }

    public func hide() {
        panel.orderOut(nil)
    }

    public func update(
        snapshot: CatFrameSnapshot,
        settings: AppSettings
    ) {
        let desiredSize = ceil(CGFloat(260.0 * max(0.75, settings.sizeScale)))
        if abs(desiredSize - panelSize) > 1.0 {
            panelSize = desiredSize
            panel.setContentSize(NSSize(width: desiredSize, height: desiredSize))
            canvasView.frame = NSRect(x: 0, y: 0, width: desiredSize, height: desiredSize)
        }

        let origin = CGPoint(
            x: round(snapshot.position.x - panelSize * 0.5),
            y: round(snapshot.position.y - panelSize * 0.5)
        )
        if panel.frame.origin != origin {
            panel.setFrameOrigin(origin)
        }

        canvasView.snapshot = snapshot
        canvasView.coat = settings.coat
        canvasView.sizeScale = settings.sizeScale
        canvasView.showBones = settings.showBones
        canvasView.needsDisplay = true
    }
}

/// CoreGraphics view inside `CatOverlayWindow` drawing the cat sticker.
private final class CatOverlayCanvasView: NSView {
    var snapshot: CatFrameSnapshot?
    var coat: CatCoat = .black
    var sizeScale: Double = 1.0
    var showBones: Bool = false

    override var isOpaque: Bool { false }

    override func draw(_ dirtyRect: NSRect) {
        guard let ctx = NSGraphicsContext.current?.cgContext else { return }
        ctx.clear(bounds)

        guard let snapshot else { return }
        let ppu = CatOverlayWindow.basePixelsPerUnit * sizeScale
        CatRenderer.draw(
            in: ctx,
            rect: bounds,
            pose: snapshot.pose,
            yaw: snapshot.yaw,
            pixelsPerUnit: ppu,
            options: CatRenderer.RenderOptions(
                coat: coat,
                showBones: showBones,
                showShadow: true,
                showPlatform: false
            )
        )
    }
}
