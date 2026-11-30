// BroadcastUpload.swift —— 广播上传扩展：抓整机画面 → 找球 → 算杆 → 写状态
//
// target 类型：Broadcast Upload Extension
// Info.plist: NSExtensionPointIdentifier = com.apple.broadcast-services-upload
// 使用：控制中心 → 长按屏幕录制 → 选 PoolAssist 广播 → 开始 → 切回游戏
import ReplayKit
import CoreMedia
import CoreVideo
import UIKit

final class SampleHandler: RPBroadcastSampleHandler {

    private var tick = 0
    private let analyzeEvery = 8          // 60fps 下约 7.5Hz 分析
    private var lastLog = 0.0
    private var fpsEMA = 0.0

    override func broadcastStarted(withSetupInfo: [String: NSObject]?) {
        tick = 0
        print("[broadcast] started")
    }

    override func broadcastFinished() {
        print("[broadcast] finished")
    }

    override func processSampleBuffer(_ sampleBuffer: CMSampleBuffer, with type: RPSampleBufferType) {
        guard type == .video else { return }
        tick += 1
        guard tick % analyzeEvery == 0 else { return }
        guard let pb = CMSampleBufferGetImageBuffer(sampleBuffer) else { return }

        let fw = CGFloat(CVPixelBufferGetWidth(pb))
        let fh = CGFloat(CVPixelBufferGetHeight(pb))
        guard fw > 0, fh > 0 else { return }

        // 球半径按帧高估：球直径约为帧高的 1.6%~5%
        let minR = max(6, Int(fh * 0.008))
        let maxR = max(14, Int(fh * 0.028))

        let raw = AimBridge.detectBalls(in: pb, minR: minR, maxR: maxR)
        guard raw.count >= 2 else {
            SharedState.write(.init(ok: false, reason: "no balls"))
            return
        }

        // 像素 → 归一化（保持比例，避免非等比缩放把切角算错）
        var points: [NSValue] = []
        var cueIndex = 0
        var radiusSum: CGFloat = 0
        var minX = CGFloat.greatestFiniteMagnitude, maxX: CGFloat = 0
        var minY = CGFloat.greatestFiniteMagnitude, maxY: CGFloat = 0

        for (i, d) in raw.enumerated() {
            let x = (d["x"] as? CGFloat) ?? 0
            let y = (d["y"] as? CGFloat) ?? 0
            let r = (d["r"] as? CGFloat) ?? 0
            radiusSum += r
            points.append(NSValue(cgPoint: CGPoint(x: x, y: y)))
            if (d["kind"] as? Int) == 0 { cueIndex = i }
            minX = min(minX, x); maxX = max(maxX, x)
            minY = min(minY, y); maxY = max(maxY, y)
        }
        let ballDiameter = (radiusSum / CGFloat(raw.count)) * 2
        guard ballDiameter > 1 else { return }

        // 台面范围：球包络外扩（自动找台面失败时的兜底）
        var tableRect = AimBridge.findTable(in: pb)
        if tableRect.width <= 0 || tableRect.height <= 0 {
            let pad = max(ballDiameter * 6, fw * 0.06)
            tableRect = CGRect(x: minX - pad, y: minY - pad,
                               width: (maxX - minX) + pad * 2,
                               height: (maxY - minY) + pad * 2)
        }

        var pts2: [NSValue] = []
        for v in points {
            let p = v.cgPointValue
            pts2.append(NSValue(cgPoint: CGPoint(x: p.x - tableRect.minX,
                                                 y: p.y - tableRect.minY)))
        }

        guard let res = AimBridge.plan(withBalls: pts2,
                                       cueIndex: cueIndex,
                                       tableW: tableRect.width,
                                       tableH: tableRect.height,
                                       ballSize: ballDiameter,
                                       maxCut: 80) as? [String: Any] else { return }

        var p = SharedState.Payload()
        p.ok = (res["ok"] as? Bool) ?? false
        p.reason = (res["reason"] as? String) ?? ""
        p.ballCount = raw.count
        p.banked = (res["banked"] as? Bool) ?? false
        p.angle = (res["angle"] as? Double) ?? 0
        p.power = (res["power"] as? Double) ?? 0
        p.cut = (res["cut"] as? Double) ?? 0

        // 归一化到整帧，供主 App 画雷达
        func normPoint(_ key: String) -> [Double] {
            guard let v = res[key] as? NSValue else { return [] }
            let q = v.cgPointValue
            return [Double((q.x + tableRect.minX) / fw), Double((q.y + tableRect.minY) / fh)]
        }
        p.cue = normPoint("cue")
        p.ghost = normPoint("ghost")
        p.target = normPoint("target")
        p.pocket = normPoint("pocket")
        p.tableRect = [Double(tableRect.minX / fw), Double(tableRect.minY / fh),
                       Double(tableRect.width / fw), Double(tableRect.height / fh)]

        // 所有球的归一化位置，供雷达画全景
        var ballNorm: [Double] = []
        for v in points {
            let q = v.cgPointValue
            ballNorm.append(Double(q.x / fw))
            ballNorm.append(Double(q.y / fh))
            ballNorm.append(Double(ballDiameter / 2 / fw))
        }
        p.balls = ballNorm
        p.cueIndex = cueIndex

        SharedState.write(p)

        let now = Date().timeIntervalSince1970
        let inst = 1.0 / max(now - lastLog, 0.001)
        fpsEMA = fpsEMA == 0 ? inst : fpsEMA * 0.8 + inst * 0.2
        if now - lastLog > 2 {
            lastLog = now
            print("[broadcast] balls=\(raw.count) cut=\(String(format: "%.1f", p.cut)) "
                  + "pow=\(String(format: "%.2f", p.power)) hz=\(String(format: "%.1f", fpsEMA))")
        }
    }
}
