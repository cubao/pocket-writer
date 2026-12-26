import Foundation

@main enum KeyboardTests {
    static func main() throws {
        precondition(Keys.usage.count == 128)
        precondition(Keys.usage[0x7a] == 58 && Keys.usage[0x78] == 59)
        precondition(Keys.usage[0x35] == 41 && Keys.usage[0x30] == 43)
        precondition(Keys.usage[0x7b...0x7e] == [80, 79, 81, 82])
        precondition(Set(dvorakMod) == Set((0..<57).map(UInt8.init)))
        var kb = Keyboard()
        func change(_ code: UInt16? = nil, _ down: Bool = true, _ mods: UInt8 = 0) throws -> Data? {
            try kb.update(position: code, down: down, modifiers: mods)
        }
        func expect(_ value: Data?, _ expected: [UInt8]) {
            precondition(value == Data(expected + Array(repeating: 0, count: 8 - expected.count)))
        }
        expect(try change(0x03), [0, 0, 9])
        let dupe = try change(0x03)
        precondition(dupe == nil)
        expect(try change(0x00), [0, 0, 9, 4])
        expect(try change(0x03, false), [0, 0, 4])
        expect(try change(0x00, false), [])
        kb.reset(dvorak: true)
        expect(try change(0x03), [0, 0, 12])
        expect(try change(nil, true, 1), [1, 0, 12])
        expect(try change(1, true, 1), [1, 0, 12, 22])
        expect(try change(0x03, false, 1), [1, 0, 22])
        expect(try change(1, false), [])
        expect(try change(0x0c, true, 2), [2, 0, 51])
        kb.reset()
        for n in 0..<6 { _ = try change(UInt16(n)) }
        do {
            _ = try change(6)
            fatalError("Seventh simultaneous key was accepted")
        } catch Keyboard.InputError.tooManyKeys {}
        kb.reset()
        precondition(kb.report == Keys.neutral)
        var box = Outbox()
        let down = try change(0)!
        let up = try change(0, false)!
        precondition(box.append(down) && box.append(up))
        box.drain { _ in false }
        box.drain { _ in fatalError("Unexpected retry before ready") }
        var delivered: [Data] = []
        box.drain(ready: true) { delivered.append($0); return true }
        precondition(delivered == [down, up])
        for _ in 0..<Outbox.capacity { precondition(box.append(down)) }
        precondition(!box.append(up) && box.pending == [Keys.neutral])
        box.drain { _ in false }
        precondition(box.append(down))
        box.release()
        box.drain(ready: true) { precondition($0 == Keys.neutral); return true }
        precondition(box.pending.isEmpty)

        // The C++ contract test consumes synthetic HID packets only.
        let output = URL(fileURLWithPath: CommandLine.arguments[1])
        for localDvorak in [false, true] {
            kb.reset(dvorak: localDvorak)
            var bytes = Data([UInt8(Keys.reportMap.count)]) + Keys.reportMap
            func key(_ pos: UInt16, _ mods: UInt8 = 0) throws {
                if mods != 0 { bytes.append(try change(nil, true, mods)!) }
                bytes.append(try change(pos, true, mods)!)
                bytes.append(try change(pos, false, mods)!)
                if mods != 0 { bytes.append(try change()!) }
            }
            // US positions f ; f v a s SPACE -> i nihao SPACE.
            for pos: UInt16 in [3, 41, 3, 9, 0, 1, 49] { try key(pos) }
            try key(1, 1) // physical Ctrl+S
            try key(120) // F2
            try key(3)
            try key(5, 2)
            try key(53) // Esc
            try key(12, 2)
            try key(43)
            try key(36) // :w
            try bytes.write(to: output.appendingPathComponent(localDvorak ? "local.hid" : "physical.hid"))
        }
        print("Swift HID mappings, simultaneous keys, release and backpressure passed.")
    }
}
