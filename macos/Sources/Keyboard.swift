import Foundation

// Apple virtual key numbers are positions, independent of the active input
// source. Values are USB HID Keyboard/Keypad usages. Zero is local-only.
enum Keys {
    static let usage: [UInt8] = [
        // 00  A  S  D  F  H  G  Z  X  C  V  ISO  B  Q  W  E  R
        4, 22, 7, 9, 11, 10, 29, 27, 6, 25, 100, 5, 20, 26, 8, 21,
        // 10  Y  T  1  2  3  4  6  5  =  9  7  -  8  0  ]  O
        28, 23, 30, 31, 32, 33, 35, 34, 46, 38, 36, 45, 37, 39, 48, 18,
        // 20  U  [  I  P  Return  L  J  '  K  ;  \  ,  /  N  M  .
        24, 47, 12, 19, 40, 15, 13, 52, 14, 51, 49, 54, 56, 17, 16, 55,
        // 30  Tab  Space  Grave  Backspace  ...  Escape  ...  modifiers
        43, 44, 53, 42, 0, 41, 0, 0, 0, 57, 0, 0, 0, 0, 0, 0,
        // 40–5F  F17–F20, number pad, media keys kept on the Mac
        108, 99, 0, 85, 0, 87, 0, 83, 0, 0, 0, 84, 88, 0, 86, 109,
        110, 103, 98, 89, 90, 91, 92, 93, 94, 95, 111, 96, 97, 0, 0, 0,
        // 60–7F  Function keys, navigation and arrows
        62, 63, 64, 60, 65, 66, 0, 68, 0, 104, 107, 105, 0, 67, 0, 69,
        0, 106, 73, 74, 75, 76, 61, 77, 59, 78, 58, 80, 79, 81, 82, 0,
    ]

    static let neutral = Data(repeating: 0, count: 8)
    // HID over GATT carries the report ID in the Report Reference descriptor,
    // not as a ninth octet of the input characteristic.
    static let reportMap = Data([
        0x05, 0x01, 0x09, 0x06, 0xA1, 0x01, 0x85, 0x01, // Keyboard, report 1
        0x05, 0x07, 0x19, 0xE0, 0x29, 0xE7, 0x15, 0x00,
        0x25, 0x01, 0x75, 0x01, 0x95, 0x08, 0x81, 0x02, // modifiers
        0x95, 0x01, 0x75, 0x08, 0x81, 0x01,             // reserved
        0x95, 0x06, 0x75, 0x08, 0x15, 0x00, 0x25, 0x73,
        0x05, 0x07, 0x19, 0x00, 0x29, 0x73, 0x81, 0x00, // six keys
        0x05, 0x08, 0x19, 0x01, 0x29, 0x05, 0x95, 0x05,
        0x75, 0x01, 0x91, 0x02, 0x95, 0x01, 0x75, 0x03,
        0x91, 0x01, 0xC0,                               // output LEDs and padding
    ])

    static func map(_ code: UInt8, dvorak: Bool, modifiers: UInt8) -> UInt8 {
        // Match Pocket Writer's physical Ctrl shortcuts in both layouts.
        guard dvorak, modifiers & 0xDD == 0, Int(code) < dvorakMod.count else { return code }
        return dvorakMod[Int(code)]
    }
}

struct Keyboard {
    enum InputError: Error { case tooManyKeys }
    struct Key {
        let position: UInt16
        let usage: UInt8
    }

    private(set) var held: [Key] = []
    private(set) var modifiers: UInt8 = 0
    private(set) var dvorak = false

    var report: Data {
        Data([modifiers, 0] + held.map(\.usage) + Array(repeating: 0, count: 6 - held.count))
    }

    mutating func reset(dvorak: Bool? = nil) {
        held.removeAll(keepingCapacity: true)
        modifiers = 0
        if let dvorak { self.dvorak = dvorak }
    }

    // A modifier change has no key position. Bind a key to its translated
    // usage until release, even if Ctrl was pressed or released in between.
    mutating func update(position: UInt16?, down: Bool, modifiers next: UInt8) throws -> Data? {
        let changed = modifiers != next
        if let position {
            guard Int(position) < Keys.usage.count else { return nil }
            let raw = Keys.usage[Int(position)]
            guard raw != 0 else { return nil }
            if down {
                guard !held.contains(where: { $0.position == position }) else { return nil }
                let code = Keys.map(raw, dvorak: dvorak, modifiers: next)
                guard held.count < 6, !held.contains(where: { $0.usage == code }) else {
                    throw InputError.tooManyKeys
                }
                held.append(Key(position: position, usage: code))
            } else {
                guard let index = held.firstIndex(where: { $0.position == position }) else { return nil }
                held.remove(at: index)
            }
        } else if !changed {
            return nil
        }
        modifiers = next
        return report
    }
}

// Bounded, ordered backpressure. A failed CoreBluetooth update is retried
// only at the ready callback. Losing focus supersedes every pending press.
struct Outbox {
    static let capacity = 64
    private(set) var pending: [Data] = []
    private(set) var blocked = false

    mutating func append(_ report: Data) -> Bool {
        guard pending.count < Self.capacity else { release(); return false }
        pending.append(report)
        return true
    }

    mutating func release() { pending = [Keys.neutral] }

    mutating func drain(ready: Bool = false, send: (Data) -> Bool) {
        if ready { blocked = false }
        while !blocked, let first = pending.first {
            guard send(first) else { blocked = true; break }
            pending.removeFirst()
        }
    }
}
