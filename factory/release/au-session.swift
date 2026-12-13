import AudioToolbox
import Foundation

// au-session.swift COMPONENT STATE...
// Opens each STATE, a plug-in's own state as JUCE's Audio Unit keeps it under jucePluginState, in a session as an
// Audio Unit host saves one for the Audio Unit COMPONENT registers. Then saves that session and opens it in a new
// instance, as a project is saved and reopened. Prints one JSON line a state: every parameter's name and what each
// instance restored, by parameter ID, from 0 to 1.
// Nothing renders: pedalboard, which checks the VST3, renders as it opens an Audio Unit, and its JUCE host crashes
// on any effect with a sidechain input.
func fail(_ message: String) -> Never {
    FileHandle.standardError.write(Data("au-session.swift: \(message)\n".utf8))
    exit(1)
}

func check(_ status: OSStatus, _ call: String) {
    if status != noErr { fail("\(call) returned \(status)") }
}

let component = URL(fileURLWithPath: CommandLine.arguments[1])
guard let info = NSDictionary(contentsOf: component.appendingPathComponent("Contents/Info.plist")),
      let entry = (info["AudioComponents"] as? [[String: Any]])?.first else {
    fail("\(component.path) declares no Audio Unit")
}
func code(_ key: String) -> OSType {
    if let number = entry[key] as? NSNumber { return number.uint32Value }
    return (entry[key] as? String ?? "").utf8.reduce(0) { $0 << 8 | OSType($1) }
}
var description = AudioComponentDescription(componentType: code("type"), componentSubType: code("subtype"),
                                            componentManufacturer: code("manufacturer"), componentFlags: 0,
                                            componentFlagsMask: 0)
guard let registered = AudioComponentFindNext(nil, &description) else {
    fail("no Audio Unit is registered as \(component.path) declares")
}
// The system opens one copy of an Audio Unit, the newest: another copy installed beside this one would be checked
// in its place.
var version: UInt32 = 0
check(AudioComponentGetVersion(registered, &version), "AudioComponentGetVersion")
let declared = (entry["version"] as? NSNumber)?.uint32Value
if version != declared {
    fail("the registered Audio Unit is version \(version), not the \(declared.map(String.init) ?? "none") that "
         + "\(component.path) declares")
}

func open() -> AudioUnit {
    var unit: AudioUnit?
    check(AudioComponentInstanceNew(registered, &unit), "AudioComponentInstanceNew")
    check(AudioUnitInitialize(unit!), "AudioUnitInitialize")
    return unit!
}

func close(_ unit: AudioUnit) {
    AudioUnitUninitialize(unit)
    AudioComponentInstanceDispose(unit)
}

func session(_ unit: AudioUnit) -> NSMutableDictionary {
    var saved: Unmanaged<CFPropertyList>?
    var size = UInt32(MemoryLayout<Unmanaged<CFPropertyList>?>.size)
    check(AudioUnitGetProperty(unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &saved, &size),
          "AudioUnitGetProperty(ClassInfo)")
    return (saved!.takeRetainedValue() as! NSDictionary).mutableCopy() as! NSMutableDictionary
}

func restore(_ unit: AudioUnit, _ saved: NSDictionary) {
    var list = Unmanaged<CFPropertyList>.passUnretained(saved)
    check(AudioUnitSetProperty(unit, kAudioUnitProperty_ClassInfo, kAudioUnitScope_Global, 0, &list,
                               UInt32(MemoryLayout<Unmanaged<CFPropertyList>>.size)), "AudioUnitSetProperty(ClassInfo)")
}

func parameters(_ unit: AudioUnit) -> (names: [String: String], values: [String: Double]) {
    var size: UInt32 = 0
    check(AudioUnitGetPropertyInfo(unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &size, nil),
          "AudioUnitGetPropertyInfo(ParameterList)")
    guard size > 0 else { return ([:], [:]) }
    var ids = [AudioUnitParameterID](repeating: 0, count: Int(size) / MemoryLayout<AudioUnitParameterID>.size)
    check(AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterList, kAudioUnitScope_Global, 0, &ids, &size),
          "AudioUnitGetProperty(ParameterList)")
    var names: [String: String] = [:]
    var values: [String: Double] = [:]
    for id in ids {
        var parameter = AudioUnitParameterInfo()
        var infoSize = UInt32(MemoryLayout<AudioUnitParameterInfo>.size)
        check(AudioUnitGetProperty(unit, kAudioUnitProperty_ParameterInfo, kAudioUnitScope_Global, id, &parameter,
                                   &infoSize), "AudioUnitGetProperty(ParameterInfo)")
        var name = withUnsafeBytes(of: parameter.name) { String(cString: $0.bindMemory(to: CChar.self).baseAddress!) }
        if parameter.flags.contains(.flag_HasCFNameString), let cfName = parameter.cfNameString {
            let owned = parameter.flags.contains(.flag_CFNameRelease)
            name = (owned ? cfName.takeRetainedValue() : cfName.takeUnretainedValue()) as String
        }
        var value: AudioUnitParameterValue = 0
        check(AudioUnitGetParameter(unit, id, kAudioUnitScope_Global, 0, &value), "AudioUnitGetParameter")
        let span = parameter.maxValue - parameter.minValue
        names[String(id)] = name
        values[String(id)] = Double(span > 0 ? (value - parameter.minValue) / span : value)
    }
    return (names, values)
}

for path in CommandLine.arguments.dropFirst(2) {
    let state = try Data(contentsOf: URL(fileURLWithPath: path))
    let first = open()
    let opened = session(first)
    opened["jucePluginState"] = state
    restore(first, opened)
    let restored = parameters(first)
    let saved = session(first)
    close(first)
    let second = open()
    restore(second, saved)
    let reopened = parameters(second)
    let preserved = saved["jucePluginState"] as? Data == state && session(second)["jucePluginState"] as? Data == state
    close(second)
    let line = try JSONSerialization.data(withJSONObject: ["names": restored.names, "restored": restored.values,
                                                           "reopened": reopened.values, "preservedState": preserved],
                                          options: [.sortedKeys])
    print(String(decoding: line, as: UTF8.self))
}
