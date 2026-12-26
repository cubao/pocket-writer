import CoreBluetooth
import Foundation

// Public CoreBluetooth GATT attributes. The service is the full Bluetooth
// base UUID for HID. Use the assigned 16-bit form in the small advertising PDU.
final class HIDProfile {
    static let advertisedID = CBUUID(string: "1812")
    static let serviceID = CBUUID(string: "00001812-0000-1000-8000-00805F9B34FB")
    let service = CBMutableService(type: serviceID, primary: true)

    static func characteristic(_ id: String, _ properties: CBCharacteristicProperties)
        -> CBMutableCharacteristic {
        var permissions: CBAttributePermissions = []
        if properties.contains(.read) { permissions.formUnion([.readable, .readEncryptionRequired]) }
        if !properties.isDisjoint(with: [.write, .writeWithoutResponse]) {
            permissions.formUnion([.writeable, .writeEncryptionRequired])
        }
        return CBMutableCharacteristic(type: CBUUID(string: id), properties: properties,
                                       value: nil, permissions: permissions)
    }

    let information = characteristic("2A4A", [.read])
    let map = characteristic("2A4B", [.read])
    let control = characteristic("2A4C", [.writeWithoutResponse])
    let mode = characteristic("2A4E", [.read, .writeWithoutResponse])
    let input = characteristic("2A4D", [.read, .notify, .notifyEncryptionRequired])
    let output = characteristic("2A4D", [.read, .write, .writeWithoutResponse])
    let bootInput = characteristic("2A22", [.read, .notify, .notifyEncryptionRequired])
    let bootOutput = characteristic("2A32", [.read, .write, .writeWithoutResponse])

    init() {
        let reference = CBUUID(string: "2908")
        input.descriptors = [CBMutableDescriptor(type: reference, value: Data([1, 1]))]
        output.descriptors = [CBMutableDescriptor(type: reference, value: Data([1, 2]))]
        service.characteristics = [information, map, control, mode, input, output, bootInput, bootOutput]
    }

    struct State: Equatable {
        var reportMode = true
        var suspended = false
        var leds: UInt8 = 0
    }

    func read(_ characteristic: CBCharacteristic, state: State, offset: Int) -> (CBATTError.Code, Data?) {
        let data: Data
        if characteristic === information {
            data = Data([0x11, 0x01, 0, 2]) // HID 1.11, country unspecified, normally connectable
        } else if characteristic === map {
            data = Keys.reportMap
        } else if characteristic === mode {
            data = Data([state.reportMode ? 1 : 0])
        } else if characteristic === output || characteristic === bootOutput {
            data = Data([state.leds])
        } else if characteristic === input || characteristic === bootInput {
            // Live input is only delivered by a targeted encrypted notification.
            data = Keys.neutral
        } else {
            return (.readNotPermitted, nil)
        }
        guard (0...data.count).contains(offset) else { return (.invalidOffset, nil) }
        return (.success, Data(data.dropFirst(offset)))
    }

    func write(_ characteristic: CBCharacteristic, state: inout State, offset: Int, data: Data?)
        -> CBATTError.Code {
        guard offset == 0 else { return .invalidOffset }
        guard let data, data.count == 1, let byte = data.first else { return .invalidAttributeValueLength }
        if characteristic === control || characteristic === mode {
            guard byte <= 1 else { return .unlikelyError }
            if characteristic === mode { state.reportMode = byte == 1 }
            else { state.suspended = byte == 0 }
        } else if characteristic === output || characteristic === bootOutput {
            state.leds = byte & 0x1f
        } else {
            return .writeNotPermitted
        }
        return .success
    }
}
