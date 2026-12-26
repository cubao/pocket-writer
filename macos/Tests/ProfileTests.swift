import CoreBluetooth
import Foundation

@main enum ProfileTests {
    static func main() {
        let p = HIDProfile()
        var state = HIDProfile.State()
        precondition(p.service.isPrimary && p.service.characteristics?.count == 8)
        precondition(p.input.descriptors?.first?.value as? Data == Data([1, 1]))
        precondition(p.output.descriptors?.first?.value as? Data == Data([1, 2]))
        for c in p.service.characteristics! as! [CBMutableCharacteristic] {
            if c.properties.contains(.read) { precondition(c.permissions.contains(.readEncryptionRequired)) }
            if c.properties.contains(.notify) { precondition(c.properties.contains(.notifyEncryptionRequired)) }
            if c.properties.contains(.writeWithoutResponse) {
                precondition(c.permissions.contains(.writeEncryptionRequired))
            }
        }
        precondition(p.read(p.input, state: state, offset: 0).1 == Keys.neutral)
        // ESP32-C3 starts at MTU 23 and must continue reading the report map.
        var data = Data()
        while data.count < Keys.reportMap.count {
            let result = p.read(p.map, state: state, offset: data.count)
            precondition(result.0 == .success)
            data += result.1!.prefix(22)
        }
        precondition(data == Keys.reportMap)
        precondition(p.read(p.map, state: state, offset: data.count).1 == Data())
        precondition(p.read(p.map, state: state, offset: data.count + 1).0 == .invalidOffset)
        precondition(p.read(p.control, state: state, offset: 0).0 == .readNotPermitted)
        precondition(p.write(p.input, state: &state, offset: 0, data: Data([0])) == .writeNotPermitted)
        precondition(p.write(p.mode, state: &state, offset: 1, data: Data([0])) == .invalidOffset)
        precondition(p.write(p.mode, state: &state, offset: 0, data: nil) == .invalidAttributeValueLength)
        precondition(p.write(p.mode, state: &state, offset: 0, data: Data([2])) != .success)
        precondition(state.reportMode && !state.suspended)
        precondition(p.write(p.mode, state: &state, offset: 0, data: Data([0])) == .success)
        precondition(!state.reportMode)
        precondition(p.write(p.control, state: &state, offset: 0, data: Data([0])) == .success)
        precondition(state.suspended)
        precondition(p.write(p.output, state: &state, offset: 0, data: Data([255])) == .success)
        precondition(p.read(p.bootOutput, state: state, offset: 0).1 == Data([31]))
        print("HID service, encryption flags, Report References, ATT offsets, Boot and suspend checks passed.")
    }
}
