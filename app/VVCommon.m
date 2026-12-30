// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVCommon.h"

NSString *const VVPrefServerClipboard = @"serverClipboard";

BOOL VVPad(void) { return UI_USER_INTERFACE_IDIOM() == UIUserInterfaceIdiomPad; }

NSUInteger VVSupportedOrientations(void)
{
    return VVPad() ? UIInterfaceOrientationMaskAll : UIInterfaceOrientationMaskAllButUpsideDown;
}

BOOL VVShouldRotate(UIInterfaceOrientation o)
{
    return VVPad() || o != UIInterfaceOrientationPortraitUpsideDown;
}

void VVAlert(NSString *title, NSString *message)
{
    [[[UIAlertView alloc] initWithTitle:title message:message delegate:nil
                      cancelButtonTitle:L(@"ok") otherButtonTitles:nil] show];
}

static NSCache *VVIconCache(void)
{
    static NSCache *cache;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ cache = [[NSCache alloc] init]; });
    return cache;
}

void VVPurgeCaches(void) { [VVIconCache() removeAllObjects]; }

static void VVStrokeLine(CGContextRef c, CGFloat x0, CGFloat y0, CGFloat x1, CGFloat y1)
{
    CGContextMoveToPoint(c, x0, y0);
    CGContextAddLineToPoint(c, x1, y1);
    CGContextStrokePath(c);
}

static void VVDrawText(NSString *text, CGRect r, CGFloat size)
{
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"   // iOS 6 string drawing
    [text drawInRect:r withFont:[UIFont boldSystemFontOfSize:size]
       lineBreakMode:NSLineBreakByClipping alignment:NSTextAlignmentCenter];
#pragma clang diagnostic pop
}

UIImage *VVIcon(NSString *name)
{
    UIImage *img = [VVIconCache() objectForKey:name];
    if (img) return img;

    UIGraphicsBeginImageContextWithOptions(CGSizeMake(22, 22), NO, 0);
    CGContextRef c = UIGraphicsGetCurrentContext();
    [[UIColor whiteColor] set];
    CGContextSetLineWidth(c, 2);
    if ([name isEqualToString:@"close"]) {
        CGContextSetLineWidth(c, 3);
        VVStrokeLine(c, 4, 4, 18, 18);
        VVStrokeLine(c, 18, 4, 4, 18);
    } else if ([name isEqualToString:@"keyboard"]) {
        CGContextSetLineWidth(c, 1.5);
        CGContextStrokeRect(c, CGRectMake(1, 5, 20, 13));
        for (int row = 0; row < 2; row++)
            for (int i = 0; i < 5; i++)
                CGContextFillRect(c, CGRectMake(3.5 + i * 3.3, 7.5 + row * 3, 2, 2));
        CGContextFillRect(c, CGRectMake(6, 14, 10, 2));
    } else if ([name isEqualToString:@"pointer"]) {
        CGContextMoveToPoint(c, 5, 2);
        CGContextAddLineToPoint(c, 5, 18);
        CGContextAddLineToPoint(c, 9, 14);
        CGContextAddLineToPoint(c, 12, 20);
        CGContextAddLineToPoint(c, 15, 19);
        CGContextAddLineToPoint(c, 12, 13);
        CGContextAddLineToPoint(c, 17, 13);
        CGContextClosePath(c);
        CGContextFillPath(c);
    } else if ([name isEqualToString:@"fit"]) {
        VVStrokeLine(c, 2, 8, 2, 2); VVStrokeLine(c, 2, 2, 8, 2);
        VVStrokeLine(c, 14, 2, 20, 2); VVStrokeLine(c, 20, 2, 20, 8);
        VVStrokeLine(c, 20, 14, 20, 20); VVStrokeLine(c, 20, 20, 14, 20);
        VVStrokeLine(c, 8, 20, 2, 20); VVStrokeLine(c, 2, 20, 2, 14);
        CGContextFillRect(c, CGRectMake(8, 8, 6, 6));
    } else if ([name isEqualToString:@"home"]) {
        CGContextStrokeEllipseInRect(c, CGRectMake(2, 2, 18, 18));
        CGContextSetLineWidth(c, 1.5);
        CGContextStrokeRect(c, CGRectMake(7.75, 7.75, 6.5, 6.5));
    } else if ([name isEqualToString:@"lock"]) {
        CGContextFillRect(c, CGRectMake(4, 10, 14, 10));
        CGContextMoveToPoint(c, 7, 10);
        CGContextAddLineToPoint(c, 7, 7);
        CGContextAddArc(c, 11, 7, 4, M_PI, 0, 0);
        CGContextAddLineToPoint(c, 15, 10);
        CGContextStrokePath(c);
    } else if ([name isEqualToString:@"clipboard"]) {
        CGContextStrokeRect(c, CGRectMake(4, 4, 14, 16));
        CGContextFillRect(c, CGRectMake(8, 1, 6, 5));
        VVStrokeLine(c, 7, 11, 15, 11);
        VVStrokeLine(c, 7, 15, 15, 15);
    } else {
        CGContextStrokeEllipseInRect(c, CGRectMake(2, 2, 18, 18));
        VVDrawText([name isEqualToString:@"info"] ? @"i" : @"?", CGRectMake(0, 2.5, 22, 18), 14);
    }
    img = UIGraphicsGetImageFromCurrentImageContext();
    UIGraphicsEndImageContext();
    [VVIconCache() setObject:img forKey:name];
    return img;
}

@implementation VVNavigationController
- (BOOL)shouldAutorotate { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return (UIInterfaceOrientationMask)VVSupportedOrientations(); }
- (BOOL)shouldAutorotateToInterfaceOrientation:(UIInterfaceOrientation)o { return VVShouldRotate(o); }
@end

@implementation VVTableViewController
- (BOOL)shouldAutorotate { return YES; }
- (UIInterfaceOrientationMask)supportedInterfaceOrientations { return (UIInterfaceOrientationMask)VVSupportedOrientations(); }
- (BOOL)shouldAutorotateToInterfaceOrientation:(UIInterfaceOrientation)o { return VVShouldRotate(o); }
@end
