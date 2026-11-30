// AimBridge.h —— Swift 调 C++ 的唯一入口（找球 + 算杆）
#pragma once
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreVideo/CoreVideo.h>

@interface AimBridge : NSObject

/// 在一帧画面里找球。返回 @[ @{@"x":@(px), @"y":@(px), @"r":@(px), @"kind":@(0/1/2)} ]
+ (NSArray<NSDictionary *> *)detectBallsInPixelBuffer:(CVPixelBufferRef)pb
                                                 minR:(NSInteger)minR
                                                 maxR:(NSInteger)maxR;

/// 自动定位台面内沿（返回 CGRectZero 表示没找到）
+ (CGRect)findTableInPixelBuffer:(CVPixelBufferRef)pb;

/// 规划最優一杆。
/// balls: NSValue(CGPoint) 数组；cueIndex: 母球下标；tableW/H、ballDiameter 与 balls 同单位
/// 返回 @{@"ok",@"angle",@"power",@"cut",@"cue",@"ghost",@"target",@"pocket",@"banked",@"reason"}
+ (NSDictionary *)planWithBalls:(NSArray<NSValue *> *)balls
                       cueIndex:(NSInteger)cueIndex
                         tableW:(CGFloat)tableW
                         tableH:(CGFloat)tableH
                       ballSize:(CGFloat)ballDiameter
                         maxCut:(CGFloat)maxCutDeg;

@end
