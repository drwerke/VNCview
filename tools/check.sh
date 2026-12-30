#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 PLX6amp contributors
# Copyright (C) 2026 VNCview contributors
# Modified on 2026-12-30 for VNCview: no TLS library, own resource list and Info.plist checks (copied from PLX6amp).
# Checks of the package:  check.sh FOLDER.app TOOLCHAIN_PREFIX/ NAME BUNDLE_ID
APP=$1; B=$2; BIN="$APP/$3"; R=0
echo "== architectures"; "$B"lipo -info "$BIN" || R=1
for a in armv7 armv7s; do
    "$B"lipo -info "$BIN" | grep -qw "$a" || { echo "missing architecture $a"; R=1; }
    echo "== $a: minimum version"; "$B"otool -arch $a -l "$BIN" | grep -A2 LC_VERSION_MIN_IPHONEOS | grep -E 'version|sdk'
    "$B"otool -arch $a -l "$BIN" | grep -A2 LC_VERSION_MIN_IPHONEOS | grep -q 'version 6.0' || { echo "minos is not 6.0"; R=1; }
    echo "== $a: symbols iOS 6 does not have"
    U=$("$B"nm -arch $a -u "$BIN") || R=1
    if echo "$U" | grep -E '(^| )_(clock_gettime|clock_gettime_nsec_np|getentropy|memset_pattern[0-9]+|__memmove_chk_darwin|openat|fdopendir|utimensat|timingsafe_bcmp|os_unfair_lock_lock|_?os_log.*|CCRandomGenerateBytes|SecTrustCopyKey|dispatch_block_create|OBJC_CLASS_\$_(NSURLSession.*|NSURLComponents|UIAlertController|UIUserNotificationSettings|UIVisualEffectView|UIBlurEffect))$'; then R=1
    else echo "none of the list"; fi
    echo "== $a: VideoToolbox is loaded at run time only"
    if echo "$U" | grep -E '_(VTDecompression|VTCompression|VTSession|FigVideo)'; then R=1; else echo "not imported"; fi
done
echo "== resources"
for f in Info.plist LICENSE THIRD_PARTY.md COPYING.LGPLv2.1 Icon.png Icon@2x.png Icon-72.png Icon-72@2x.png Icon-Small.png Icon-Small@2x.png Icon-Small-50.png \
         Icon-Small-50@2x.png Default.png Default@2x.png Default-568h@2x.png Default-Portrait~ipad.png Default-Portrait@2x~ipad.png \
         Default-Landscape~ipad.png Default-Landscape@2x~ipad.png en.lproj/Localizable.strings it.lproj/Localizable.strings; do
    [ -s "$APP/$f" ] || { echo "missing $f"; R=1; }
done
echo "== linked libraries"; "$B"otool -arch armv7 -L "$BIN" | tail -n +2 | sed 's/ (.*//'
echo "== signature and entitlements"; "$B"ldid -e "$BIN" | grep -A1 -E 'application-identifier|keychain' | grep -E 'key|string'
"$B"ldid -e "$BIN" | grep -q "<string>$4</string>" || { echo "entitlements do not name $4"; R=1; }
echo "== Info.plist"; python3 -I -c '
import plistlib,sys
d=plistlib.load(open(sys.argv[1],"rb"))
for k in ("CFBundleIdentifier","CFBundleExecutable","MinimumOSVersion","UIDeviceFamily","CFBundleLocalizations"): print(k,d[k])
assert d["CFBundleIdentifier"]==sys.argv[2] and d["MinimumOSVersion"]=="6.0"
assert d["UIDeviceFamily"]==[1,2] and "UIBackgroundModes" not in d
' "$APP/Info.plist" "$4" || R=1
[ $R = 0 ] && echo "CHECKS PASSED" || echo "CHECKS FAILED"
exit $R
