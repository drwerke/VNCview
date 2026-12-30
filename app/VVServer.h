// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// Saved server model (NSUserDefaults, never the password) and address parsing.
#import <Foundation/Foundation.h>
#include "vv_rfb.h"

typedef NS_ENUM(NSInteger, VVQuality) { VVQualityAuto, VVQualityHigh, VVQualityMedium, VVQualityLow };
// How touches drive the remote. Auto chooses from the desktop name. The values are saved: do not renumber.
typedef NS_ENUM(NSInteger, VVTouchMode) { VVTouchModeAuto, VVTouchModeDesktop, VVTouchModeDirect };

// H.264 video. The values are saved: do not renumber.
typedef NS_ENUM(NSInteger, VVH264Mode) { VVH264ModeAuto, VVH264ModeOff };

@interface VVServer : NSObject
@property (nonatomic, copy) NSString *identifier;
@property (nonatomic, copy) NSString *name;
@property (nonatomic, copy) NSString *host;
@property (nonatomic) int port;
@property (nonatomic) BOOL viewOnly;
@property (nonatomic) BOOL scaleToFit;
@property (nonatomic) VVQuality quality;
@property (nonatomic) VVTouchMode touchMode;
@property (nonatomic) VVH264Mode h264;

// YES when a server announcing this desktop name is to be driven by direct touch.
- (BOOL)usesDirectTouchForDesktopName:(NSString *)name;

- (NSString *)displayName;
- (NSString *)address;
- (vv_options)options;

// Accepts "host", "host:display" (display < 100 -> 5900 + n), "host:port", "host::port",
// "[v6]:n" and bare IPv6. Leaves *port unchanged when the text names none. Returns nil if invalid.
+ (NSString *)hostFromInput:(NSString *)input port:(int *)port;

+ (NSMutableArray *)loadAll;
+ (void)saveAll:(NSArray *)servers;
@end
