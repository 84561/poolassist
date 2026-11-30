// AimBridge.mm —— Swift <-> C++ 桥：找球用 PoolDetect（零依赖），算杆用 PoolAim
#import "AimBridge.h"
#include "PoolDetect.hpp"
#include "../shared/PoolAim.hpp"
#include <vector>

using poolaim::Vec2;

@implementation AimBridge

+ (NSArray<NSDictionary *> *)detectBallsInPixelBuffer:(CVPixelBufferRef)pb
                                                 minR:(NSInteger)minR
                                                 maxR:(NSInteger)maxR {
    if (!pb) return @[];
    CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    void *base = CVPixelBufferGetBaseAddress(pb);
    int w = (int)CVPixelBufferGetWidth(pb);
    int h = (int)CVPixelBufferGetHeight(pb);
    int stride = (int)CVPixelBufferGetBytesPerRow(pb);

    NSMutableArray<NSDictionary *> *out = [NSMutableArray array];
    if (base && w > 0 && h > 0 && stride >= w * 4) {
        pooldetect::Options opt;
        opt.minRadius = (int)minR;
        opt.maxRadius = (int)maxR;
        std::vector<pooldetect::Ball> balls;
        pooldetect::detectAuto((const uint8_t *)base, w, h, stride, 4, opt, balls);
        for (const auto &b : balls) {
            [out addObject:@{
                @"x": @(b.x), @"y": @(b.y), @"r": @(b.r),
                @"kind": @(b.kind),
                @"brightness": @(b.brightness)
            }];
        }
    }
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    return out;
}

+ (CGRect)findTableInPixelBuffer:(CVPixelBufferRef)pb {
    if (!pb) return CGRectZero;
    CVPixelBufferLockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    void *base = CVPixelBufferGetBaseAddress(pb);
    int w = (int)CVPixelBufferGetWidth(pb);
    int h = (int)CVPixelBufferGetHeight(pb);
    int stride = (int)CVPixelBufferGetBytesPerRow(pb);
    CGRect r = CGRectZero;
    if (base && w > 0 && h > 0 && stride >= w * 4) {
        pooldetect::Roi roi = pooldetect::findFeltRect((const uint8_t *)base, w, h, stride, 4);
        if (roi.w > 0) r = CGRectMake(roi.x, roi.y, roi.w, roi.h);
    }
    CVPixelBufferUnlockBaseAddress(pb, kCVPixelBufferLock_ReadOnly);
    return r;
}

+ (NSDictionary *)planWithBalls:(NSArray<NSValue *> *)balls
                       cueIndex:(NSInteger)cueIndex
                         tableW:(CGFloat)tableW
                         tableH:(CGFloat)tableH
                       ballSize:(CGFloat)ballDiameter
                         maxCut:(CGFloat)maxCutDeg {
    if (balls.count < 2 || cueIndex < 0 || cueIndex >= (NSInteger)balls.count) {
        return @{@"ok": @NO, @"reason": @"bad input"};
    }

    std::vector<Vec2> all;
    all.reserve(balls.count);
    for (NSValue *v in balls) {
        CGPoint p = v.CGPointValue;
        all.push_back(Vec2(p.x, p.y));
    }
    Vec2 cue = all[(size_t)cueIndex];

    std::vector<Vec2> targets;
    for (size_t i = 0; i < all.size(); ++i)
        if ((NSInteger)i != cueIndex) targets.push_back(all[i]);

    std::vector<Vec2> pockets = {
        {0, 0}, {tableW / 2, 0}, {tableW, 0},
        {0, tableH}, {tableW / 2, tableH}, {tableW, tableH}
    };

    poolaim::Config cfg;
    cfg.radius = ballDiameter / 2.0;
    cfg.decel = 1200.0;
    cfg.maxSpeed = 4500.0;
    cfg.minCutDeg = maxCutDeg;

    poolaim::Plan p = poolaim::bestPlan(cue, targets, pockets, all, 0.0, cfg);
    bool banked = false;

    if (!p.ok) {
        std::vector<std::pair<Vec2, Vec2>> rails = {
            {{0, 0}, {tableW, 0}}, {{0, tableH}, {tableW, tableH}},
            {{0, 0}, {0, tableH}}, {{tableW, 0}, {tableW, tableH}}
        };
        for (const auto &t : targets) {
            for (const auto &rail : rails) {
                for (const auto &pk : pockets) {
                    poolaim::Plan q = poolaim::planBankShot(cue, t, pk, rail.first, rail.second,
                                                           all, 0.0, cfg);
                    if (q.ok) { p = q; banked = true; goto done; }
                }
            }
        }
    }
done:
    if (!p.ok) {
        return @{@"ok": @NO,
                 @"reason": [NSString stringWithUTF8String:poolaim::reasonName(p.reason)],
                 @"cue": [NSValue valueWithCGPoint:CGPointMake(cue.x, cue.y)]};
    }

    return @{
        @"ok": @YES,
        @"angle": @(std::atan2(p.aimDir.y, p.aimDir.x)),
        @"power": @(p.power01),
        @"cut": @(p.cutDeg),
        @"cue": [NSValue valueWithCGPoint:CGPointMake(cue.x, cue.y)],
        @"ghost": [NSValue valueWithCGPoint:CGPointMake(p.ghost.x, p.ghost.y)],
        @"target": [NSValue valueWithCGPoint:CGPointMake(p.target.x, p.target.y)],
        @"pocket": [NSValue valueWithCGPoint:CGPointMake(p.pocket.x, p.pocket.y)],
        @"banked": @(banked),
        @"reason": @"ok"
    };
}

@end
