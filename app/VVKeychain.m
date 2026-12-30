// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
#import "VVKeychain.h"
#import <Security/Security.h>

static NSMutableDictionary *VVQuery(NSString *account)
{
    return [@{ (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
               (__bridge id)kSecAttrService: @"VNCview",
               (__bridge id)kSecAttrAccount: account } mutableCopy];
}

NSString *VVKeychainPassword(NSString *account)
{
    if (![account length]) return nil;
    NSMutableDictionary *q = VVQuery(account);
    q[(__bridge id)kSecReturnData] = @YES;
    q[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
    CFTypeRef r = NULL;
    if (SecItemCopyMatching((__bridge CFDictionaryRef)q, &r) != errSecSuccess || !r) return nil;
    NSData *data = CFBridgingRelease(r);
    return [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding];
}

BOOL VVKeychainSetPassword(NSString *account, NSString *password)
{
    if (![account length]) return NO;
    SecItemDelete((__bridge CFDictionaryRef)VVQuery(account));
    if (![password length]) return YES;
    NSMutableDictionary *q = VVQuery(account);
    q[(__bridge id)kSecValueData] = [password dataUsingEncoding:NSUTF8StringEncoding];
    q[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
    return SecItemAdd((__bridge CFDictionaryRef)q, NULL) == errSecSuccess;
}
