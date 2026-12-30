// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// Raw one-finger touch for the direct touch mode: no delay, no movement threshold. It never competes
// with the scroll view: a second finger cancels the remote touch and leaves pinch and pan alone.
#import <UIKit/UIKit.h>
@class VVTouchRecognizer;

@protocol VVTouchReceiver <NSObject>
// NO: the finger is not on the remote screen, ignore it.
- (BOOL)touchRecognizer:(VVTouchRecognizer *)r began:(UITouch *)touch;
- (void)touchRecognizer:(VVTouchRecognizer *)r moved:(UITouch *)touch;
- (void)touchRecognizer:(VVTouchRecognizer *)r ended:(UITouch *)touch;
// A second finger arrived, or the system took the touch away.
- (void)touchRecognizerCancelled:(VVTouchRecognizer *)r;
@end

@interface VVTouchRecognizer : UIGestureRecognizer
@property (nonatomic, weak) id<VVTouchReceiver> receiver;
// Forget the finger being followed (without telling the receiver) until all fingers are lifted.
- (void)abandon;
@end
