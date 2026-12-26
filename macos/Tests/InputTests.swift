import AppKit

@main enum InputTests {
    @MainActor static func main() {
        // Check all focus/command/repeat combinations without capturing an actual keystroke.
        for mask in 0..<16 {
            let armed = mask & 1 != 0
            let focused = mask & 2 != 0
            let command = mask & 4 != 0
            let repeated = mask & 8 != 0
            let result = LocalKey.decision(armed: armed, focused: focused, command: command, repeated: repeated)
            if !armed || !focused { precondition(result == .local) }
            else if command { precondition(result == .release) }
            else if repeated { precondition(result == .ignore) }
            else { precondition(result == .capture) }
        }
        precondition(LocalKey.modifiers([.shift, .control, .option]) == 7)
        precondition(LocalKey.modifiers([.function, .command, .capsLock]) == 0)
        precondition(LocalKey.modifiers([.shift, .init(rawValue: 0x04)]) == 32)
        precondition(LocalKey.modifiers([.control, .init(rawValue: 0x2000)]) == 16)
        precondition(LocalKey.modifiers([.shift, .init(rawValue: 0x06)]) == 34)
        precondition(LocalKey.modifiers([.option, .init(rawValue: 0x40)]) == 64)

        // No manager is created until start(). Idle input, even if accidentally
        // passed to the peripheral directly, must not be saved for a later peer.
        let radio = Peripheral()
        radio.arm()
        radio.event(position: 3, down: true, modifiers: 2)
        precondition(!radio.running && radio.phase == .idle && radio.keyboard.report == Keys.neutral)
        radio.setDvorak(true)
        radio.stop()
        precondition(!radio.hasRecipient && radio.keyboard.dvorak && radio.keyboard.held.isEmpty)
        print("Input focus, Command shortcuts, modifiers and offline gating passed.")
    }
}
