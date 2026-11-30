// Shared.swift —— 主 App 与广播扩展共用的状态通道（App Group + Darwin 通知）
import Foundation
#if canImport(UIKit)
import UIKit
#endif

enum SharedState {
    static let appGroup = "group.com.demo.poolassist"
    static let fileName = "aim_state.json"
    static let darwinNote = CFNotificationName("com.demo.poolassist.state" as CFString)

    struct Payload: Codable {
        var ok: Bool = false
        var reason: String = ""
        var angle: Double = 0          // 弧度（屏幕坐标系）
        var power: Double = 0          // 0..1
        var cut: Double = 0            // 度
        var cue: [Double] = []         // 归一化 xy
        var ghost: [Double] = []
        var target: [Double] = []
        var pocket: [Double] = []
        var tableRect: [Double] = []   // 归一化 x,y,w,h
        var balls: [Double] = []       // 每 3 个数一组：x,y,r（归一化）
        var cueIndex: Int = 0
        var banked: Bool = false
        var ballCount: Int = 0
        var stamp: Double = 0
    }

    private static var url: URL? {
        FileManager.default.containerURL(forSecurityApplicationGroupIdentifier: appGroup)?
            .appendingPathComponent(fileName)
    }

    static func write(_ p: Payload) {
        guard let url else { return }
        var copy = p
        copy.stamp = Date().timeIntervalSince1970
        if let data = try? JSONEncoder().encode(copy) {
            try? data.write(to: url, options: .atomic)
            CFNotificationCenterPostNotification(CFNotificationCenterGetDarwinNotifyCenter(),
                                                 darwinNote, nil, nil, true)
        }
    }

    static func read() -> Payload? {
        guard let url, let data = try? Data(contentsOf: url) else { return nil }
        return try? JSONDecoder().decode(Payload.self, from: data)
    }

    /// 主 App 保存的手动台面矩形（归一化），传给扩展优先使用
    static var manualTableRect: [Double] {
        get { UserDefaults(suiteName: appGroup)?.array(forKey: "manualTableRect") as? [Double] ?? [] }
        set { UserDefaults(suiteName: appGroup)?.set(newValue, forKey: "manualTableRect") }
    }
}
