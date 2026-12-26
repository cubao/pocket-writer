import AppKit

final class Surface: NSView {
    override var isFlipped: Bool { true }
    override func draw(_ dirtyRect: NSRect) {
        Palette.background.setFill()
        bounds.fill()
        Palette.edge.setFill()
        NSRect(x: 24, y: 87, width: bounds.width - 48, height: 1).fill()
    }
}

final class ActionButton: NSButton {
    var primary = false { didSet { needsDisplay = true } }
    init(frame: NSRect, target: AnyObject, action: Selector) {
        super.init(frame: frame)
        self.target = target
        self.action = action
        isBordered = false
        setButtonType(.momentaryPushIn)
        focusRingType = .exterior
    }
    required init?(coder: NSCoder) { fatalError() }

    override func draw(_ dirtyRect: NSRect) {
        let fill = primary ? Palette.button : Palette.surface
        pill(bounds, radius: 9, color: isHighlighted ? fill.withAlphaComponent(0.7) : fill)
        drawLabel(title, in: bounds, font: .systemFont(ofSize: 14, weight: .semibold),
                  color: isEnabled ? (primary ? .white : Palette.ink) : Palette.secondary)
    }

    func showInputAction(_ session: Peripheral.Session, testing: Bool) {
        switch session.phase {
        case .idle, .failed, .denied:
            title = testing ? "结束试按" : "本机试按"
            isEnabled = true
        case .forwarding:
            title = "暂停输入"
            isEnabled = true
        default:
            title = session.hasForwarded || session.phase == .paused ? "继续输入" : "开始输入"
            isEnabled = session.canArm
        }
        primary = session.canArm
    }
}

final class Indicator: NSView {
    var text = "" { didSet { needsDisplay = true } }
    var active = false { didSet { needsDisplay = true } }
    var problem = false { didSet { needsDisplay = true } }
    override func draw(_ dirtyRect: NSRect) {
        let color = problem ? Palette.alert : (active ? Palette.teal : Palette.secondary)
        pill(bounds, radius: bounds.height / 2, color: active ? Palette.highlight : Palette.surface)
        pill(NSRect(x: 11, y: bounds.midY - 4, width: 8, height: 8), radius: 4, color: color)
        drawLabel(text, in: bounds.insetBy(dx: 11, dy: 0).offsetBy(dx: 6, dy: 0),
                  font: .systemFont(ofSize: 12, weight: .medium), color: color)
    }
}

@MainActor final class WindowController: NSObject, NSWindowDelegate {
    let radio = Peripheral()
    let surface = Surface(frame: NSRect(x: 0, y: 0, width: 764, height: 552))
    let window: InputWindow
    let pad = KeyboardView(frame: NSRect(x: 24, y: 184, width: 716, height: 282))
    let indicator = Indicator(frame: NSRect(x: 215, y: 40, width: 98, height: 27))
    let heading = NSTextField(labelWithString: "")
    let hint = NSTextField(wrappingLabelWithString: "")
    let footnote = NSTextField(labelWithString: "")
    private var broadcast: ActionButton!
    private var action: ActionButton!
    private var layouts: NSSegmentedControl!
    private static let layoutKey = "useDvorakMod"
    private let preferences: UserDefaults?
    private var testing = false
    private var local = Keyboard()
    private var active: Bool { testing || radio.phase == .forwarding }

    init(preferences: UserDefaults?) {
        self.preferences = preferences
        window = InputWindow(contentRect: surface.bounds, styleMask: [.titled, .closable, .miniaturizable,
                             .fullSizeContentView], backing: .buffered, defer: false)
        super.init()
        window.title = "Pocket Keys"
        window.titleVisibility = .hidden
        window.titlebarAppearsTransparent = true
        window.contentView = surface
        window.delegate = self
        window.isReleasedWhenClosed = false
        window.center()
        window.pad = pad
        radio.setDvorak(preferences?.bool(forKey: Self.layoutKey) ?? false)
        window.armed = { [weak self] in self?.active ?? false }
        window.receive = { [weak self] in self?.receive($0) }
        window.releaseKeys = { [weak self] in self?.releaseKeys() }
        pad.lostFocus = { [weak self] in self?.pause() }
        pad.tap = { [weak self] code, flags in self?.tap(code, flags) }
        pad.setAccessibilityLabel("按键预览")
        pad.setAccessibilityElement(true)
        pad.setAccessibilityRole(.group)

        let mark = NSImageView(frame: NSRect(x: 24, y: 35, width: 43, height: 36))
        mark.image = NSImage(systemSymbolName: "keyboard", accessibilityDescription: nil)
        mark.symbolConfiguration = .init(pointSize: 30, weight: .medium)
        mark.contentTintColor = Palette.teal
        surface.addSubview(mark)
        place(NSTextField(labelWithString: "Pocket Keys"), 76, 38, 139, 30, 21, .bold)
        surface.addSubview(indicator)
        broadcast = ActionButton(frame: NSRect(x: 614, y: 34, width: 126, height: 38),
                                 target: self, action: #selector(toggleBroadcast))
        surface.addSubview(broadcast)

        place(heading, 24, 104, 576, 32, 22, .semibold)
        place(hint, 24, 141, 585, 42, 13, .regular, Palette.secondary)
        action = ActionButton(frame: NSRect(x: 614, y: 112, width: 126, height: 40),
                              target: self, action: #selector(toggleInput))
        surface.addSubview(action)
        surface.addSubview(pad)

        place(NSTextField(labelWithString: "发送布局"), 24, 486, 64, 26, 13, .medium)
        layouts = NSSegmentedControl(labels: ["原始键位", "Dvorak (Mod)"], trackingMode: .selectOne,
                                     target: self, action: #selector(changeLayout))
        layouts.segmentStyle = .rounded
        layouts.selectedSegment = 0
        layouts.setWidth(84, forSegment: 0)
        layouts.setWidth(114, forSegment: 1)
        layouts.frame = NSRect(x: 90, y: 481, width: 210, height: 30)
        layouts.setAccessibilityLabel("发送布局")
        surface.addSubview(layouts)
        let privacy = NSTextField(labelWithString: "⌘ 快捷键留在 Mac   ·   离开窗口自动暂停")
        privacy.alignment = .right
        place(privacy, 320, 486, 420, 24, 13, .regular, Palette.secondary)
        place(footnote, 24, 515, 712, 23, 12, .regular, Palette.secondary)

        radio.changed = { [weak self] in
            guard let self else { return }
            if self.radio.running { self.testing = false }
            self.refresh()
        }
        for event in [NSWorkspace.willSleepNotification, NSWorkspace.sessionDidResignActiveNotification,
                      NSWorkspace.screensDidSleepNotification] {
            NSWorkspace.shared.notificationCenter.addObserver(self, selector: #selector(willSleep),
                                                              name: event, object: nil)
        }
        refresh()
    }

    private func place(_ label: NSTextField, _ x: CGFloat, _ y: CGFloat,
                       _ width: CGFloat, _ height: CGFloat, _ font: CGFloat,
                       _ weight: NSFont.Weight, _ color: NSColor = Palette.ink) {
        label.frame = NSRect(x: x, y: y, width: width, height: height)
        label.font = NSFont.systemFont(ofSize: font, weight: weight)
        label.textColor = color
        surface.addSubview(label)
    }

    func refresh() {
        let phase = radio.phase
        var state = "未开启", title = "让 Mac 成为蓝牙键盘"
        var detail = "开始广播后，在 X4 正文页按右键扫描，选择 Pocket Keys。"
        switch phase {
        case .idle: break
        case .starting:
            state = "准备中"
            title = "正在开启蓝牙键盘"
            detail = "首次使用时，请在系统提示中允许蓝牙访问。"
        case .advertising:
            state = "广播中"
            title = "在 X4 选择 Pocket Keys"
            detail = "正文页按右键扫描。设备也可能显示为 Mac 名称。请在系统配对框中完成配对。"
        case .ready:
            state = "已连接"
            title = "接收端已订阅键盘"
            detail = "请核对 X4 已显示连接，再点「开始输入」。接收端不对时请关闭广播。"
        case .forwarding:
            state = "发送中"
            title = "可以打字了"
            detail = "只发送当前窗口中的按键。可点下方按键，或用 fn + F1 / F2 操作菜单和输入法。"
        case .paused:
            state = "已暂停"
            title = "按键已释放"
            detail = "确认接收端后，点「继续输入」。暂停期间按下的键不会补发。"
        case .suspended:
            state = "等待唤醒"
            title = "接收端已暂停键盘"
            detail = "唤醒接收端后，再继续输入。"
        case .denied, .failed:
            state = phase == .denied ? "需要权限" : "启动失败"
            title = "暂时无法使用蓝牙键盘"
        }
        if radio.session.waitingForReconnect {
            state = "等待重连"
            title = "蓝牙连接已断开"
            detail = "请唤醒 X4。若未自动连接，在 X4 正文按右键重扫，选择 Pocket Keys。连接后可继续输入。"
        } else if !radio.note.isEmpty { detail = radio.note }
        if testing {
            state = "本机试按"
            title = "检查键位"
            detail = "按键只在下方高亮，不开蓝牙，不发送给任何设备。"
        }
        indicator.text = state
        indicator.active = !testing && [.advertising, .ready, .forwarding].contains(phase)
        indicator.problem = !testing && (phase == .failed || phase == .denied)
        indicator.setAccessibilityLabel(state)
        heading.stringValue = title
        hint.stringValue = detail
        broadcast.title = radio.running ? "关闭广播" : (phase == .idle ? "开始广播" : "重新尝试")
        if radio.hasRecipient { broadcast.title = "断开连接" }
        broadcast.primary = !radio.running
        action.showInputAction(radio.session, testing: testing)
        layouts.selectedSegment = radio.keyboard.dvorak ? 1 : 0
        pad.enabled = active
        pad.keyboard = testing ? local : radio.keyboard
        footnote.stringValue = radio.keyboard.dvorak
            ? "Mac 转为 Dvorak (Mod)，请将 X4 设为 QWERTY。Ctrl 组合键保留原键位。"
            : "按物理位置发送。若 X4 已选 Dvorak (Mod)，请保持「原始键位」。"
    }

    @objc func toggleBroadcast() {
        if radio.running { radio.stop() }
        else { pause(); radio.start() }
    }

    @objc func toggleInput() {
        if active { pause(); return }
        guard window.isKeyWindow, NSApp.isActive else { return }
        if radio.canArm { radio.arm() }
        else { beginLocalTest() }
        if active && !window.makeFirstResponder(pad) { pause() }
    }

    func beginLocalTest() {
        guard !radio.running else { return }
        testing = true
        local.reset(dvorak: radio.keyboard.dvorak)
        refresh()
    }

    @objc func changeLayout() {
        // pause() refreshes all controls, including the previous selection.
        let selected = layouts.selectedSegment == 1
        pause()
        radio.setDvorak(selected)
        preferences?.set(selected, forKey: Self.layoutKey)
    }

    func pause() {
        if testing { local.reset(); testing = false; refresh() }
        radio.pause()
    }

    private func releaseKeys() {
        if testing { local.reset() }
        else if radio.phase == .forwarding { radio.release() }
        pad.keyboard = testing ? local : radio.keyboard
    }

    func receive(_ event: LocalKey) {
        guard active else { return }
        if testing {
            do {
                _ = try local.update(position: event.position, down: event.down, modifiers: event.modifiers)
            } catch {
                local.reset()
            }
        } else {
            radio.event(position: event.position, down: event.down, modifiers: event.modifiers)
        }
        pad.keyboard = testing ? local : radio.keyboard
    }

    private func tap(_ code: UInt16?, _ flags: UInt8) {
        let keyboard = testing ? local : radio.keyboard
        guard active, keyboard.held.isEmpty else { return }
        receive(LocalKey(position: code, down: true, modifiers: keyboard.modifiers | flags))
        receive(LocalKey(position: code, down: false, modifiers: keyboard.modifiers))
    }

    @objc private func willSleep(_ note: Notification) { pause() }
    func windowDidBecomeKey(_ notification: Notification) { refresh() }
    func windowDidResignKey(_ notification: Notification) { pause() }
    func windowWillClose(_ notification: Notification) { pause(); radio.stop() }
}
