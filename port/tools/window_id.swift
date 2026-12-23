// The number of the largest window of a process, for `screencapture -l`: window_id <pid>
import CoreGraphics
import Foundation

let pid = Int(CommandLine.arguments.dropFirst().first ?? "") ?? 0
let windows = CGWindowListCopyWindowInfo([.optionAll, .excludeDesktopElements], kCGNullWindowID) as? [[String: Any]] ?? []
var best = (area: 0.0, id: 0)
for window in windows where window[kCGWindowOwnerPID as String] as? Int == pid {
  guard let id = window[kCGWindowNumber as String] as? Int,
    let bounds = window[kCGWindowBounds as String] as? [String: Double] else { continue }
  let area = (bounds["Width"] ?? 0) * (bounds["Height"] ?? 0)
  if area > best.area { best = (area, id) }
}
if best.id != 0 { print(best.id) } else { exit(1) }
