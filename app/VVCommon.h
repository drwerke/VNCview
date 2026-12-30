// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
// Shared helpers: localization, device idiom, orientations, icons drawn in code.
#import <UIKit/UIKit.h>

#define L(key) NSLocalizedString((key), nil)

extern NSString *const VVPrefServerClipboard;   // BOOL: server cut text goes to UIPasteboard

BOOL VVPad(void);
NSUInteger VVSupportedOrientations(void);
BOOL VVShouldRotate(UIInterfaceOrientation o);

// White glyphs (used as alpha masks by bars). Names: close keyboard pointer fit clipboard info help home lock
UIImage *VVIcon(NSString *name);
void VVPurgeCaches(void);

void VVAlert(NSString *title, NSString *message);

@interface VVNavigationController : UINavigationController
@end

@interface VVTableViewController : UITableViewController
@end
