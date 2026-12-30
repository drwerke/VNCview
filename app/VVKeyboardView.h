// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// Invisible first responder that shows the system keyboard, with a bar of special keys above it.
#import <UIKit/UIKit.h>

@protocol VVKeyboardDelegate <NSObject>
- (void)keyboardKey:(uint32_t)keysym down:(BOOL)down;
@end

@interface VVKeyboardView : UIView <UIKeyInput>
@property (nonatomic, weak) id<VVKeyboardDelegate> delegate;
@property (nonatomic) UITextAutocorrectionType autocorrectionType;
@property (nonatomic) UITextAutocapitalizationType autocapitalizationType;
@property (nonatomic) UITextSpellCheckingType spellCheckingType;
@property (nonatomic) UIReturnKeyType returnKeyType;
@property (nonatomic) UIKeyboardAppearance keyboardAppearance;
- (void)releaseModifiers;
@end
