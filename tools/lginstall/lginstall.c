/* SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 Legacygram contributors
 * Copyright (C) 2026 VNCview contributors */
/* Modified on 2026-12-23 for PLX6amp: one output message translated to English. */
/* Modified on 2026-12-30 for VNCview: copied from PLX6amp; added -u BUNDLE_ID (uninstall a user app). */
/* lginstall: asks iOS's own installer (installd) to install an .ipa as a USER app. Runs on the jailbroken phone, as root.
 *
 * Why it exists: SpringBoard on iOS 6 skips system apps (those in /Applications) when it lists the apps that may show
 * notifications, so Legacygram must be a user app. The phone needs AppSync Unified, because our signature is not Apple's.
 * MobileInstallation is a private framework: everything is looked up at run time and a missing symbol is a clean error. */
#include <CoreFoundation/CoreFoundation.h>
#include <dlfcn.h>
#include <stdio.h>

typedef int (*install_fn)(CFStringRef path_or_id, CFDictionaryRef options, void (*cb)(CFDictionaryRef, void *), void *ctx);

static void progress(CFDictionaryRef d, void *ctx)
{
    char s[128];
    CFTypeRef v = d ? CFDictionaryGetValue(d, CFSTR("Status")) : NULL;
    (void)ctx;
    if (v && CFGetTypeID(v) == CFStringGetTypeID() && CFStringGetCString((CFStringRef)v, s, sizeof s, kCFStringEncodingUTF8))
        printf("  %s\n", s);
    v = d ? CFDictionaryGetValue(d, CFSTR("Error")) : NULL;
    if (v && CFGetTypeID(v) == CFStringGetTypeID() && CFStringGetCString((CFStringRef)v, s, sizeof s, kCFStringEncodingUTF8))
        printf("  error: %s\n", s);
}

int main(int argc, char **argv)
{
    void *h;
    install_fn f;
    CFStringRef path;
    CFDictionaryRef opt;
    const void *k[1], *v[1];
    int rc;
    int uninstall = argc == 3 && argv[1][0] == '-' && argv[1][1] == 'u' && !argv[1][2];
    if (argc != 2 && !uninstall) { fprintf(stderr, "usage: lginstall FILE.ipa | lginstall -u BUNDLE_ID\n"); return 2; }
    h = dlopen("/System/Library/PrivateFrameworks/MobileInstallation.framework/MobileInstallation", RTLD_LAZY);
    f = h ? (install_fn)dlsym(h, uninstall ? "MobileInstallationUninstall" : "MobileInstallationInstall") : NULL;
    if (!f) { fprintf(stderr, "iOS installer not found\n"); return 3; }
    path = CFStringCreateWithCString(NULL, argv[argc - 1], kCFStringEncodingUTF8);
    k[0] = CFSTR("ApplicationType"); v[0] = CFSTR("User");
    opt = CFDictionaryCreate(NULL, k, v, 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
    rc = f(path, uninstall ? NULL : opt, progress, NULL);
    printf("%s result: %d\n", uninstall ? "uninstallation" : "installation", rc);
    return rc == 0 ? 0 : 1;
}
