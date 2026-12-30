// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// Touch input: see the help screen for the gesture list.
#import "VVScreenControllerPrivate.h"
#import <QuartzCore/QuartzCore.h>

#define VV_WHEEL_STEP 20
#define VV_TRACKPAD_SPEED 1.3

// Arrow drawn with its tip at the view origin.
@interface VVCursorView : UIView
@end

@implementation VVCursorView
- (void)drawRect:(CGRect)rect
{
    CGContextRef c = UIGraphicsGetCurrentContext();
    CGContextMoveToPoint(c, 1, 1);
    CGContextAddLineToPoint(c, 1, 17);
    CGContextAddLineToPoint(c, 5, 13);
    CGContextAddLineToPoint(c, 8, 20);
    CGContextAddLineToPoint(c, 11, 19);
    CGContextAddLineToPoint(c, 8, 12);
    CGContextAddLineToPoint(c, 13, 12);
    CGContextClosePath(c);
    CGContextSetFillColorWithColor(c, [UIColor whiteColor].CGColor);
    CGContextSetStrokeColorWithColor(c, [UIColor blackColor].CGColor);
    CGContextSetLineWidth(c, 1.5);
    CGContextDrawPath(c, kCGPathFillStroke);
}
@end

@implementation VVScreenController (Input)

- (UITapGestureRecognizer *)addTap:(SEL)action touches:(NSUInteger)touches taps:(NSUInteger)taps
{
    UITapGestureRecognizer *g = [[UITapGestureRecognizer alloc] initWithTarget:self action:action];
    g.numberOfTouchesRequired = touches;
    g.numberOfTapsRequired = taps;
    g.delegate = self;
    [_scroll addGestureRecognizer:g];
    return g;
}

- (void)installGestures
{
    _cursorView = [[VVCursorView alloc] initWithFrame:CGRectMake(0, 0, 16, 22)];
    _cursorView.backgroundColor = [UIColor clearColor];
    _cursorView.userInteractionEnabled = NO;
    _cursorView.layer.anchorPoint = CGPointZero;
    _cursorView.hidden = YES;
    [_screen addSubview:_cursorView];

    UITapGestureRecognizer *three = [self addTap:@selector(threeFingerTap:) touches:3 taps:1];
    UITapGestureRecognizer *two = [self addTap:@selector(twoFingerTap:) touches:2 taps:1];
    UITapGestureRecognizer *one = [self addTap:@selector(oneFingerTap:) touches:1 taps:1];
    [two requireGestureRecognizerToFail:three];
    [one requireGestureRecognizerToFail:two];
    // Only on the black margin (or in view-only mode): elsewhere two taps are a remote double click.
    _doubleTap = [self addTap:@selector(doubleTapped:) touches:1 taps:2];

    UILongPressGestureRecognizer *hold =
        [[UILongPressGestureRecognizer alloc] initWithTarget:self action:@selector(longPressed:)];
    hold.minimumPressDuration = 0.4;
    [_scroll addGestureRecognizer:hold];

    UIPanGestureRecognizer *wheel = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(wheelPanned:)];
    wheel.minimumNumberOfTouches = 2;
    wheel.maximumNumberOfTouches = 2;
    [_scroll addGestureRecognizer:wheel];

    _trackpadPan = [[UIPanGestureRecognizer alloc] initWithTarget:self action:@selector(trackpadPanned:)];
    _trackpadPan.maximumNumberOfTouches = 1;
    _trackpadPan.enabled = NO;
    [_scroll addGestureRecognizer:_trackpadPan];

    _scroll.panGestureRecognizer.maximumNumberOfTouches = 1;   // two fingers are the wheel
}

- (BOOL)gestureRecognizer:(UIGestureRecognizer *)g shouldReceiveTouch:(UITouch *)touch
{
    if (g != _doubleTap) return YES;
    return _server.viewOnly || !CGRectContainsPoint(_screen.bounds, [touch locationInView:_screen]);
}

#pragma mark - cursor

- (CGPoint)clampToDesktop:(CGPoint)p
{
    CGSize s = _session.framebufferSize;
    p.x = MAX(0, MIN(p.x, s.width - 1));
    p.y = MAX(0, MIN(p.y, s.height - 1));
    return p;
}

- (void)updateCursorView
{
    CGFloat k = _scroll.zoomScale > 0 ? 1 / _scroll.zoomScale : 1;
    _cursorView.hidden = _server.viewOnly || !(_trackpad || _buttons);
    _cursorView.layer.position = _cursor;
    _cursorView.transform = CGAffineTransformMakeScale(k, k);
    [_screen bringSubviewToFront:_cursorView];
}

- (void)moveCursorTo:(CGPoint)p
{
    _cursor = [self clampToDesktop:p];
    [_session pointerAt:_cursor buttons:_buttons];
    [self updateCursorView];
}

- (void)moveCursorBy:(CGPoint)delta
{
    CGFloat k = VV_TRACKPAD_SPEED / MAX(_scroll.zoomScale, 0.01);
    [self moveCursorTo:CGPointMake(_cursor.x + delta.x * k, _cursor.y + delta.y * k)];
    // keep the cursor on screen
    CGRect r = [_screen convertRect:CGRectMake(_cursor.x, _cursor.y, 1, 1) toView:_scroll];
    [_scroll scrollRectToVisible:CGRectInset(r, -30, -30) animated:NO];
}

- (void)click:(int)button
{
    if (_server.viewOnly) return;
    [_session pointerAt:_cursor buttons:0];
    [_session pointerAt:_cursor buttons:button];
    [_session pointerAt:_cursor buttons:0];
}

// Point of a tap: under the finger, or the cursor in trackpad mode. NO when outside the desktop.
- (BOOL)aimAt:(UIGestureRecognizer *)g
{
    if (_trackpad) return YES;
    CGPoint p = [g locationInView:_screen];
    if (!CGRectContainsPoint(_screen.bounds, p)) return NO;
    _cursor = [self clampToDesktop:p];
    [self updateCursorView];
    return YES;
}

#pragma mark - gestures

- (void)oneFingerTap:(UIGestureRecognizer *)g
{
    if ([self aimAt:g]) [self click:VV_BTN_LEFT];
}

- (void)twoFingerTap:(UIGestureRecognizer *)g
{
    if ([self aimAt:g]) [self click:VV_BTN_RIGHT];
}

- (void)threeFingerTap:(UIGestureRecognizer *)g
{
    _toolbar.hidden = !_toolbar.hidden;
}

- (void)doubleTapped:(UIGestureRecognizer *)g
{
    [self toggleZoom];
}

- (void)longPressed:(UILongPressGestureRecognizer *)g
{
    if (_server.viewOnly) return;
    CGPoint inView = [g locationInView:self.view];
    switch (g.state) {
        case UIGestureRecognizerStateBegan:
            if (![self aimAt:g]) return;
            _lastDrag = inView;
            [_session pointerAt:_cursor buttons:0];
            _buttons = VV_BTN_LEFT;
            [_session pointerAt:_cursor buttons:_buttons];
            [self updateCursorView];
            break;
        case UIGestureRecognizerStateChanged:
            if (!_buttons) return;
            if (_trackpad) [self moveCursorBy:CGPointMake(inView.x - _lastDrag.x, inView.y - _lastDrag.y)];
            else [self moveCursorTo:[g locationInView:_screen]];
            _lastDrag = inView;
            break;
        case UIGestureRecognizerStateEnded:
        case UIGestureRecognizerStateCancelled:
        case UIGestureRecognizerStateFailed:
            [self cancelDrag];
            break;
        default:
            break;
    }
}

- (void)cancelDrag
{
    if (!_buttons) return;
    _buttons = 0;
    [_session pointerAt:_cursor buttons:0];
    [self updateCursorView];
}

- (void)trackpadPanned:(UIPanGestureRecognizer *)g
{
    CGPoint t = [g translationInView:self.view];
    [g setTranslation:CGPointZero inView:self.view];
    if (g.state == UIGestureRecognizerStateBegan || g.state == UIGestureRecognizerStateChanged)
        [self moveCursorBy:t];
}

- (void)wheelPanned:(UIPanGestureRecognizer *)g
{
    if (_server.viewOnly) return;
    if (g.state == UIGestureRecognizerStateBegan) {
        _wheelRest = CGPointZero;
        if (![self aimAt:g]) _cursor = [self clampToDesktop:[g locationInView:_screen]];
    }
    CGPoint t = [g translationInView:self.view];
    [g setTranslation:CGPointZero inView:self.view];
    _wheelRest.x += t.x;
    _wheelRest.y += t.y;
    // Content follows the fingers: moving them up scrolls down.
    _wheelRest.y = [self sendWheel:_wheelRest.y negative:VV_BTN_WHEEL_DOWN positive:VV_BTN_WHEEL_UP];
    _wheelRest.x = [self sendWheel:_wheelRest.x negative:VV_BTN_WHEEL_RIGHT positive:VV_BTN_WHEEL_LEFT];
}

- (CGFloat)sendWheel:(CGFloat)travel negative:(int)negative positive:(int)positive
{
    int notches = (int)(travel / VV_WHEEL_STEP);
    int button = notches < 0 ? negative : positive;
    for (int i = MIN(abs(notches), 10); i > 0; i--) {
        [_session pointerAt:_cursor buttons:_buttons | button];
        [_session pointerAt:_cursor buttons:_buttons];
    }
    return travel - notches * VV_WHEEL_STEP;
}

- (void)applyTrackpadMode
{
    [self cancelDrag];
    _trackpadPan.enabled = _trackpad;
    _scroll.scrollEnabled = !_trackpad;
    [self updateCursorView];
}

@end
