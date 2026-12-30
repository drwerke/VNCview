// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVServer.h"

static NSString *const kServersKey = @"servers";

static BOOL VVAllFrom(NSString *s, NSString *chars)
{
    NSCharacterSet *bad = [[NSCharacterSet characterSetWithCharactersInString:chars] invertedSet];
    return [s length] && [s rangeOfCharacterFromSet:bad].location == NSNotFound;
}

static BOOL VVParseNumber(NSString *s, BOOL display, int *port)
{
    if (!VVAllFrom(s, @"0123456789") || [s length] > 5) return NO;
    int n = [s intValue];
    if (display && n < 100) n += 5900;
    if (n < 1 || n > 65535) return NO;
    *port = n;
    return YES;
}

@implementation VVServer

- (id)init
{
    if ((self = [super init])) {
        CFUUIDRef u = CFUUIDCreate(NULL);
        _identifier = CFBridgingRelease(CFUUIDCreateString(NULL, u));
        CFRelease(u);
        _name = @"";
        _host = @"";
        _port = 5900;
        _scaleToFit = YES;
    }
    return self;
}

- (NSString *)displayName { return [_name length] ? _name : _host; }

- (NSString *)address
{
    BOOL v6 = [_host rangeOfString:@":"].location != NSNotFound;
    return [NSString stringWithFormat:(v6 ? @"[%@]:%d" : @"%@:%d"), _host, _port];
}

- (vv_options)options
{
    vv_options o;
    vv_options_default(&o);
    o.view_only = _viewOnly ? 1 : 0;
    switch (_quality) {
        case VVQualityHigh:   o.jpeg_quality = 8; o.compress_level = 2; break;
        case VVQualityMedium: o.jpeg_quality = 5; o.compress_level = 6; break;
        case VVQualityLow:    o.jpeg_quality = 2; o.compress_level = 9; break;
        case VVQualityAuto:   break;
    }
    return o;
}

- (BOOL)usesDirectTouchForDesktopName:(NSString *)name
{
    if (_touchMode != VVTouchModeAuto) return _touchMode == VVTouchModeDirect;
    if (![name length]) return NO;
    if ([name caseInsensitiveCompare:@"iVNC"] == NSOrderedSame) return YES;
    return [name rangeOfString:@"iPhone" options:NSCaseInsensitiveSearch].location != NSNotFound
        || [name rangeOfString:@"iPad" options:NSCaseInsensitiveSearch].location != NSNotFound;
}

+ (NSString *)hostFromInput:(NSString *)input port:(int *)port
{
    NSString *s = [input stringByTrimmingCharactersInSet:[NSCharacterSet whitespaceAndNewlineCharacterSet]];
    if (![s length]) return nil;

    if ([s hasPrefix:@"["]) {
        NSRange close = [s rangeOfString:@"]"];
        if (close.location == NSNotFound || close.location < 2) return nil;
        NSString *host = [s substringWithRange:NSMakeRange(1, close.location - 1)];
        NSString *rest = [s substringFromIndex:NSMaxRange(close)];
        if (![rest length]) return host;
        if ([rest hasPrefix:@"::"]) return VVParseNumber([rest substringFromIndex:2], NO, port) ? host : nil;
        if ([rest hasPrefix:@":"]) return VVParseNumber([rest substringFromIndex:1], YES, port) ? host : nil;
        return nil;
    }

    NSArray *parts = [s componentsSeparatedByString:@":"];
    if ([parts count] == 1) return s;
    NSString *head = parts[0];
    if ([parts count] == 2) {
        if (![head length] || !VVParseNumber(parts[1], YES, port)) return nil;
        return head;
    }
    // "host::port", as opposed to a bare IPv6 address such as fe80::1
    if ([parts count] == 3 && [head length] && ![parts[1] length]
        && VVAllFrom(parts[2], @"0123456789")
        && ([parts[2] intValue] >= 100 || !VVAllFrom(head, @"0123456789abcdefABCDEF")))
        return VVParseNumber(parts[2], NO, port) ? head : nil;
    return s;
}

+ (NSMutableArray *)loadAll
{
    NSMutableArray *out = [NSMutableArray array];
    for (id d in [[NSUserDefaults standardUserDefaults] arrayForKey:kServersKey]) {
        if (![d isKindOfClass:[NSDictionary class]]) continue;
        VVServer *s = [[VVServer alloc] init];
        if (d[@"id"]) s.identifier = d[@"id"];
        s.name = d[@"name"] ?: @"";
        s.host = d[@"host"] ?: @"";
        s.port = [d[@"port"] intValue] ?: 5900;
        s.viewOnly = [d[@"viewOnly"] boolValue];
        s.scaleToFit = [d[@"fit"] boolValue];
        s.quality = [d[@"quality"] integerValue];
        NSInteger touch = [d[@"touch"] integerValue];   // absent in 0.1.0 entries: automatic
        s.touchMode = touch == VVTouchModeDesktop || touch == VVTouchModeDirect ? touch : VVTouchModeAuto;
        [out addObject:s];
    }
    return out;
}

+ (void)saveAll:(NSArray *)servers
{
    NSMutableArray *a = [NSMutableArray array];
    for (VVServer *s in servers)
        [a addObject:@{ @"id": s.identifier, @"name": s.name, @"host": s.host, @"port": @(s.port),
                        @"viewOnly": @(s.viewOnly), @"fit": @(s.scaleToFit), @"quality": @(s.quality),
                        @"touch": @(s.touchMode) }];
    NSUserDefaults *u = [NSUserDefaults standardUserDefaults];
    [u setObject:a forKey:kServersKey];
    [u synchronize];
}

@end
