// Records one app's windows (only those, no desktop) plus that app's audio to an .mov via ScreenCaptureKit.
// Usage: rec <bundle-id> <seconds> <out.mov> [fps]
import Foundation
import ScreenCaptureKit
import AVFoundation

final class Delegate: NSObject, SCRecordingOutputDelegate, SCStreamOutput, SCStreamDelegate {
    func recordingOutputDidStartRecording(_ o: SCRecordingOutput) { FileHandle.standardError.write("REC_START \(Date().timeIntervalSince1970)\n".data(using: .utf8)!) }
    func recordingOutput(_ o: SCRecordingOutput, didFailWithError e: Error) { FileHandle.standardError.write("REC_FAIL \(e)\n".data(using: .utf8)!) }
    func recordingOutputDidFinishRecording(_ o: SCRecordingOutput) { FileHandle.standardError.write("REC_DONE\n".data(using: .utf8)!) }
    var wav: AVAudioFile?
    var wavURL: URL?
    var firstAudioPTS: Double = -1
    var firstVideoPTS: Double = -1
    func stream(_ s: SCStream, didOutputSampleBuffer b: CMSampleBuffer, of t: SCStreamOutputType) {
        guard b.isValid else { return }
        let pts = CMSampleBufferGetPresentationTimeStamp(b).seconds
        if t == .screen {
            if firstVideoPTS < 0 { firstVideoPTS = pts; FileHandle.standardError.write("FIRST_VIDEO_PTS \(pts)\n".data(using: .utf8)!) }
            return
        }
        guard t == .audio, let desc = CMSampleBufferGetFormatDescription(b),
              let asbd = CMAudioFormatDescriptionGetStreamBasicDescription(desc) else { return }
        let fmt = AVAudioFormat(streamDescription: asbd)!
        let frames = AVAudioFrameCount(CMSampleBufferGetNumSamples(b))
        guard let pcm = AVAudioPCMBuffer(pcmFormat: fmt, frameCapacity: frames) else { return }
        pcm.frameLength = frames
        CMSampleBufferCopyPCMDataIntoAudioBufferList(b, at: 0, frameCount: Int32(frames), into: pcm.mutableAudioBufferList)
        if wav == nil, let url = wavURL {
            firstAudioPTS = pts
            FileHandle.standardError.write("FIRST_AUDIO_PTS \(pts)\n".data(using: .utf8)!)
            wav = try? AVAudioFile(forWriting: url, settings: fmt.settings, commonFormat: .pcmFormatFloat32, interleaved: fmt.isInterleaved)
        }
        try? wav?.write(from: pcm)
    }
    func stream(_ s: SCStream, didStopWithError e: Error) { FileHandle.standardError.write("STREAM_STOP \(e)\n".data(using: .utf8)!) }
}

setvbuf(stdout, nil, _IOLBF, 0)  // the window list must reach the log as soon as capture starts
let args = CommandLine.arguments
guard args.count >= 4 else { print("usage: rec <bundle> <seconds> <out.mov> [fps]"); exit(2) }
let bundle = args[1]; let seconds = Double(args[2])!; let out = URL(fileURLWithPath: args[3])
let fps = args.count > 4 ? Int32(args[4])! : 60
let d = Delegate()
d.wavURL = out.deletingPathExtension().appendingPathExtension("wav")
let blackBG = CGColor(gray: 0, alpha: 1)
Task {
    do {
        let content = try await SCShareableContent.excludingDesktopWindows(true, onScreenWindowsOnly: true)
        guard let app = content.applications.first(where: { $0.bundleIdentifier == bundle }) else { print("app not found"); exit(1) }
        let wins = content.windows.filter { $0.owningApplication?.bundleIdentifier == bundle && $0.isOnScreen }
        guard let display = content.displays.first(where: { dsp in wins.contains { dsp.frame.intersects($0.frame) } }) ?? content.displays.first else { exit(1) }
        let filter = SCContentFilter(display: display, including: [app], exceptingWindows: [])
        let cfg = SCStreamConfiguration()
        let scale = Int(filter.pointPixelScale)
        cfg.width = Int(display.frame.width) * scale
        cfg.height = Int(display.frame.height) * scale
        cfg.minimumFrameInterval = CMTime(value: 1, timescale: fps)
        cfg.showsCursor = false
        cfg.capturesAudio = true
        cfg.sampleRate = 48000
        cfg.channelCount = 2
        cfg.queueDepth = 8
        cfg.pixelFormat = kCVPixelFormatType_32BGRA
        cfg.backgroundColor = blackBG
        let audioQ = DispatchQueue(label: "hba.rec.audio")
        let screenQ = DispatchQueue(label: "hba.rec.screen")
        let stream = SCStream(filter: filter, configuration: cfg, delegate: d)
        try stream.addStreamOutput(d, type: .audio, sampleHandlerQueue: audioQ)
        try stream.addStreamOutput(d, type: .screen, sampleHandlerQueue: screenQ)
        let rc = SCRecordingOutputConfiguration()
        rc.outputURL = out
        rc.outputFileType = .mov
        rc.videoCodecType = .hevc
        let ro = SCRecordingOutput(configuration: rc, delegate: d)
        try stream.addRecordingOutput(ro)
        try await stream.startCapture()
        print("display \(display.displayID) \(display.frame) scale \(scale) windows: " + wins.map { "\($0.windowID):\($0.title ?? "")@\($0.frame)" }.joined(separator: " | "))
        try await Task.sleep(nanoseconds: UInt64(seconds * 1e9))
        try await stream.stopCapture()
        try await Task.sleep(nanoseconds: 1_000_000_000)
        audioQ.sync { d.wav = nil }
        FileHandle.standardError.write("REC_CLOSED\n".data(using: .utf8)!)  // wav finalised: the take is complete
        exit(0)
    } catch { print("error: \(error)"); exit(1) }
}
RunLoop.main.run()
