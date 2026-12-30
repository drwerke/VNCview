// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// The remote screen: owns the session, the zoomable framebuffer and the toolbar.
#import <UIKit/UIKit.h>
@class VVServer;

@interface VVScreenController : UIViewController
- (id)initWithServer:(VVServer *)server;
@end
