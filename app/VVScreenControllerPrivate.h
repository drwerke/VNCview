// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// State shared between VVScreenController.m and its input category.
#import "VVScreenController.h"
#import "VVFramebufferView.h"
#import "VVKeyboardView.h"
#import "VVServer.h"
#import "VVSession.h"
#import "VVTouchRecognizer.h"

@interface VVScreenController () <VVSessionDelegate, VVKeyboardDelegate, UIScrollViewDelegate,
                                  UIGestureRecognizerDelegate> {
@public
    VVServer *_server;
    VVSession *_session;
    UIScrollView *_scroll;
    VVFramebufferView *_screen;
    UIView *_cursorView;
    UIToolbar *_toolbar;

    BOOL _trackpad;
    CGPoint _cursor;            // framebuffer pixels
    int _buttons;               // held during a drag
    CGPoint _lastDrag;
    CGPoint _wheelRest;
    UIPanGestureRecognizer *_trackpadPan;
    UITapGestureRecognizer *_doubleTap;
    NSArray *_desktopGestures;  // off in direct touch mode

    BOOL _direct;               // direct touch mode (the remote is an iOS device)
    VVTouchRecognizer *_touch;
    UITapGestureRecognizer *_twoDoubleTap;
    BOOL _touchPending;         // finger down, left button not sent yet
    CGPoint _touchStart;        // framebuffer pixels
    CGPoint _touchPoint;        // latest position of the finger
    CGPoint _touchStartInView;
    CFTimeInterval _moveSentAt;
    BOOL _moveScheduled;
    CFTimeInterval _hardwareDownAt[2];  // Home, lock
}
- (void)toggleZoom;
- (void)setToolbarShown:(BOOL)shown;
@end

@interface VVScreenController (Input) <VVTouchReceiver>
- (void)installGestures;
- (void)applyInputMode;
- (void)applyTrackpadMode;
- (void)updateCursorView;
- (void)cancelDrag;         // releases every button and forgets pending touches
- (void)hardwareButton:(int)index down:(BOOL)down;    // 0: Home, 1: lock
@end
