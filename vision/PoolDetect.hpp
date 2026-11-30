// PoolDetect.hpp —— 纯 C++ 找球（零第三方依赖，便于 iOS 一次构建成功）
//
// 算法：台呢中位色 → BGR 欧氏色差图 → 阈值 → 开/闭运算 → 连通域标记
//       → 圆度/尺寸/填充率过滤 → 质心 + 等效半径 → 颜色分类 → 袋口剔除
//
// 为什么不用灰度：红球/紫球在灰度上和绿台呢几乎一样（差 < 5），任何灰度阈值都会漏。
// 色差图里球是亮斑、台呢是黑的，红球色差 ≈ 184、紫球 ≈ 163、白球 ≈ 275、黑 8 ≈ 96，
// 而台呢噪声 < 20，阈值 70 就能干净分开。
#pragma once
#include <cstdint>
#include <vector>

namespace pooldetect {

struct Roi {
    int x = 0, y = 0, w = 0, h = 0;   // 台面内沿矩形（像素）；w/h 为 0 表示整帧
};

struct Ball {
    float x = 0, y = 0;   // 圆心（像素，与传入图像同坐标）
    float r = 0;          // 半径
    int kind = 2;         // 0 白(母球) 1 黑 2 彩
    float brightness = 0;
    float saturation = 0;
    int area = 0;
};

struct Options {
    int minRadius = 7;
    int maxRadius = 40;
    int threshold = 70;        // 色差阈值（0..441）
    float minFill = 0.52f;     // 面积 / 外接矩形面积
    float maxAspect = 1.75f;   // 外接矩形长宽比上限
    bool filterPockets = true; // 剔除袋口附近误检
    float pocketScale = 1.9f;  // 袋口剔除半径 = r * pocketScale
    bool mergeSplit = true;    // 合并被高光/阴影切开的同一个球
};

/// 采样台呢中位色（BGR）
void medianFelt(const uint8_t *pixels, int width, int height, int stride,
                int channels, const Roi &roi, uint8_t outBgr[3]);

/// 自动找台面内沿矩形（格点众数 + 最大连通块）。找不到时返回 w=h=0。
Roi findFeltRect(const uint8_t *pixels, int width, int height, int stride, int channels);

/// 自动找台面后直接找球。roi 传 w=h=0 时内部先调 findFeltRect。
int detectAuto(const uint8_t *pixels, int width, int height, int stride,
               int channels, const Options &opt, std::vector<Ball> &out);

/// 找球。pixels 为 BGRA(4) 或 BGR(3)，stride 为一行字节数。
/// 返回检测到的球数，结果写入 out。
int detect(const uint8_t *pixels, int width, int height, int stride,
           int channels, const Roi &roi, const Options &opt,
           std::vector<Ball> &out);

} // namespace pooldetect
