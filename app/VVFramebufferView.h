// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// The remote desktop, one point per framebuffer pixel. It is split in tiles so that large desktops
// stay within the texture limit of old GPUs and small updates redraw little.
#import <UIKit/UIKit.h>
@class VVSession;

@interface VVFramebufferView : UIView
@property (nonatomic, strong) VVSession *session;
- (void)setDesktopSize:(CGSize)size;    // only with an identity transform
- (void)invalidateRect:(CGRect)rect;
- (void)setSharpPixels:(BOOL)sharp;
@end
