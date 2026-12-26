import CoreBluetooth
import Foundation

// All delegate calls and input arrive on the main thread. No keys are sent
// merely because a central has discovered or subscribed to the service.
final class Peripheral: NSObject, CBPeripheralManagerDelegate {
    enum Phase: String {
        case idle, starting, advertising, ready, forwarding, paused, suspended, failed, denied
    }

    // A loss of subscription ends the connection, not the user's writing
    // session. A fresh subscription must still be explicitly armed.
    struct Session {
        private(set) var phase: Phase = .idle
        private(set) var hasForwarded = false
        var canArm: Bool { phase == .ready || phase == .paused }
        var waitingForReconnect: Bool { hasForwarded && (phase == .starting || phase == .advertising) }
        var onSubscribe: Phase { hasForwarded ? .paused : .ready }

        mutating func transition(to next: Phase) {
            if next == .forwarding { hasForwarded = true }
            if next == .idle || next == .failed || next == .denied { hasForwarded = false }
            phase = next
        }
    }

    static let localName = "Pocket Keys"
    private(set) var session = Session()
    var phase: Phase { session.phase }
    private(set) var note = ""
    private(set) var keyboard = Keyboard()
    var changed: () -> Void = {}
    var milestone: (String) -> Void = { _ in }
    private var manager: CBPeripheralManager?
    private var profile: HIDProfile?
    private var central: CBCentral?
    private var subscriptions: Set<ObjectIdentifier> = []
    private var preferences: [UUID: HIDProfile.State] = [:]
    private var outbox = Outbox()
    private var timer: Timer?
    private var started = false
    private var announcing = false

    var running: Bool { manager != nil }
    var hasRecipient: Bool { central != nil }
    var canArm: Bool { session.canArm }

    private func set(_ value: Phase, _ message: String = "") {
        session.transition(to: value)
        note = message
        milestone(value.rawValue)
        changed()
    }

    func start() {
        guard manager == nil else { return }
        manager = CBPeripheralManager(delegate: self, queue: .main,
                                      options: [CBPeripheralManagerOptionShowPowerAlertKey: false])
        set(.starting)
    }

    private func clearPeer() {
        timer?.invalidate()
        timer = nil
        outbox = Outbox()
        central = nil
        subscriptions.removeAll()
        preferences.removeAll()
        keyboard.reset()
    }

    func stop() {
        if let manager {
            if manager.state == .poweredOn {
                if hasRecipient { release() }
                manager.stopAdvertising()
                manager.removeAllServices()
            }
            manager.delegate = nil
        }
        manager = nil
        clearPeer()
        started = false
        announcing = false
        profile = nil
        set(.idle)
    }

    private func fail(_ message: String, denied: Bool = false) {
        stop()
        set(denied ? .denied : .failed, message)
    }

    func setDvorak(_ enabled: Bool) {
        if phase == .forwarding { pause("布局已切换，请确认后继续输入。") }
        keyboard.reset(dvorak: enabled)
        changed()
    }

    private func advertise() {
        guard let manager, manager.state == .poweredOn, started, !announcing, !hasRecipient else { return }
        announcing = true
        manager.startAdvertising([CBAdvertisementDataLocalNameKey: Self.localName,
                                  CBAdvertisementDataServiceUUIDsKey: [HIDProfile.advertisedID]])
    }

    func peripheralManagerDidUpdateState(_ peripheral: CBPeripheralManager) {
        guard peripheral === manager else { return }
        switch peripheral.state {
        case .poweredOn:
            guard profile == nil else { return }
            let hid = HIDProfile()
            profile = hid
            milestone("poweredOn")
            peripheral.add(hid.service)
        case .poweredOff:
            fail("蓝牙已关闭。在 Mac 上打开蓝牙后重试。")
        case .unauthorized:
            fail("请在「系统设置 → 隐私与安全性 → 蓝牙」允许 Pocket Keys。", denied: true)
        case .unsupported:
            fail("此 Mac 无法充当低功耗蓝牙外设。")
        case .resetting, .unknown:
            clearPeer()
            started = false
            announcing = false
            profile = nil
            set(.starting, "正在等待系统蓝牙服务…")
        @unknown default:
            fail("系统蓝牙状态未知，请重试。")
        }
    }

    func peripheralManager(_ peripheral: CBPeripheralManager, didAdd service: CBService, error: Error?) {
        guard peripheral === manager, let profile, service === profile.service else { return }
        if let error {
            let code = (error as NSError).code
            if (error as? CBError)?.code == .uuidNotAllowed {
                return fail("macOS 不允许发布 HID 键盘服务（错误 \(code)）。")
            }
            return fail("系统未能注册键盘服务（错误 \(code)）。")
        }
        started = true
        milestone("published")
        advertise()
    }

    func peripheralManagerDidStartAdvertising(_ peripheral: CBPeripheralManager, error: Error?) {
        guard peripheral === manager else { return }
        announcing = false
        if hasRecipient { peripheral.stopAdvertising(); return }
        if let error {
            return fail("蓝牙广播失败（错误 \((error as NSError).code)），请重试。")
        }
        set(.advertising)
    }

    func peripheralManager(_ peripheral: CBPeripheralManager, didReceiveRead request: CBATTRequest) {
        guard peripheral === manager, let profile else { return }
        let state = preferences[request.central.identifier] ?? .init()
        let (result, data) = profile.read(request.characteristic, state: state, offset: request.offset)
        if let data { request.value = data }
        peripheral.respond(to: request, withResult: result)
        if request.characteristic === profile.map && request.offset == 0 { milestone("reportMapRead") }
    }

    func peripheralManager(_ peripheral: CBPeripheralManager, didReceiveWrite requests: [CBATTRequest]) {
        guard peripheral === manager, let profile, let first = requests.first else { return }
        let id = first.central.identifier
        guard central == nil || id == central?.identifier else {
            peripheral.respond(to: first, withResult: .insufficientAuthorization)
            return
        }
        let old = preferences[id] ?? .init()
        var next = old
        for request in requests {
            guard request.central.identifier == id else {
                peripheral.respond(to: first, withResult: .insufficientAuthorization)
                return
            }
            let result = profile.write(request.characteristic, state: &next,
                                       offset: request.offset, data: request.value)
            guard result == .success else {
                peripheral.respond(to: first, withResult: result)
                return
            }
        }
        // A batch is atomic. Never partially apply a protocol change.
        if next.reportMode != old.reportMode && phase == .forwarding {
            pause("接收端切换了键盘协议，请重新开始。")
        }
        if preferences[id] == nil && preferences.count >= 8 { preferences.removeAll() }
        preferences[id] = next
        peripheral.respond(to: first, withResult: .success)
        if next.suspended != old.suspended && hasRecipient {
            if next.suspended {
                release()
                set(.suspended)
            } else {
                set(.paused)
            }
        }
    }

    func peripheralManager(_ peripheral: CBPeripheralManager, central peer: CBCentral,
                           didSubscribeTo characteristic: CBCharacteristic) {
        guard peripheral === manager, let profile,
              characteristic === profile.input || characteristic === profile.bootInput,
              central == nil || central?.identifier == peer.identifier else { return }
        subscriptions.insert(ObjectIdentifier(characteristic))
        if central != nil { return }
        central = peer
        peripheral.stopAdvertising()
        announcing = false
        let state = preferences[peer.identifier] ?? .init()
        preferences = [peer.identifier: state]
        if state.suspended { set(.suspended) }
        else {
            set(session.onSubscribe, session.hasForwarded
                ? "接收端已重新订阅。请确认 X4 显示已连接，再点「继续输入」。" : "")
        }
    }

    func peripheralManager(_ peripheral: CBPeripheralManager, central peer: CBCentral,
                           didUnsubscribeFrom characteristic: CBCharacteristic) {
        guard peripheral === manager, central?.identifier == peer.identifier else { return }
        subscriptions.remove(ObjectIdentifier(characteristic))
        if !subscriptions.isEmpty {
            if phase == .forwarding { pause("接收端切换了订阅，请重新开始。") }
            return
        }
        clearPeer()
        set(.starting, "连接已断开，正在重新广播…")
        advertise()
    }

    private var destination: CBMutableCharacteristic? {
        guard let central, let profile else { return nil }
        let report = preferences[central.identifier]?.reportMode ?? true
        let preferred = report ? profile.input : profile.bootInput
        if subscriptions.contains(ObjectIdentifier(preferred)) { return preferred }
        // Some hosts only enable the Boot input. Both carry the same eight bytes.
        let other = report ? profile.bootInput : profile.input
        return subscriptions.contains(ObjectIdentifier(other)) ? other : nil
    }

    private func drain(ready: Bool = false) {
        guard let manager, manager.state == .poweredOn, let central, let destination else { return }
        outbox.drain(ready: ready) { data in
            manager.updateValue(data, for: destination, onSubscribedCentrals: [central])
        }
        if !outbox.blocked {
            timer?.invalidate()
            timer = nil
        } else if timer == nil && phase == .forwarding {
            timer = Timer.scheduledTimer(withTimeInterval: 0.8, repeats: false) { [weak self] _ in
                self?.pause("蓝牙发送超时，未发送的按键已清除。请检查文稿。")
            }
        }
    }

    func peripheralManagerIsReady(toUpdateSubscribers peripheral: CBPeripheralManager) {
        guard peripheral === manager else { return }
        drain(ready: true)
    }

    func arm() {
        guard canArm, destination != nil else { return }
        release()
        guard !outbox.blocked else { return set(.paused, "蓝牙忙，请稍后继续。") }
        set(.forwarding)
    }

    func release() {
        keyboard.reset()
        timer?.invalidate()
        timer = nil
        outbox.release()
        drain()
    }

    func pause(_ reason: String = "") {
        guard phase == .forwarding else { return }
        release()
        set(.paused, reason)
    }

    func event(position: UInt16?, down: Bool, modifiers: UInt8) {
        guard phase == .forwarding, destination != nil else { return }
        do {
            let report = try keyboard.update(position: position, down: down, modifiers: modifiers)
            guard let report else { return }
            guard outbox.append(report) else {
                return pause("输入过快，已暂停并清除待发按键。请检查文稿。")
            }
            drain()
        } catch {
            pause("同时按下的键过多。请松开所有按键后继续。")
        }
    }
}
