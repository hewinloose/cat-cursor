import AppKit
import ApplicationServices

/// Global and local macOS mouse, scroll, and shortcut monitor built purely on public AppKit APIs.
@MainActor
public final class InputMonitor {
    public var onLeftClick: ((CGPoint) -> Void)?
    public var onLeftDrag: ((CGPoint) -> Void)?
    public var onLeftUp: (() -> Void)?
    public var onRightClick: (() -> Void)?
    public var onMiddleClick: (() -> Void)?
    public var onScroll: ((Double, Double, Bool, Bool) -> Void)?
    public var onTogglePauseHotkey: (() -> Void)?

    private var globalMouseMonitor: Any?
    private var localMouseMonitor: Any?
    private var globalKeyMonitor: Any?
    private var localKeyMonitor: Any?

    public init() {}

    public var isAccessibilityTrusted: Bool {
        AXIsProcessTrusted()
    }

    public func openAccessibilitySettings() {
        if let url = URL(string: "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility") {
            NSWorkspace.shared.open(url)
        }
    }

    public func start() {
        stop()

        let mouseMask: NSEvent.EventTypeMask = [
            .leftMouseDown,
            .leftMouseDragged,
            .leftMouseUp,
            .rightMouseDown,
            .otherMouseDown,
            .scrollWheel
        ]

        globalMouseMonitor = NSEvent.addGlobalMonitorForEvents(matching: mouseMask) { [weak self] event in
            self?.dispatchMouseEvent(event)
        }

        localMouseMonitor = NSEvent.addLocalMonitorForEvents(matching: mouseMask) { [weak self] event in
            self?.dispatchMouseEvent(event)
            return event
        }

        // Global + local shortcut: ⌘⌥P toggles Pause/Active anytime
        globalKeyMonitor = NSEvent.addGlobalMonitorForEvents(matching: .keyDown) { [weak self] event in
            if Self.isPauseHotkey(event) {
                self?.onTogglePauseHotkey?()
            }
        }

        localKeyMonitor = NSEvent.addLocalMonitorForEvents(matching: .keyDown) { [weak self] event in
            if Self.isPauseHotkey(event) {
                self?.onTogglePauseHotkey?()
                return nil
            }
            return event
        }
    }

    public func stop() {
        if let m = globalMouseMonitor { NSEvent.removeMonitor(m); globalMouseMonitor = nil }
        if let m = localMouseMonitor { NSEvent.removeMonitor(m); localMouseMonitor = nil }
        if let m = globalKeyMonitor { NSEvent.removeMonitor(m); globalKeyMonitor = nil }
        if let m = localKeyMonitor { NSEvent.removeMonitor(m); localKeyMonitor = nil }
    }

    private func dispatchMouseEvent(_ event: NSEvent) {
        switch event.type {
        case .leftMouseDown:
            onLeftClick?(NSEvent.mouseLocation)
        case .leftMouseDragged:
            onLeftDrag?(NSEvent.mouseLocation)
        case .leftMouseUp:
            onLeftUp?()
        case .rightMouseDown:
            onRightClick?()
        case .otherMouseDown:
            onMiddleClick?()
        case .scrollWheel:
            let isPrecise = event.hasPreciseScrollingDeltas
            let isMomentum = !event.momentumPhase.isEmpty
            onScroll?(Double(event.scrollingDeltaX), Double(event.scrollingDeltaY), isPrecise, isMomentum)
        default:
            break
        }
    }

    private static func isPauseHotkey(_ event: NSEvent) -> Bool {
        let flags = event.modifierFlags.intersection(.deviceIndependentFlagsMask)
        let wants: NSEvent.ModifierFlags = [.command, .option]
        return flags == wants && event.charactersIgnoringModifiers?.lowercased() == "p"
    }
}
