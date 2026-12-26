import AppKit

// Only the application's own key window can invoke this path. No global
// monitor, event tap, input-method access, clipboard, or accessibility APIs.
struct LocalKey {
    let position: UInt16?
    let down: Bool
    let modifiers: UInt8

    static func modifiers(_ flags: NSEvent.ModifierFlags) -> UInt8 {
        var result: UInt8 = 0
        // IOLLEvent.h device-dependent bits preserve the side. Non-Apple
        // input sources sometimes provide only the aggregate modifier flag.
        func add(_ kind: NSEvent.ModifierFlags, _ left: UInt, _ right: UInt, _ bit: UInt8) {
            guard flags.contains(kind) else { return }
            if flags.rawValue & left != 0 || flags.rawValue & right == 0 { result |= bit }
            if flags.rawValue & right != 0 { result |= bit << 4 }
        }
        add(.control, 0x01, 0x2000, 1)
        add(.shift, 0x02, 0x04, 2)
        add(.option, 0x20, 0x40, 4)
        return result
    }

    enum Decision: Equatable { case local, release, ignore, capture }

    static func decision(armed: Bool, focused: Bool, command: Bool, repeated: Bool) -> Decision {
        guard armed && focused else { return .local }
        if command { return .release }
        return repeated ? .ignore : .capture
    }
}

final class InputWindow: NSWindow {
    weak var pad: KeyboardView?
    var armed: () -> Bool = { false }
    var receive: (LocalKey) -> Void = { _ in }
    var releaseKeys: () -> Void = {}

    override func sendEvent(_ event: NSEvent) {
        guard event.type == .keyDown || event.type == .keyUp || event.type == .flagsChanged else {
            super.sendEvent(event)
            return
        }
        let flags = event.modifierFlags
        let focused = NSApp.isActive && isKeyWindow && pad != nil && firstResponder === pad
            && attachedSheet == nil
        let decision = LocalKey.decision(armed: armed(), focused: focused, command: flags.contains(.command),
                                         repeated: event.type == .keyDown && event.isARepeat)
        switch decision {
        case .local:
            super.sendEvent(event)
        case .release:
            releaseKeys()
            super.sendEvent(event)
        case .ignore:
            break // The BLE host owns repeat.
        case .capture:
            // Caps Lock is a latched flagsChanged event on macOS.
            let mods = LocalKey.modifiers(flags)
            if event.type == .flagsChanged && event.keyCode == 57 {
                receive(LocalKey(position: 57, down: true, modifiers: mods))
                receive(LocalKey(position: 57, down: false, modifiers: mods))
            } else {
                receive(LocalKey(position: event.type == .flagsChanged ? nil : event.keyCode,
                                 down: event.type == .keyDown, modifiers: mods))
            }
        }
    }
}
