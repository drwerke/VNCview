// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVAppDelegate.h"
#import "VVCommon.h"
#import "VVServerListController.h"

@implementation VVAppDelegate

- (BOOL)application:(UIApplication *)app didFinishLaunchingWithOptions:(NSDictionary *)options
{
    [[NSUserDefaults standardUserDefaults] registerDefaults:@{ VVPrefServerClipboard: @YES }];
    self.window = [[UIWindow alloc] initWithFrame:[[UIScreen mainScreen] bounds]];
    VVServerListController *list = [[VVServerListController alloc] init];
    self.window.rootViewController = [[VVNavigationController alloc] initWithRootViewController:list];
    [self.window makeKeyAndVisible];
    return YES;
}

@end
