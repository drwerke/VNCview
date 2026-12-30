// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// State shared between VVScreenController.m and its input category.
#import "VVScreenController.h"
#import "VVFramebufferView.h"
#import "VVKeyboardView.h"
#import "VVServer.h"
#import "VVSession.h"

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
}
- (void)toggleZoom;
@end

@interface VVScreenController (Input)
- (void)installGestures;
- (void)applyTrackpadMode;
- (void)updateCursorView;
- (void)cancelDrag;
@end
