// PiPOverlay.swift —— 主 App：把「台面雷达 + 瞄准提示」渲染进画中画悬浮窗
//
// 为什么要 PiP：iOS 上不注入别的 App，就无法在自己窗口之外绘图。画中画是唯一能长期
// 浮在游戏之上的窗口。PiP 播的是视频流，所以做成一块雷达面板：
//   真实比例的台面缩略图 + 全部球 + 母球→假想球的白线 + 目标球→袋口的黄线
//   + 切角 + 力度条 + 精确角度数字
// 玩家照着面板把球杆拨到同一方向、按数字给力度即可。
//
// 主 App Info.plist 需要 UIBackgroundModes = audio，并在启动时设置 AVAudioSession.playback
import UIKit
import AVKit
import AVFoundation
import CoreVideo

final class PiPOverlay: NSObject {

    static let shared = PiPOverlay()

    private let layer = AVSampleBufferDisplayLayer()
    private var pip: AVPictureInPictureController?
    private var timer: Timer?
    private let renderSize = CGSize(width: 400, height: 240)
    private var pool: CVPixelBufferPool?
    private var last: SharedState.Payload?

    private override init() { super.init() }

    // ---------------- 启动 ----------------
    func attach(to hostView: UIView) {
        layer.frame = CGRect(origin: .zero, size: renderSize)
        layer.videoGravity = .resizeAspect
        layer.preventsDisplaySleepDuringVideoPlayback = false
        hostView.layer.addSublayer(layer)

        try? AVAudioSession.sharedInstance().setCategory(.playback, mode: .moviePlayback)
        try? AVAudioSession.sharedInstance().setActive(true)

        makePool()

        let source = AVPictureInPictureController.ContentSource(
            sampleBufferDisplayLayer: layer,
            playbackDelegate: self)
        let c = AVPictureInPictureController(contentSource: source)
        c.delegate = self
        c.canStartPictureInPictureAutomaticallyFromInline = true
        pip = c

        CFNotificationCenterAddObserver(CFNotificationCenterGetDarwinNotifyCenter(),
                                        Unmanaged.passUnretained(self).toOpaque(),
                                        { _, _, _, _, ctx in
            guard let ctx else { return }
            let me = Unmanaged<PiPOverlay>.fromOpaque(ctx).takeUnretainedValue()
            DispatchQueue.main.async { me.refresh() }
        }, SharedState.darwinNote.rawValue, nil, .deliverImmediately)

        timer = Timer.scheduledTimer(withTimeInterval: 0.1, repeats: true) { [weak self] _ in
            self?.refresh()
        }
    }

    func startPiP() {
        guard let pip else { return }
        if pip.isPictureInPicturePossible {
            pip.startPictureInPicture()
        } else {
            DispatchQueue.main.asyncAfter(deadline: .now() + 0.8) { [weak self] in
                if let p = self?.pip, p.isPictureInPicturePossible { p.startPictureInPicture() }
            }
        }
    }

    private func makePool() {
        let attrs: [CFString: Any] = [
            kCVPixelBufferPixelFormatTypeKey: kCVPixelFormatType_32BGRA,
            kCVPixelBufferWidthKey: Int(renderSize.width),
            kCVPixelBufferHeightKey: Int(renderSize.height),
            kCVPixelBufferIOSurfacePropertiesKey: [:]
        ]
        CVPixelBufferPoolCreate(nil, nil, attrs as CFDictionary, &pool)
    }

    // ---------------- 刷新 ----------------
    func refresh() {
        last = SharedState.read()
        guard let buf = render() else { return }
        guard let sample = makeSampleBuffer(buf) else { return }
        if layer.status == .failed { layer.flush() }
        layer.enqueue(sample)
    }

    // ---------------- 画雷达 ----------------
    private func render() -> CVPixelBuffer? {
        guard let pool else { return nil }
        var out: CVPixelBuffer?
        guard CVPixelBufferPoolCreatePixelBuffer(nil, pool, &out) == kCVReturnSuccess,
              let buf = out else { return nil }

        CVPixelBufferLockBaseAddress(buf, [])
        defer { CVPixelBufferUnlockBaseAddress(buf, []) }
        guard let base = CVPixelBufferGetBaseAddress(buf) else { return nil }
        let w = CVPixelBufferGetWidth(buf), h = CVPixelBufferGetHeight(buf)
        let stride = CVPixelBufferGetBytesPerRow(buf)

        let cs = CGColorSpaceCreateDeviceRGB()
        guard let ctx = CGContext(data: base, width: w, height: h, bitsPerComponent: 8,
                                  bytesPerRow: stride, space: cs,
                                  bitmapInfo: CGImageAlphaInfo.premultipliedFirst.rawValue |
                                              CGBitmapInfo.byteOrder32Little.rawValue) else { return nil }
        // CoreGraphics 原点在左下，先翻成左上原点，画完再翻回来
        ctx.translateBy(x: 0, y: CGFloat(h))
        ctx.scaleBy(x: 1, y: -1)

        ctx.setFillColor(UIColor(white: 0.06, alpha: 0.94).cgColor)
        ctx.fill(CGRect(x: 0, y: 0, width: w, height: h))

        var table = CGRect(x: 10, y: 30, width: CGFloat(w) - 20, height: CGFloat(h) - 46)
        if let s = last, s.tableRect.count == 4, s.tableRect[2] > 0.05, s.tableRect[3] > 0.05 {
            // 用真实台面长宽比（拿帧比例换算）
            let aspect = CGFloat(s.tableRect[2] / s.tableRect[3])
            let boxAspect = table.width / table.height
            if aspect > boxAspect {
                let nh = table.width / aspect
                table = CGRect(x: table.minX, y: table.midY - nh / 2, width: table.width, height: nh)
            } else {
                let nw = table.height * aspect
                table = CGRect(x: table.midX - nw / 2, y: table.minY, width: nw, height: table.height)
            }
        }

        ctx.setFillColor(UIColor(red: 0.05, green: 0.34, blue: 0.19, alpha: 1).cgColor)
        ctx.fill(table)
        ctx.setStrokeColor(UIColor(white: 0.5, alpha: 1).cgColor)
        ctx.setLineWidth(1)
        ctx.stroke(table)

        // 归一化坐标 → 雷达内坐标
        func toRadar(_ n: [Double]) -> CGPoint? {
            guard n.count == 2 else { return nil }
            return CGPoint(x: table.minX + CGFloat(n[0]) * table.width,
                           y: table.minY + CGFloat(n[1]) * table.height)
        }

        // 袋口
        ctx.setFillColor(UIColor.black.cgColor)
        for pn in [[0.02, 0.04], [0.5, 0.03], [0.98, 0.04], [0.02, 0.96], [0.5, 0.97], [0.98, 0.96]] {
            if let p = toRadar(pn) {
                ctx.fillEllipse(in: CGRect(x: p.x - 3.5, y: p.y - 3.5, width: 7, height: 7))
            }
        }

        guard let s = last else {
            drawText(ctx, "等待广播…", CGPoint(x: 12, y: 8), 12, .white)
            return buf
        }

        // 所有球
        if s.balls.count >= 3 {
            var i = 0
            while i + 2 < s.balls.count {
                let nx = s.balls[i], ny = s.balls[i + 1], nr = s.balls[i + 2]
                let idx = i / 3
                if let p = toRadar([nx, ny]) {
                    let r = max(3.0, CGFloat(nr) * table.width * 2)
                    let isCue = idx == s.cueIndex
                    ctx.setFillColor((isCue ? UIColor.white : UIColor(white: 0.85, alpha: 0.9)).cgColor)
                    ctx.fillEllipse(in: CGRect(x: p.x - r, y: p.y - r, width: r * 2, height: r * 2))
                    if isCue {
                        ctx.setStrokeColor(UIColor.systemRed.cgColor)
                        ctx.setLineWidth(1.5)
                        ctx.strokeEllipse(in: CGRect(x: p.x - r, y: p.y - r, width: r * 2, height: r * 2))
                    }
                }
                i += 3
            }
        }

        guard s.ok else {
            drawText(ctx, "无解: \(s.reason)", CGPoint(x: 12, y: 8), 12, .white)
            return buf
        }

        // 瞄准线
        if let cue = toRadar(s.cue), let ghost = toRadar(s.ghost) {
            ctx.setStrokeColor(UIColor.white.cgColor)
            ctx.setLineWidth(2)
            ctx.move(to: cue); ctx.addLine(to: ghost); ctx.strokePath()

            ctx.setStrokeColor(UIColor(red: 0.2, green: 1, blue: 0.6, alpha: 1).cgColor)
            ctx.setLineWidth(2)
            ctx.strokeEllipse(in: CGRect(x: ghost.x - 5, y: ghost.y - 5, width: 10, height: 10))
        }
        if let tgt = toRadar(s.target), let pk = toRadar(s.pocket) {
            ctx.setStrokeColor(UIColor(red: 1, green: 0.85, blue: 0.1, alpha: 1).cgColor)
            ctx.setLineWidth(1.6)
            ctx.move(to: tgt); ctx.addLine(to: pk); ctx.strokePath()
            ctx.setFillColor(UIColor(red: 1, green: 0.85, blue: 0.1, alpha: 1).cgColor)
            ctx.fillEllipse(in: CGRect(x: pk.x - 4, y: pk.y - 4, width: 8, height: 8))
        }

        // 顶部数据条
        let deg = max(0, min(360, s.angle * 180 / .pi))
        let head = String(format: "切角 %.1f°   力度 %.2f%@", s.cut, s.power, s.banked ? "  翻袋" : "")
        drawText(ctx, head, CGPoint(x: 12, y: 7), 12.5, .white)

        let barY = CGFloat(h) - 12
        ctx.setFillColor(UIColor(white: 1, alpha: 0.15).cgColor)
        ctx.fill(CGRect(x: 12, y: barY, width: CGFloat(w) - 24, height: 4))
        ctx.setFillColor(UIColor(red: 1, green: 0.45, blue: 0.2, alpha: 1).cgColor)
        ctx.fill(CGRect(x: 12, y: barY,
                        width: (CGFloat(w) - 24) * CGFloat(min(max(s.power, 0), 1)), height: 4))

        drawText(ctx, String(format: "角度 %.0f°  球 %d", deg, s.ballCount),
                 CGPoint(x: CGFloat(w) - 96, y: 7), 12, .lightGray)

        return buf
    }

    private func drawText(_ ctx: CGContext, _ text: String, _ at: CGPoint,
                          _ size: CGFloat, _ color: UIColor) {
        let attrs: [NSAttributedString.Key: Any] = [
            .font: UIFont.monospacedSystemFont(ofSize: size, weight: .semibold),
            .foregroundColor: color
        ]
        UIGraphicsPushContext(ctx)
        (text as NSString).draw(at: at, withAttributes: attrs)
        UIGraphicsPopContext()
    }

    private func makeSampleBuffer(_ pb: CVPixelBuffer) -> CMSampleBuffer? {
        var fmt: CMVideoFormatDescription?
        CMVideoFormatDescriptionCreateForImageBuffer(allocator: nil, imageBuffer: pb,
                                                     formatDescriptionOut: &fmt)
        guard let fmt else { return nil }
        var timing = CMSampleTimingInfo(duration: CMTime(value: 1, timescale: 30),
                                        presentationTimeStamp: CMClockGetTime(CMClockGetHostTimeClock()),
                                        decodeTimeStamp: .invalid)
        var sample: CMSampleBuffer?
        CMSampleBufferCreateReadyWithImageBuffer(allocator: nil, imageBuffer: pb,
                                                 formatDescription: fmt,
                                                 sampleTiming: &timing,
                                                 sampleBufferOut: &sample)
        return sample
    }
}

extension PiPOverlay: AVPictureInPictureSampleBufferPlaybackDelegate {
    func pictureInPictureController(_ c: AVPictureInPictureController, setPlaying playing: Bool) {}
    func pictureInPictureControllerTimeRangeForPlayback(_ c: AVPictureInPictureController) -> CMTimeRange {
        CMTimeRange(start: .negativeInfinity, duration: .positiveInfinity)
    }
    func pictureInPictureControllerIsPlaybackPaused(_ c: AVPictureInPictureController) -> Bool { false }
    func pictureInPictureController(_ c: AVPictureInPictureController,
                                    didTransitionToRenderSize newRenderSize: CMVideoDimensions) {}
    func pictureInPictureController(_ c: AVPictureInPictureController,
                                    skipByInterval skipInterval: CMTime,
                                    completion completionHandler: @escaping () -> Void) {
        completionHandler()
    }
}

extension PiPOverlay: AVPictureInPictureControllerDelegate {
    func pictureInPictureController(_ controller: AVPictureInPictureController,
                                    failedToStartPictureInPictureWithError error: Error) {
        print("[pip] failed:", error.localizedDescription)
    }
}

// ---------------- 主界面 ----------------
final class OverlayViewController: UIViewController {
    private let holder = UIView()
    private let status = UILabel()

    override func viewDidLoad() {
        super.viewDidLoad()
        view.backgroundColor = .black

        holder.frame = CGRect(x: 20, y: 70, width: 400, height: 240)
        holder.backgroundColor = .black
        view.addSubview(holder)

        let start = UIButton(type: .system)
        start.setTitle("① 开启画中画瞄准面板", for: .normal)
        start.frame = CGRect(x: 20, y: 330, width: 400, height: 52)
        start.backgroundColor = .systemGreen
        start.setTitleColor(.white, for: .normal)
        start.layer.cornerRadius = 10
        start.addTarget(self, action: #selector(startPiP), for: .touchUpInside)
        view.addSubview(start)

        status.frame = CGRect(x: 20, y: 396, width: 400, height: 24)
        status.textColor = .systemYellow
        status.font = .monospacedSystemFont(ofSize: 12, weight: .medium)
        status.text = "等待广播数据…"
        view.addSubview(status)

        let info = UILabel(frame: CGRect(x: 20, y: 430, width: 400, height: 180))
        info.numberOfLines = 0
        info.textColor = .lightGray
        info.font = .systemFont(ofSize: 13)
        info.text = """
        ② 下拉控制中心 → 长按「屏幕录制」→ 选 PoolAssist 广播 → 开始录制
        ③ 切回游戏，画中画会浮在所有 App 上面
        ④ 看雷达：白线=母球方向，绿圈=假想球，黄线=目标球入袋
           照「切角」把球杆拨到同一方向，按「力度」给劲

        找不到球？把游戏画面铺满屏幕横屏，别让台面被裁掉。
        """
        view.addSubview(info)

        PiPOverlay.shared.attach(to: holder)

        Timer.scheduledTimer(withTimeInterval: 0.3, repeats: true) { [weak self] _ in
            guard let self else { return }
            if let s = SharedState.read() {
                if s.ok {
                    self.status.text = String(format: "✓ 球 %d  切角 %.1f°  力度 %.2f",
                                              s.ballCount, s.cut, s.power)
                    self.status.textColor = .systemGreen
                } else {
                    self.status.text = "○ \(s.reason)"
                    self.status.textColor = .systemYellow
                }
            }
        }
    }

    @objc private func startPiP() {
        PiPOverlay.shared.startPiP()
    }
}

// MARK: - App 入口
@main
final class AppDelegate: UIResponder, UIApplicationDelegate {
    var window: UIWindow?

    func application(_ application: UIApplication,
                     didFinishLaunchingWithOptions launchOptions: [UIApplication.LaunchOptionsKey: Any]?) -> Bool {
        let w = UIWindow(frame: UIScreen.main.bounds)
        w.rootViewController = OverlayViewController()
        w.makeKeyAndVisible()
        window = w
        return true
    }
}
