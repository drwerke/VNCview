// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// One connection: owns the vv_client and its network thread. Use from the main thread only;
// every delegate method is called on the main thread. A stopped session cannot be restarted.
#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#include "vv_rfb.h"
@class VVSession;

@protocol VVSessionDelegate <NSObject>
- (void)sessionDidConnect:(VVSession *)session;
- (void)session:(VVSession *)session didResize:(CGSize)size;
- (void)session:(VVSession *)session didUpdateRect:(CGRect)rect;
- (void)session:(VVSession *)session didFailWithError:(vv_err)error message:(NSString *)message;
- (void)sessionDidRingBell:(VVSession *)session;
- (void)session:(VVSession *)session didReceiveCutText:(NSString *)text;
@end

@interface VVSession : NSObject
- (id)initWithHost:(NSString *)host port:(int)port password:(NSString *)password options:(vv_options)options;

@property (nonatomic, weak) id<VVSessionDelegate> delegate;
@property (nonatomic, readonly) BOOL connected;
@property (nonatomic, readonly, copy) NSString *desktopName;
@property (nonatomic, readonly) CGSize framebufferSize;

- (void)start;
// Never blocks. No delegate calls after this.
- (void)stop;
// Stop, then wait (briefly) for the network thread and free the client. For background/termination.
- (void)stopAndWait;

- (void)pointerAt:(CGPoint)p buttons:(int)buttons;
- (void)key:(uint32_t)keysym down:(BOOL)down;
- (void)sendCutText:(NSString *)text;
// NO once the client is gone.
- (BOOL)getStats:(vv_stats *)stats;

// Calls block with the framebuffer locked. Does nothing before ServerInit or after the client is gone.
- (void)readFramebuffer:(void (^)(const uint32_t *pixels, int width, int height))block;
@end
