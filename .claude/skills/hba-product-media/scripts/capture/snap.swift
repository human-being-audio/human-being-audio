// Lossless still of one app's windows composited on black (no other apps), or of one window.
// Usage: snap <bundle-id> <out.png> [windowTitleSubstring]
import Foundation
import AppKit
import ScreenCaptureKit
import ImageIO
import UniformTypeIdentifiers

let a = CommandLine.arguments
let bundle = a[1]; let out = URL(fileURLWithPath: a[2]); let titleSub = a.count > 3 ? a[3] : nil
let black = CGColor(gray: 0, alpha: 1)
let nsapp = NSApplication.shared
Task {
    do {
        let content = try await SCShareableContent.excludingDesktopWindows(true, onScreenWindowsOnly: true)
        guard let app = content.applications.first(where: { $0.bundleIdentifier == bundle }) else { print("no app"); exit(1) }
        let wins = content.windows.filter { $0.owningApplication?.bundleIdentifier == bundle && $0.isOnScreen }
        guard let display = content.displays.first(where: { dsp in wins.contains { dsp.frame.intersects($0.frame) } }) ?? content.displays.first else { print("no display"); exit(1) }
        let filter: SCContentFilter
        if let t = titleSub, let w = content.windows.first(where: { $0.owningApplication?.bundleIdentifier == bundle && ($0.title ?? "").contains(t) }) {
            filter = SCContentFilter(desktopIndependentWindow: w)
        } else {
            filter = SCContentFilter(display: display, including: [app], exceptingWindows: [])
        }
        let cfg = SCStreamConfiguration()
        let scale = CGFloat(filter.pointPixelScale)
        cfg.width = Int(filter.contentRect.width * scale)
        cfg.height = Int(filter.contentRect.height * scale)
        cfg.showsCursor = false
        cfg.backgroundColor = black
        cfg.ignoreShadowsSingleWindow = true
        let img = try await SCScreenshotManager.captureImage(contentFilter: filter, configuration: cfg)
        let dest = CGImageDestinationCreateWithURL(out as CFURL, UTType.png.identifier as CFString, 1, nil)!
        CGImageDestinationAddImage(dest, img, nil)
        CGImageDestinationFinalize(dest)
        print("wrote \(out.path) \(img.width)x\(img.height)")
        exit(0)
    } catch { print("error \(error)"); exit(1) }
}
RunLoop.main.run()
