// PoolDetect.cpp —— 见 PoolDetect.hpp 的算法说明
#include "PoolDetect.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace pooldetect {
namespace {

constexpr double kPi = 3.14159265358979323846;

inline void getBgr(const uint8_t *p, int channels, int &b, int &g, int &r) {
    b = p[0];
    g = p[1];
    r = p[2];
    (void)channels;
}

inline float brightnessOf(int b, int g, int r) {
    return 0.114f * b + 0.587f * g + 0.299f * r;
}

inline float saturationOf(int b, int g, int r) {
    int mx = std::max(b, std::max(g, r));
    int mn = std::min(b, std::min(g, r));
    return mx <= 0 ? 0.f : float(mx - mn) / float(mx);
}

struct Blob {
    int label = 0;
    int area = 0;
    double sumX = 0, sumY = 0;
    int minX = 0, maxX = 0, minY = 0, maxY = 0;
};

class UnionFind {
public:
    explicit UnionFind(size_t n) : parent_(n) {
        std::iota(parent_.begin(), parent_.end(), 0);
    }
    int find(int a) {
        while (parent_[a] != a) {
            parent_[a] = parent_[parent_[a]];
            a = parent_[a];
        }
        return a;
    }
    void unite(int a, int b) {
        a = find(a);
        b = find(b);
        if (a == b) return;
        if (a < b) parent_[b] = a; else parent_[a] = b;
    }

private:
    std::vector<int> parent_;
};

} // namespace

void medianFelt(const uint8_t *pixels, int width, int height, int stride,
                int channels, const Roi &roi, uint8_t outBgr[3]) {
    Roi r = roi;
    if (r.w <= 0 || r.h <= 0) { r.x = 0; r.y = 0; r.w = width; r.h = height; }

    // 只采样中间 60% 区域，避开袋口与库边
    int padX = std::max(1, r.w / 5);
    int padY = std::max(1, r.h / 5);
    int x0 = std::max(0, r.x + padX), x1 = std::min(width, r.x + r.w - padX);
    int y0 = std::max(0, r.y + padY), y1 = std::min(height, r.y + r.h - padY);
    if (x1 - x0 < 4 || y1 - y0 < 4) { x0 = std::max(0, r.x); x1 = std::min(width, r.x + r.w);
                                     y0 = std::max(0, r.y); y1 = std::min(height, r.y + r.h); }

    std::vector<int> bs, gs, rs;
    bs.reserve(4096); gs.reserve(4096); rs.reserve(4096);
    int stepX = std::max(1, (x1 - x0) / 96);
    int stepY = std::max(1, (y1 - y0) / 96);
    for (int y = y0; y < y1; y += stepY) {
        const uint8_t *row = pixels + size_t(y) * stride;
        for (int x = x0; x < x1; x += stepX) {
            int b, g, rr;
            getBgr(row + size_t(x) * channels, channels, b, g, rr);
            bs.push_back(b); gs.push_back(g); rs.push_back(rr);
        }
    }
    if (bs.empty()) { outBgr[0] = outBgr[1] = outBgr[2] = 0; return; }
    auto mid = [](std::vector<int> &v) {
        size_t k = v.size() / 2;
        std::nth_element(v.begin(), v.begin() + k, v.end());
        return v[k];
    };
    outBgr[0] = uint8_t(mid(bs));
    outBgr[1] = uint8_t(mid(gs));
    outBgr[2] = uint8_t(mid(rs));
}

Roi findFeltRect(const uint8_t *pixels, int width, int height, int stride, int channels) {
    Roi none;
    if (!pixels || width < 64 || height < 48) return none;

    // 1) 16x16 格点均值，颜色量化到 16 级
    const int cell = 16;
    const int gw = width / cell, gh = height / cell;
    if (gw < 4 || gh < 4) return none;

    struct CellInfo { int b, g, r; };
    std::vector<CellInfo> cells(size_t(gw) * gh);
    std::vector<int> binOf(size_t(gw) * gh, -1);

    for (int gy = 0; gy < gh; ++gy) {
        for (int gx = 0; gx < gw; ++gx) {
            long sb = 0, sg = 0, sr = 0;
            int n = 0;
            for (int y = gy * cell; y < (gy + 1) * cell; y += 2) {
                const uint8_t *row = pixels + size_t(y) * stride;
                for (int x = gx * cell; x < (gx + 1) * cell; x += 2) {
                    int b, g, r;
                    getBgr(row + size_t(x) * channels, channels, b, g, r);
                    sb += b; sg += g; sr += r; ++n;
                }
            }
            if (!n) { cells[size_t(gy) * gw + gx] = {0, 0, 0}; continue; }
            int b = int(sb / n), g = int(sg / n), r = int(sr / n);
            cells[size_t(gy) * gw + gx] = {b, g, r};
            binOf[size_t(gy) * gw + gx] = ((b >> 4) << 8) | ((g >> 4) << 4) | (r >> 4);
        }
    }

    // 2) 众数色，跳过近黑 / 近白 / 近灰（UI 与桌面背景）
    std::vector<std::pair<int, int>> hist;
    for (int v : binOf) {
        if (v < 0) continue;
        int b = ((v >> 8) & 0xF) * 16 + 8;
        int g = ((v >> 4) & 0xF) * 16 + 8;
        int r = (v & 0xF) * 16 + 8;
        int mx = std::max(b, std::max(g, r)), mn = std::min(b, std::min(g, r));
        if (mx < 40) continue;
        if (mn > 200 && mx - mn < 30) continue;
        if (mx - mn < 25) continue;
        bool found = false;
        for (auto &kv : hist) if (kv.first == v) { kv.second++; found = true; break; }
        if (!found) hist.emplace_back(v, 1);
    }
    if (hist.empty()) return none;

    int modeBin = hist[0].first, modeCount = hist[0].second;
    for (auto &kv : hist) if (kv.second > modeCount) { modeCount = kv.second; modeBin = kv.first; }

    const int mb = ((modeBin >> 8) & 0xF) * 16 + 8;
    const int mg = ((modeBin >> 4) & 0xF) * 16 + 8;
    const int mr = (modeBin & 0xF) * 16 + 8;

    // 3) 与台呢色接近的格子取最大连通块
    std::vector<uint8_t> inMask(size_t(gw) * gh, 0);
    const int tol2 = 48 * 48;
    int validCells = 0;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (binOf[i] < 0) continue;
        int db = cells[i].b - mb, dg = cells[i].g - mg, dr = cells[i].r - mr;
        if (db * db + dg * dg + dr * dr < tol2) { inMask[i] = 1; ++validCells; }
    }
    if (validCells < 12) return none;

    std::vector<int> seen(size_t(gw) * gh, 0), stack;
    int bMinX = 0, bMaxX = 0, bMinY = 0, bMaxY = 0, bArea = 0;
    for (int sy = 0; sy < gh; ++sy) {
        for (int sx = 0; sx < gw; ++sx) {
            size_t start = size_t(sy) * gw + sx;
            if (!inMask[start] || seen[start]) continue;
            stack.clear();
            stack.push_back(int(start));
            seen[start] = 1;
            int minX = sx, maxX = sx, minY = sy, maxY = sy, area = 0;
            while (!stack.empty()) {
                int idx = stack.back();
                stack.pop_back();
                int cx = idx % gw, cy = idx / gw;
                ++area;
                minX = std::min(minX, cx); maxX = std::max(maxX, cx);
                minY = std::min(minY, cy); maxY = std::max(maxY, cy);
                const int dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1};
                for (int k = 0; k < 4; ++k) {
                    int nx = cx + dx[k], ny = cy + dy[k];
                    if (nx < 0 || ny < 0 || nx >= gw || ny >= gh) continue;
                    size_t ni = size_t(ny) * gw + nx;
                    if (!inMask[ni] || seen[ni]) continue;
                    seen[ni] = 1;
                    stack.push_back(int(ni));
                }
            }
            if (area > bArea) {
                bArea = area;
                bMinX = minX; bMaxX = maxX; bMinY = minY; bMaxY = maxY;
            }
        }
    }
    if (bArea < 12) return none;

    Roi r;
    r.x = bMinX * cell;
    r.y = bMinY * cell;
    r.w = std::min(width - r.x, (bMaxX - bMinX + 1) * cell);
    r.h = std::min(height - r.y, (bMaxY - bMinY + 1) * cell);
    if (r.w < 64 || r.h < 48) return none;
    return r;
}

int detectAuto(const uint8_t *pixels, int width, int height, int stride,
               int channels, const Options &opt, std::vector<Ball> &out) {
    Roi roi = findFeltRect(pixels, width, height, stride, channels);
    if (roi.w <= 0) { out.clear(); return 0; }
    return detect(pixels, width, height, stride, channels, roi, opt, out);
}

int detect(const uint8_t *pixels, int width, int height, int stride,
           int channels, const Roi &roiIn, const Options &opt,
           std::vector<Ball> &out) {
    out.clear();
    if (!pixels || width <= 0 || height <= 0) return 0;

    Roi roi = roiIn;
    if (roi.w <= 0 || roi.h <= 0) { roi.x = 0; roi.y = 0; roi.w = width; roi.h = height; }
    roi.x = std::max(0, roi.x);
    roi.y = std::max(0, roi.y);
    roi.w = std::min(width - roi.x, roi.w);
    roi.h = std::min(height - roi.y, roi.h);
    if (roi.w <= 8 || roi.h <= 8) return 0;

    uint8_t felt[3];
    medianFelt(pixels, width, height, stride, channels, roi, felt);

    const int W = roi.w, H = roi.h;
    // 1) 色差二值图
    std::vector<uint8_t> mask(size_t(W) * H, 0);
    const int th2 = opt.threshold * opt.threshold;
    for (int y = 0; y < H; ++y) {
        const uint8_t *row = pixels + size_t(roi.y + y) * stride;
        uint8_t *m = &mask[size_t(y) * W];
        for (int x = 0; x < W; ++x) {
            int b, g, r;
            getBgr(row + size_t(roi.x + x) * channels, channels, b, g, r);
            int db = b - felt[0], dg = g - felt[1], dr = r - felt[2];
            m[x] = (db * db + dg * dg + dr * dr) > th2 ? 1 : 0;
        }
    }

    // 2) 开运算去噪 → 闭运算补高光孔
    auto morph = [&](const std::vector<uint8_t> &src, std::vector<uint8_t> &dst, bool erode) {
        dst.assign(src.size(), 0);
        for (int y = 0; y < H; ++y) {
            for (int x = 0; x < W; ++x) {
                int hit = 0, total = 0;
                for (int dy = -1; dy <= 1; ++dy) {
                    int ny = y + dy;
                    if (ny < 0 || ny >= H) continue;
                    for (int dx = -1; dx <= 1; ++dx) {
                        int nx = x + dx;
                        if (nx < 0 || nx >= W) continue;
                        ++total;
                        hit += src[size_t(ny) * W + nx] ? 1 : 0;
                    }
                }
                dst[size_t(y) * W + x] = erode ? (hit == total ? 1 : 0)
                                               : (hit > 0 ? 1 : 0);
            }
        }
    };
    std::vector<uint8_t> tmp;
    morph(mask, tmp, true);          // erode
    morph(tmp, mask, false);         // dilate
    morph(mask, tmp, false);         // dilate
    morph(tmp, mask, true);          // erode

    // 3) 连通域（两遍扫描 + union-find）
    std::vector<int> labels(size_t(W) * H, 0);
    UnionFind uf(size_t(W) * H / 4 + 1024);
    int nextLabel = 1;
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            if (!mask[size_t(y) * W + x]) continue;
            int left = (x > 0) ? labels[size_t(y) * W + x - 1] : 0;
            int up = (y > 0) ? labels[size_t(y - 1) * W + x] : 0;
            int ul = (x > 0 && y > 0) ? labels[size_t(y - 1) * W + x - 1] : 0;
            int ur = (x + 1 < W && y > 0) ? labels[size_t(y - 1) * W + x + 1] : 0;
            int l = left ? left : (up ? up : (ul ? ul : ur));
            if (!l) { l = nextLabel++; }
            labels[size_t(y) * W + x] = l;
            if (left) uf.unite(l, left);
            if (up) uf.unite(l, up);
            if (ul) uf.unite(l, ul);
            if (ur) uf.unite(l, ur);
        }
    }

    // 4) 统计每个根标签
    std::vector<Blob> blobs(size_t(nextLabel) + 1);
    for (int y = 0; y < H; ++y) {
        for (int x = 0; x < W; ++x) {
            int l = labels[size_t(y) * W + x];
            if (!l) continue;
            int root = uf.find(l);
            Blob &b = blobs[size_t(root)];
            if (b.area == 0) {
                b.label = root;
                b.minX = b.maxX = x;
                b.minY = b.maxY = y;
            }
            b.area += 1;
            b.sumX += x;
            b.sumY += y;
            b.minX = std::min(b.minX, x); b.maxX = std::max(b.maxX, x);
            b.minY = std::min(b.minY, y); b.maxY = std::max(b.maxY, y);
        }
    }

    // 5) 过滤 + 组装
    const double minArea = kPi * double(opt.minRadius) * double(opt.minRadius) * 0.55;
    const double maxArea = kPi * double(opt.maxRadius) * double(opt.maxRadius) * 1.45;

    for (const Blob &b : blobs) {
        if (b.area <= 0) continue;
        double area = b.area;
        if (area < minArea || area > maxArea) continue;
        int bw = b.maxX - b.minX + 1;
        int bh = b.maxY - b.minY + 1;
        if (bw < 3 || bh < 3) continue;
        float fill = float(area) / float(bw * bh);
        if (fill < opt.minFill) continue;
        float aspect = std::max(float(bw) / float(bh), float(bh) / float(bw));
        if (aspect > opt.maxAspect) continue;

        double cx = b.sumX / area, cy = b.sumY / area;
        double rEq = std::sqrt(area / kPi);
        if (rEq < opt.minRadius || rEq > opt.maxRadius) continue;

        // 圆心附近小方块的亮度/饱和度，用于分类
        int px = int(cx), py = int(cy);
        int sr = std::max(2, int(rEq * 0.55));
        long cnt = 0, sb = 0, sg = 0, srr = 0;
        for (int y = py - sr; y <= py + sr; ++y) {
            if (y < 0 || y >= H) continue;
            const uint8_t *row = pixels + size_t(roi.y + y) * stride;
            for (int x = px - sr; x <= px + sr; ++x) {
                if (x < 0 || x >= W) continue;
                int bb, gg, rr;
                getBgr(row + size_t(roi.x + x) * channels, channels, bb, gg, rr);
                sb += bb; sg += gg; srr += rr; ++cnt;
            }
        }
        Ball ball;
        ball.x = float(roi.x + cx);
        ball.y = float(roi.y + cy);
        ball.r = float(rEq);
        ball.area = b.area;
        if (cnt > 0) {
            int mb = int(sb / cnt), mg = int(sg / cnt), mr = int(srr / cnt);
            ball.brightness = brightnessOf(mb, mg, mr);
            ball.saturation = saturationOf(mb, mg, mr);
        }
        if (ball.brightness > 168.f && ball.saturation < 0.30f) ball.kind = 0;
        else if (ball.brightness < 92.f) ball.kind = 1;
        else ball.kind = 2;
        out.push_back(ball);
    }

    // 6) 合并被高光/阴影切开的同一个球
    if (opt.mergeSplit) {
        bool changed = true;
        while (changed) {
            changed = false;
            for (size_t i = 0; i < out.size() && !changed; ++i) {
                for (size_t j = i + 1; j < out.size(); ++j) {
                    float d = std::hypot(out[i].x - out[j].x, out[i].y - out[j].y);
                    float rMax = std::max(out[i].r, out[j].r);
                    float rMin = std::min(out[i].r, out[j].r);
                    if (d < rMax * 1.15f && rMin > rMax * 0.45f) {
                        float a1 = float(out[i].area), a2 = float(out[j].area);
                        Ball m;
                        m.x = (out[i].x * a1 + out[j].x * a2) / (a1 + a2);
                        m.y = (out[i].y * a1 + out[j].y * a2) / (a1 + a2);
                        m.area = out[i].area + out[j].area;
                        m.r = std::sqrt((a1 + a2) / float(kPi));
                        m.kind = out[i].area >= out[j].area ? out[i].kind : out[j].kind;
                        m.brightness = std::max(out[i].brightness, out[j].brightness);
                        m.saturation = out[i].saturation;
                        out[i] = m;
                        out.erase(out.begin() + long(j));
                        changed = true;
                        break;
                    }
                }
            }
        }
    }

    // 7) 剔除袋口（6 个锚点：4 角 + 2 中）
    if (opt.filterPockets && out.size() > 1) {
        const float ax[6] = {float(roi.x), float(roi.x + roi.w / 2.f), float(roi.x + roi.w),
                             float(roi.x), float(roi.x + roi.w / 2.f), float(roi.x + roi.w)};
        const float ay[6] = {float(roi.y), float(roi.y), float(roi.y),
                             float(roi.y + roi.h), float(roi.y + roi.h), float(roi.y + roi.h)};
        std::vector<Ball> keep;
        for (const Ball &b : out) {
            bool nearPocket = false;
            for (int i = 0; i < 6; ++i) {
                if (std::hypot(b.x - ax[i], b.y - ay[i]) < b.r * opt.pocketScale) {
                    nearPocket = true;
                    break;
                }
            }
            if (!nearPocket) keep.push_back(b);
        }
        out.swap(keep);
    }

    // 8) 按面积从大到小，编号稳定
    std::sort(out.begin(), out.end(), [](const Ball &a, const Ball &b) { return a.area > b.area; });
    return int(out.size());
}

} // namespace pooldetect
