// PoolAim.hpp —— 台球瞄准几何（C++17 头文件，tweak 与视觉方案共用）
// 与 frida/aimlogic.js 同一套模型：假想球 + 滚动摩擦力度模型
#pragma once
#include <cmath>
#include <vector>
#include <algorithm>

namespace poolaim {

constexpr double PI = 3.14159265358979323846;
constexpr double DEG = 180.0 / PI;
constexpr double RAD = PI / 180.0;
constexpr double EPS = 1e-9;

struct Vec2 {
    double x = 0, y = 0;
    Vec2() = default;
    Vec2(double x_, double y_) : x(x_), y(y_) {}
    Vec2 operator+(const Vec2& o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(const Vec2& o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(double k) const { return {x * k, y * k}; }
    double len() const { return std::hypot(x, y); }
    Vec2 unit() const { double l = len(); return l < EPS ? Vec2(0, 0) : Vec2(x / l, y / l); }
    double dot(const Vec2& o) const { return x * o.x + y * o.y; }
    double cross(const Vec2& o) const { return x * o.y - y * o.x; }
};

inline Vec2 rot(const Vec2& a, double t) {
    double c = std::cos(t), s = std::sin(t);
    return {a.x * c - a.y * s, a.x * s + a.y * c};
}
inline double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }
inline double dist(const Vec2& a, const Vec2& b) { return (a - b).len(); }

inline double angleBetween(const Vec2& a, const Vec2& b) {
    double c = clampd(a.unit().dot(b.unit()), -1.0, 1.0);
    return std::acos(c) * DEG;
}

inline double distPointSeg(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 ab = b - a;
    double ab2 = ab.dot(ab);
    if (ab2 < EPS) return dist(p, a);
    double t = clampd((p - a).dot(ab) / ab2, 0.0, 1.0);
    return dist(p, a + ab * t);
}

// 点关于直线 ab 的镜像（翻袋）
inline Vec2 mirror(const Vec2& p, const Vec2& a, const Vec2& b) {
    Vec2 ab = (b - a).unit();
    Vec2 ap = p - a;
    Vec2 foot = a + ab * ap.dot(ab);
    return foot - (p - foot);
}

struct Config {
    double radius = 14.0;
    double decel = 1200.0;
    double restitution = 0.95;
    double minCutDeg = 80.0;
    double clearance = 1.02;
    double spinThrow = 0.030;
    double maxSpeed = 4500.0;
};

enum class Reason { Ok, PocketIsTarget, CueIsGhost, Behind, CutTooLarge, BlockedPath, BlockedObject };

struct Plan {
    bool ok = false;
    Reason reason = Reason::Ok;
    Vec2 aimDir;      // 单位向量
    Vec2 ghost;       // 假想球球心
    Vec2 target;      // 目标球
    Vec2 pocket;      // 袋口
    double cutDeg = 0;
    double power01 = 0;
    double v0 = 0;
    double cueDist = 0;
    double objDist = 0;
    double score = 0;
    bool banked = false;
};

inline const char* reasonName(Reason r) {
    switch (r) {
        case Reason::Ok: return "ok";
        case Reason::PocketIsTarget: return "pocket==target";
        case Reason::CueIsGhost: return "cue==ghost";
        case Reason::Behind: return "behind";
        case Reason::CutTooLarge: return "cut>limit";
        case Reason::BlockedPath: return "blocked-path";
        case Reason::BlockedObject: return "blocked-obj";
    }
    return "?";
}

inline Plan planShot(const Vec2& cue, const Vec2& target, const Vec2& pocket,
                     const std::vector<Vec2>& others, double side, const Config& cfg) {
    Plan p;
    p.target = target;
    p.pocket = pocket;

    Vec2 tp = pocket - target;
    if (tp.len() < EPS) { p.reason = Reason::PocketIsTarget; return p; }
    Vec2 u = tp.unit();                       // 目标球出射方向
    p.ghost = target - u * (2.0 * cfg.radius); // 假想球球心
    Vec2 raw = p.ghost - cue;
    if (raw.len() < EPS) { p.reason = Reason::CueIsGhost; return p; }
    Vec2 d = raw.unit();

    p.cutDeg = angleBetween(d, u);
    if (d.dot(u) <= 0) { p.reason = Reason::Behind; return p; }
    if (p.cutDeg > cfg.minCutDeg) { p.reason = Reason::CutTooLarge; return p; }

    double need = 2.0 * cfg.radius * cfg.clearance;
    for (const auto& b : others) {
        if (dist(b, cue) < EPS || dist(b, target) < EPS) continue;   // 跳过母球与目标球自身
        if (distPointSeg(b, cue, p.ghost) < need) { p.reason = Reason::BlockedPath; return p; }
        if (distPointSeg(b, target, pocket) < need) { p.reason = Reason::BlockedObject; return p; }
    }

    p.cueDist = dist(cue, p.ghost);
    p.objDist = dist(target, pocket);
    double vObj = std::sqrt(2.0 * cfg.decel * p.objDist);
    double cosCut = std::max(0.20, std::cos(p.cutDeg * RAD));
    double vContact = vObj / (cosCut * cfg.restitution);
    p.v0 = std::sqrt(2.0 * cfg.decel * p.cueDist + vContact * vContact);
    p.power01 = clampd(p.v0 / cfg.maxSpeed, 0.06, 1.0);

    p.aimDir = d;
    if (std::fabs(side) > EPS) p.aimDir = rot(d, -side * cfg.spinThrow);
    p.ok = true;
    return p;
}

inline Plan bestPlan(const Vec2& cue, const std::vector<Vec2>& targets,
                     const std::vector<Vec2>& pockets, const std::vector<Vec2>& all,
                     double side, const Config& cfg) {
    Plan best;
    double bestScore = -1e18;
    for (const auto& t : targets) {
        for (const auto& pk : pockets) {
            Plan p = planShot(cue, t, pk, all, side, cfg);
            if (!p.ok) continue;
            p.score = std::cos(p.cutDeg * RAD) * 100.0 - p.cueDist * 0.02 - p.objDist * 0.02;
            if (p.score > bestScore) { bestScore = p.score; best = p; }
        }
    }
    return best;
}

inline Plan planBankShot(const Vec2& cue, const Vec2& target, const Vec2& pocket,
                         const Vec2& railA, const Vec2& railB,
                         const std::vector<Vec2>& all, double side, const Config& cfg) {
    Vec2 mp = mirror(pocket, railA, railB);
    Plan p = planShot(cue, target, mp, all, side, cfg);
    if (p.ok) { p.banked = true; p.pocket = pocket; }
    return p;
}

// 引导线段 + 节拍点（世界坐标）
struct Guide {
    std::vector<std::pair<Vec2, Vec2>> segs;
    std::vector<Vec2> dots;
};

inline Guide guide(const Vec2& cue, const Plan& p, const Config& cfg) {
    Guide g;
    if (!p.ok) return g;
    g.segs.push_back({cue, p.ghost});
    g.segs.push_back({p.target, p.pocket});
    Vec2 d = p.aimDir.unit();
    double total = dist(cue, p.ghost);
    for (double s = cfg.radius * 2; s < total; s += cfg.radius * 2) g.dots.push_back(cue + d * s);
    return g;
}

} // namespace poolaim
