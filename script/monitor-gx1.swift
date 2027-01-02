// Run with "swift script/monitor-gx1.swift" on macOS. Press one switch at
// a time and note the order. Listen only, without opening audio or MIDI out.
import CoreMIDI
import Foundation

var client = MIDIClientRef()
let status = MIDIClientCreateWithBlock("Studio GX-1 monitor" as CFString, &client) { _ in }
guard status == noErr else {
    print("CoreMIDI client failed (\(status))")
    exit(1)
}
var connected = 0
let start = DispatchTime.now().uptimeNanoseconds
for index in 0..<MIDIGetNumberOfSources() {
    let source = MIDIGetSource(index)
    var property: Unmanaged<CFString>?
    MIDIObjectGetStringProperty(source, kMIDIPropertyDisplayName, &property)
    guard let name = property?.takeRetainedValue() as String?,
          name.uppercased().split(separator: " ").contains("GX-1") else { continue }

    var port = MIDIPortRef()
    let created = MIDIInputPortCreateWithBlock(client, name as CFString, &port) { list, _ in
        for packet in list.unsafeSequence() {
            let bytes = packet.bytes().filter { $0 != 0xf8 && $0 != 0xfe }
            guard let first = bytes.first else { continue }
            let ms = (DispatchTime.now().uptimeNanoseconds - start) / 1_000_000
            let message = first == 0xf0 || bytes.count > 32
                ? "[\(bytes.count) bytes, payload omitted]"
                : bytes.map { String(format: "%02X", $0) }.joined(separator: " ")
            print("\(ms) ms  \(name)  \(message)")
            fflush(stdout)
        }
    }
    let result = created == noErr ? MIDIPortConnectSource(port, source, nil) : created
    if result == noErr {
        connected += 1
        print("Listening on \(name)")
    } else {
        print("Could not open \(name) (\(result))")
    }
}
guard connected > 0 else {
    print("No GX-1 source open. Connect USB or pair Bluetooth MIDI in macOS, then retry.")
    exit(2)
}
print("Press each switch separately, then sweep the pedal. Ctrl-C to stop.")
fflush(stdout)
RunLoop.current.run()
