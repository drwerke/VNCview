// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVTouchRecognizer.h"
#import <UIKit/UIGestureRecognizerSubclass.h>

@implementation VVTouchRecognizer {
    NSMutableSet *_down;    // every finger currently on the view
    UITouch *_finger;       // the one that drives the remote touch
    BOOL _spoiled;          // ignore everything until all fingers are up
}

- (id)initWithTarget:(id)target action:(SEL)action
{
    if ((self = [super initWithTarget:target action:action])) {
        _down = [[NSMutableSet alloc] init];
        self.cancelsTouchesInView = NO;
        self.delaysTouchesBegan = NO;
        self.delaysTouchesEnded = NO;
    }
    return self;
}

- (BOOL)canPreventGestureRecognizer:(UIGestureRecognizer *)other { return NO; }
- (BOOL)canBePreventedByGestureRecognizer:(UIGestureRecognizer *)other { return NO; }

- (void)abandon
{
    _finger = nil;
    if ([_down count]) _spoiled = YES;
}

- (void)cancelFinger
{
    if (!_finger) return;
    _finger = nil;
    [self.receiver touchRecognizerCancelled:self];
}

- (void)touchesBegan:(NSSet *)touches withEvent:(UIEvent *)event
{
    [_down unionSet:touches];
    if ([_down count] > 1) {
        _spoiled = YES;
        [self cancelFinger];
    } else if (!_spoiled) {
        UITouch *t = [touches anyObject];
        if ([self.receiver touchRecognizer:self began:t]) _finger = t;
        else _spoiled = YES;
    }
}

- (void)touchesMoved:(NSSet *)touches withEvent:(UIEvent *)event
{
    if (_finger && [touches containsObject:_finger]) [self.receiver touchRecognizer:self moved:_finger];
}

- (void)finish:(NSSet *)touches cancelled:(BOOL)cancelled
{
    if (_finger && [touches containsObject:_finger]) {
        UITouch *t = _finger;
        _finger = nil;
        if (cancelled) [self.receiver touchRecognizerCancelled:self];
        else [self.receiver touchRecognizer:self ended:t];
    }
    [_down minusSet:touches];
    // Failing only now: a recognizer that has failed gets no more touches.
    if (![_down count]) self.state = UIGestureRecognizerStateFailed;
}

- (void)touchesEnded:(NSSet *)touches withEvent:(UIEvent *)event { [self finish:touches cancelled:NO]; }
- (void)touchesCancelled:(NSSet *)touches withEvent:(UIEvent *)event { [self finish:touches cancelled:YES]; }

- (void)reset
{
    [super reset];
    [self cancelFinger];    // disabled in the middle of a touch
    [_down removeAllObjects];
    _spoiled = NO;
}

@end
