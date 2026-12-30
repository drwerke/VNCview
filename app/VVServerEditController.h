// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVCommon.h"
@class VVServer;

@interface VVServerEditController : VVTableViewController
// server nil: a new one is created.
- (id)initWithServer:(VVServer *)server;
@property (nonatomic, copy) void (^onSave)(VVServer *server);
@end
