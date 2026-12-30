// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVKeyboardView.h"
#import "VVCommon.h"
#include "vv_rfb.h"

#define VV_KEY_W 46
#define VV_BAR_H 44

enum { TagFn = -1, TagCtrlAltDel = -2 };

@implementation VVKeyboardView {
    UIView *_bar;
    UIScrollView *_keys;
    UIScrollView *_functionKeys;
    NSMutableArray *_latchedButtons;    // modifier buttons currently latched, in press order
}

- (id)initWithFrame:(CGRect)frame
{
    if ((self = [super initWithFrame:frame])) {
        _autocorrectionType = UITextAutocorrectionTypeNo;
        _autocapitalizationType = UITextAutocapitalizationTypeNone;
        _spellCheckingType = UITextSpellCheckingTypeNo;
        _keyboardAppearance = UIKeyboardAppearanceAlert;
        _latchedButtons = [[NSMutableArray alloc] init];
    }
    return self;
}

- (BOOL)canBecomeFirstResponder { return YES; }

#pragma mark - bar

- (UIButton *)buttonTitled:(NSString *)title tag:(NSInteger)tag modifier:(BOOL)modifier x:(CGFloat)x width:(CGFloat)w
{
    UIButton *b = [UIButton buttonWithType:UIButtonTypeCustom];
    b.frame = CGRectMake(x + 2, 5, w - 4, VV_BAR_H - 10);
    b.tag = tag;
    b.backgroundColor = [UIColor colorWithWhite:0.32 alpha:1];
    b.titleLabel.font = [UIFont boldSystemFontOfSize:14];
    b.titleLabel.adjustsFontSizeToFitWidth = YES;
    [b setTitle:title forState:UIControlStateNormal];
    [b setTitleColor:[UIColor lightGrayColor] forState:UIControlStateHighlighted];
    [b addTarget:self action:modifier ? @selector(toggleModifier:) : @selector(special:)
        forControlEvents:UIControlEventTouchUpInside];
    return b;
}

// keys: pairs of title and keysym/tag
- (UIScrollView *)stripWithKeys:(NSArray *)keys
{
    UIScrollView *s = [[UIScrollView alloc] initWithFrame:CGRectMake(0, 0, 320, VV_BAR_H)];
    s.autoresizingMask = UIViewAutoresizingFlexibleWidth;
    s.showsHorizontalScrollIndicator = NO;
    CGFloat x = 2;
    for (NSUInteger i = 0; i + 1 < [keys count]; i += 2) {
        NSInteger tag = [keys[i + 1] integerValue];
        BOOL modifier = tag == VV_XK_Control_L || tag == VV_XK_Alt_L || tag == VV_XK_Super_L || tag == VV_XK_Shift_L;
        CGFloat w = tag == TagCtrlAltDel ? VV_KEY_W * 2 : VV_KEY_W;
        [s addSubview:[self buttonTitled:keys[i] tag:tag modifier:modifier x:x width:w]];
        x += w;
    }
    s.contentSize = CGSizeMake(x + 2, VV_BAR_H);
    return s;
}

- (UIView *)inputAccessoryView
{
    if (_bar) return _bar;
    _bar = [[UIView alloc] initWithFrame:CGRectMake(0, 0, 320, VV_BAR_H)];
    _bar.autoresizingMask = UIViewAutoresizingFlexibleWidth;
    _bar.backgroundColor = [UIColor colorWithWhite:0.12 alpha:1];
    _keys = [self stripWithKeys:@[
        @"Esc", @(VV_XK_Escape), @"Tab", @(VV_XK_Tab), @"Ctrl", @(VV_XK_Control_L), @"Alt", @(VV_XK_Alt_L),
        @"Cmd", @(VV_XK_Super_L), @"Shift", @(VV_XK_Shift_L),
        @"←", @(VV_XK_Left), @"↓", @(VV_XK_Down), @"↑", @(VV_XK_Up), @"→", @(VV_XK_Right),
        @"Fn", @(TagFn), @"Del", @(VV_XK_Delete), @"Ins", @(VV_XK_Insert), @"Home", @(VV_XK_Home),
        @"End", @(VV_XK_End), @"PgUp", @(VV_XK_Page_Up), @"PgDn", @(VV_XK_Page_Down),
        @"Ctrl-Alt-Del", @(TagCtrlAltDel) ]];
    NSMutableArray *fn = [NSMutableArray arrayWithObjects:@"‹ Fn", @(TagFn), nil];
    for (int i = 0; i < 12; i++) {
        [fn addObject:[NSString stringWithFormat:@"F%d", i + 1]];
        [fn addObject:@(VV_XK_F1 + i)];
    }
    _functionKeys = [self stripWithKeys:fn];
    _functionKeys.hidden = YES;
    [_bar addSubview:_keys];
    [_bar addSubview:_functionKeys];
    return _bar;
}

#pragma mark - keys

- (void)setButton:(UIButton *)b latched:(BOOL)on
{
    b.backgroundColor = on ? [UIColor colorWithRed:0.15 green:0.45 blue:0.9 alpha:1]
                           : [UIColor colorWithWhite:0.32 alpha:1];
}

- (void)toggleModifier:(UIButton *)b
{
    BOOL on = ![_latchedButtons containsObject:b];
    if (on) [_latchedButtons addObject:b];
    else [_latchedButtons removeObject:b];
    [self setButton:b latched:on];
}

- (void)releaseModifiers
{
    for (UIButton *b in _latchedButtons) [self setButton:b latched:NO];
    [_latchedButtons removeAllObjects];
}

// Press and release a key with the latched modifiers around it.
- (void)tapKeysym:(uint32_t)keysym
{
    if (!keysym) return;
    for (UIButton *b in _latchedButtons) [self.delegate keyboardKey:(uint32_t)b.tag down:YES];
    [self.delegate keyboardKey:keysym down:YES];
    [self.delegate keyboardKey:keysym down:NO];
    for (UIButton *b in [_latchedButtons reverseObjectEnumerator]) [self.delegate keyboardKey:(uint32_t)b.tag down:NO];
    [self releaseModifiers];
}

- (void)special:(UIButton *)b
{
    if (b.tag == TagFn) {
        _functionKeys.hidden = !_functionKeys.hidden;
        _keys.hidden = !_functionKeys.hidden;
    } else if (b.tag == TagCtrlAltDel) {
        [self releaseModifiers];
        const uint32_t keys[3] = { VV_XK_Control_L, VV_XK_Alt_L, VV_XK_Delete };
        for (int i = 0; i < 3; i++) [self.delegate keyboardKey:keys[i] down:YES];
        for (int i = 2; i >= 0; i--) [self.delegate keyboardKey:keys[i] down:NO];
    } else {
        [self tapKeysym:(uint32_t)b.tag];
    }
}

#pragma mark - UIKeyInput

- (BOOL)hasText { return YES; }     // so that delete is always delivered

- (void)insertText:(NSString *)text
{
    NSUInteger n = [text length];
    for (NSUInteger i = 0; i < n; i++) {
        uint32_t cp = [text characterAtIndex:i];
        if (cp >= 0xd800 && cp <= 0xdbff && i + 1 < n) {
            uint32_t low = [text characterAtIndex:i + 1];
            if (low >= 0xdc00 && low <= 0xdfff) {
                cp = 0x10000 + ((cp - 0xd800) << 10) + (low - 0xdc00);
                i++;
            }
        }
        [self tapKeysym:vv_keysym_from_unicode(cp)];
    }
}

- (void)deleteBackward { [self tapKeysym:VV_XK_BackSpace]; }

@end
