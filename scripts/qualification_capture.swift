import Foundation
import CoreGraphics
import ScreenCaptureKit
import ImageIO

private struct Refusal: Error, CustomStringConvertible {
    let description: String
    init(_ description: String) { self.description = description }
}
private func rect(_ r: CGRect) -> [Double] {
    [Double(r.origin.x), Double(r.origin.y), Double(r.width), Double(r.height)]
}
private func emit(_ value: [String: Any]) throws {
    let data = try JSONSerialization.data(withJSONObject: value, options: [.sortedKeys])
    FileHandle.standardOutput.write(data)
    FileHandle.standardOutput.write(Data([10]))
}
private func unsigned(_ raw: String) throws -> UInt32 {
    guard let value = UInt32(raw), value > 0 else { throw Refusal("invalid positive ID") }
    return value
}

@main
@MainActor
struct QualificationCapture {
    static func main() async {
        do {
            let args = Array(CommandLine.arguments.dropFirst())
            // A fresh CLI process may not have initialized CoreGraphics even
            // when another process's permission probe succeeded. Establish the
            // display connection on the main actor before any SCK operation.
            let mainDisplay = CGMainDisplayID()
            guard mainDisplay != 0, CGDisplayIsActive(mainDisplay) != 0 else {
                throw Refusal("CoreGraphics main display unavailable")
            }
            if args == ["probe"] {
                var count: UInt32 = 0
                guard CGGetActiveDisplayList(0, nil, &count) == .success, count <= 32 else {
                    throw Refusal("display inventory unavailable")
                }
                var ids = [CGDirectDisplayID](repeating: 0, count: Int(count))
                guard CGGetActiveDisplayList(count, &ids, &count) == .success else {
                    throw Refusal("display inventory changed")
                }
                try emit(["authorized": CGPreflightScreenCaptureAccess(),
                          "supported": { if #available(macOS 14.0, *) { return true }; return false }(),
                          "displays": ids.prefix(Int(count)).map { ["id": $0, "bounds": rect(CGDisplayBounds($0))] }])
                return
            }
            guard #available(macOS 14.0, *) else { throw Refusal("still capture requires macOS 14") }
            try await capture(args)
        } catch {
            FileHandle.standardError.write(Data("\(error)\n".utf8))
            exit(1)
        }
    }

    @available(macOS 14.0, *)
    private static func capture(_ args: [String]) async throws {
        guard CGPreflightScreenCaptureAccess() else { throw Refusal("Screen Recording not authorized") }
        guard let mode = args.first,
              (mode == "window" && args.count == 4) || (mode == "display" && args.count == 3),
              let path = args.last, path.hasPrefix("/") else { throw Refusal("invalid capture request") }
        let url = URL(fileURLWithPath: path)
        guard !FileManager.default.fileExists(atPath: path) else { throw Refusal("output already exists") }
        let content = try await SCShareableContent.excludingDesktopWindows(false, onScreenWindowsOnly: true)
        let filter: SCContentFilter
        var scope: [String: Any]
        let bounds: CGRect
        if mode == "window" {
            let pid = try unsigned(args[1])
            let wid = try unsigned(args[2])
            guard let owner = Int32(exactly: pid) else { throw Refusal("PID exceeds native range") }
            let matches = content.windows.filter {
                $0.windowID == wid && $0.owningApplication?.processID == owner &&
                $0.isOnScreen && $0.windowLayer == 0
            }
            guard matches.count == 1, let window = matches.first else {
                throw Refusal("exact visible window/PID not witnessed")
            }
            // Validate geometry BEFORE constructing the framework filter. A
            // transient/offscreen or straddling window is not a safe candidate.
            let frame = window.frame
            guard !frame.isNull, !frame.isInfinite, !frame.isEmpty,
                  [frame.minX, frame.minY, frame.width, frame.height].allSatisfy({ $0.isFinite }) else {
                throw Refusal("window geometry unavailable before filter")
            }
            let containing = content.displays.filter { display in
                CGDisplayIsActive(display.displayID) != 0 &&
                CGDisplayBounds(display.displayID).contains(frame) &&
                display.frame.contains(frame)
            }
            guard containing.count == 1 else {
                throw Refusal("window not contained in exactly one active display before filter")
            }
            // Independent fresh CG identity/geometry witness. Do not invoke
            // the filter for a window that disappeared or changed placement.
            guard let rows = CGWindowListCopyWindowInfo([.optionOnScreenOnly, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]],
                  let row = rows.first(where: { ($0[kCGWindowNumber as String] as? NSNumber)?.uint32Value == wid &&
                      ($0[kCGWindowOwnerPID as String] as? NSNumber)?.int32Value == owner }),
                  let raw = row[kCGWindowBounds as String] as? [String: Any],
                  let cgFrame = CGRect(dictionaryRepresentation: raw as CFDictionary),
                  abs(cgFrame.minX-frame.minX) <= 2, abs(cgFrame.minY-frame.minY) <= 2,
                  abs(cgFrame.width-frame.width) <= 2, abs(cgFrame.height-frame.height) <= 2,
                  CGDisplayBounds(containing[0].displayID).contains(cgFrame) else {
                throw Refusal("window changed or CG geometry disagrees before filter")
            }
            filter = SCContentFilter(desktopIndependentWindow: window)
            bounds = frame
            scope = ["kind": mode, "pid": pid, "window_id": wid]
        } else {
            let did = try unsigned(args[1])
            let matches = content.displays.filter { $0.displayID == did }
            guard matches.count == 1, let display = matches.first else {
                throw Refusal("exact display unavailable")
            }
            filter = SCContentFilter(display: display, excludingWindows: [])
            bounds = display.frame
            scope = ["kind": mode, "display_id": did]
        }
        let scale = CGFloat(filter.pointPixelScale)
        let size = filter.contentRect.size
        guard scale.isFinite, scale > 0, size.width.isFinite, size.height.isFinite,
              size.width > 0, size.height > 0,
              size.width * scale <= 8192, size.height * scale <= 8192,
              size.width * size.height * scale * scale <= 32_000_000 else {
            throw Refusal("capture geometry exceeds bounds")
        }
        let config = SCStreamConfiguration()
        config.width = Int((size.width * scale).rounded())
        config.height = Int((size.height * scale).rounded())
        config.showsCursor = false
        if #available(macOS 15.0, *) {
            config.ignoreShadowsSingleWindow = true
        }
        let image = try await SCScreenshotManager.captureImage(contentFilter: filter, configuration: config)
        guard CGPreflightScreenCaptureAccess() else { throw Refusal("capture authorization changed") }
        guard let destination = CGImageDestinationCreateWithURL(url as CFURL, "public.png" as CFString, 1, nil) else {
            throw Refusal("cannot create PNG")
        }
        CGImageDestinationAddImage(destination, image, nil)
        guard CGImageDestinationFinalize(destination) else { throw Refusal("PNG write failed") }
        scope["bounds_points"] = rect(bounds)
        scope["filter_content_rect"] = rect(filter.contentRect)
        scope["point_pixel_scale"] = Double(scale)
        scope["width"] = image.width
        scope["height"] = image.height
        try emit(scope)
    }
}
