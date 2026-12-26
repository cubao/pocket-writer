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
        checkLayoutSwitch()
        checkResume()
    }

    @MainActor private static func checkLayoutSwitch() {
        // Exercise the real controls offscreen without opening the radio or
        // changing the preferences of a running copy.
        NSApplication.shared.setActivationPolicy(.prohibited)
        let suite = "PocketKeysTest." + UUID().uuidString
        let prefs = UserDefaults(suiteName: suite)!
        defer { prefs.removePersistentDomain(forName: suite) }
        func select(_ controller: WindowController, _ index: Int) {
            let picker = controller.surface.subviews.compactMap { $0 as? NSSegmentedControl }.first!
            picker.selectedSegment = index
            precondition(picker.sendAction(picker.action, to: picker.target))
            precondition(picker.selectedSegment == index && !controller.pad.enabled)
            precondition(controller.pad.keyboard.report == Keys.neutral)
        }
        let first = WindowController(preferences: prefs)
        precondition(!first.radio.keyboard.dvorak && !first.radio.running)
        first.beginLocalTest()
        first.receive(LocalKey(position: 3, down: true, modifiers: 2))
        precondition(first.pad.keyboard.held.first?.usage == 9)
        select(first, 1)
        let restored = WindowController(preferences: prefs)
        precondition(restored.radio.keyboard.dvorak && !restored.radio.running && !restored.pad.enabled)
        restored.beginLocalTest()
        restored.receive(LocalKey(position: 3, down: true, modifiers: 0))
        precondition(restored.pad.keyboard.held.first?.usage == 12)
        select(restored, 0)
        precondition(!WindowController(preferences: prefs).radio.keyboard.dvorak)
        print("Offscreen layout changes release held keys and restore only the layout.")
    }

    @MainActor private static func checkResume() {
        let controller = WindowController(preferences: nil)
        let button = controller.surface.subviews.compactMap { $0 as? ActionButton }
            .first { $0.title == "本机试按" }!
        var session = Peripheral.Session()
        func step(_ phase: Peripheral.Phase, _ title: String, _ enabled: Bool) {
            session.transition(to: phase)
            button.showInputAction(session, testing: false)
            precondition(!button.isHidden && button.title == title && button.isEnabled == enabled)
            precondition(button.primary == session.canArm)
        }
        step(.advertising, "开始输入", false)
        step(session.onSubscribe, "开始输入", true)
        for _ in 0..<3 {
            step(.forwarding, "暂停输入", true)
            step(.paused, "继续输入", true)
        }
        step(.starting, "继续输入", false)
        step(.advertising, "继续输入", false)
        precondition(session.waitingForReconnect && session.onSubscribe == .paused)
        step(session.onSubscribe, "继续输入", true)
        step(.suspended, "继续输入", false)
        step(.paused, "继续输入", true)
        step(.idle, "本机试按", true)
        precondition(!session.waitingForReconnect && session.onSubscribe == .ready)
        step(.advertising, "开始输入", false)
        print("Resume stays visible across focus loss, rediscovery, resubscription and suspend.")
    }
}
