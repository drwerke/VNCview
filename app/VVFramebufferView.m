// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVFramebufferView.h"
#import <QuartzCore/QuartzCore.h>
#import "VVSession.h"

#define VV_TILE 1024

@interface VVTileView : UIView
@property (nonatomic, weak) VVFramebufferView *owner;
@end

@implementation VVTileView

- (id)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.opaque = YES;
        self.userInteractionEnabled = NO;
        self.clearsContextBeforeDrawing = NO;
        self.contentMode = UIViewContentModeTopLeft;
        self.contentScaleFactor = 1;
    }
    return self;
}

- (void)didMoveToWindow
{
    [super didMoveToWindow];
    self.contentScaleFactor = 1;    // UIKit may reset it to the screen scale
}

- (void)drawRect:(CGRect)rect
{
    CGContextRef ctx = UIGraphicsGetCurrentContext();
    CGContextSetFillColorWithColor(ctx, [UIColor blackColor].CGColor);
    CGPoint origin = self.frame.origin;
    CGRect wanted = CGRectIntegral(CGRectIntersection(CGRectOffset(rect, origin.x, origin.y), self.frame));

    __block BOOL drawn = NO;
    [self.owner.session readFramebuffer:^(const uint32_t *fb, int w, int h) {
        CGRect r = CGRectIntersection(wanted, CGRectMake(0, 0, w, h));
        if (CGRectIsEmpty(r)) return;
        size_t x = (size_t)r.origin.x, y = (size_t)r.origin.y;
        size_t rw = (size_t)r.size.width, rh = (size_t)r.size.height;
        // No copy: the image points into the locked framebuffer and is gone before unlock.
        CGDataProviderRef provider =
            CGDataProviderCreateWithData(NULL, fb + y * (size_t)w + x, ((rh - 1) * (size_t)w + rw) * 4, NULL);
        static CGColorSpaceRef rgb;
        if (!rgb) rgb = CGColorSpaceCreateDeviceRGB();     // drawRect: runs on the main thread only
        CGImageRef img = CGImageCreate(rw, rh, 8, 32, (size_t)w * 4, rgb,
                                       kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaNoneSkipFirst,
                                       provider, NULL, false, kCGRenderingIntentDefault);
        if (img) {
            CGContextSaveGState(ctx);
            CGContextSetInterpolationQuality(ctx, kCGInterpolationNone);
            CGContextSetBlendMode(ctx, kCGBlendModeCopy);
            CGContextTranslateCTM(ctx, r.origin.x - origin.x, r.origin.y - origin.y + rh);
            CGContextScaleCTM(ctx, 1, -1);
            CGContextDrawImage(ctx, CGRectMake(0, 0, rw, rh), img);
            CGContextRestoreGState(ctx);
            CGImageRelease(img);
            drawn = YES;
        }
        CGDataProviderRelease(provider);
    }];
    if (!drawn) CGContextFillRect(ctx, rect);
}

@end

@implementation VVFramebufferView {
    NSMutableArray *_tiles;
}

- (id)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        self.backgroundColor = [UIColor blackColor];
        _tiles = [[NSMutableArray alloc] init];
    }
    return self;
}

- (void)setDesktopSize:(CGSize)size
{
    [_tiles makeObjectsPerformSelector:@selector(removeFromSuperview)];
    [_tiles removeAllObjects];
    self.frame = CGRectMake(0, 0, size.width, size.height);
    int index = 0;
    for (int y = 0; y < (int)size.height; y += VV_TILE)
        for (int x = 0; x < (int)size.width; x += VV_TILE) {
            VVTileView *t = [[VVTileView alloc] initWithFrame:
                CGRectMake(x, y, MIN(VV_TILE, size.width - x), MIN(VV_TILE, size.height - y))];
            t.owner = self;
            [self insertSubview:t atIndex:index++];   // below the cursor marker
            [_tiles addObject:t];
        }
}

- (void)invalidateRect:(CGRect)rect
{
    for (VVTileView *t in _tiles) {
        CGRect r = CGRectIntersection(rect, t.frame);
        if (!CGRectIsEmpty(r))
            [t setNeedsDisplayInRect:CGRectOffset(r, -t.frame.origin.x, -t.frame.origin.y)];
    }
}

- (void)setSharpPixels:(BOOL)sharp
{
    for (VVTileView *t in _tiles)
        t.layer.magnificationFilter = sharp ? kCAFilterNearest : kCAFilterLinear;
}

@end
