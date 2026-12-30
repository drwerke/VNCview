// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// Server passwords, as generic password items keyed by the server identifier.
#import <Foundation/Foundation.h>

NSString *VVKeychainPassword(NSString *account);
// A nil or empty password deletes the item. Returns NO if the item could not be saved.
BOOL VVKeychainSetPassword(NSString *account, NSString *password);
