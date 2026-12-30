#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
# Checks of the Cydia package:  check_deb.sh FILE.deb FOLDER.app TOOLCHAIN_PREFIX/ VERSION
# FOLDER.app is the app of the .ipa: the package must hold the same binary and the same resources, except the icons.
set -u
cd "$(dirname "$0")/.."
DEB=$1 APP=$2 B=$3 VERSION=$4 PKG=io.github.drwerke.vncview R=0
bad() { echo "FAIL: $*"; R=1; }
X=$(mktemp -d) || exit 1; trap 'rm -rf "$X"' EXIT
D="$X/root/Applications/VNCview.app"

echo "== members"
[ "$(ar t "$DEB" | tr '\n' ' ')" = "debian-binary control.tar.gz data.tar.gz " ] || bad "deb members"
dpkg-deb -R "$DEB" "$X/root" || exit 1

echo "== control"
field() { dpkg-deb -f "$DEB" "$1"; }
expect() { [ "$(field "$1")" = "$2" ] || bad "control $1: $(field "$1")"; }
expect Package "$PKG"
expect Name VNCview
expect Version "$VERSION"
expect Architecture iphoneos-arm
expect Depends "firmware (>= 6.0), firmware (<< 11.0)"
expect Section Networking
expect Maintainer "drwerke <370680006+drwerke@users.noreply.github.com>"
expect Author drwerke
expect Homepage https://github.com/drwerke/VNCview
SIZE=$(cd "$X/root" && du -sk --apparent-size --exclude=DEBIAN . | cut -f1)
expect Installed-Size "$SIZE"
[ "$(ls "$X/root/DEBIAN" | LC_ALL=C sort | tr '\n' ' ')" = "control md5sums postinst postrm " ] || bad "control archive files"

echo "== files, owners, permissions"
for t in --ctrl-tarfile --fsys-tarfile; do
    dpkg-deb $t "$DEB" | tar -tv --numeric-owner | awk '$2 != "0/0"' | grep . && bad "owner is not 0:0"
done
dpkg-deb --fsys-tarfile "$DEB" | tar -t | grep -vE '^\./(Applications/(VNCview\.app/.*)?)?$' && bad "files outside /Applications/VNCview.app"
dpkg-deb -c "$DEB" | grep -vE '^[-d]' && bad "links or special files"
find "$X/root" -type d ! -perm 755 | grep . && bad "directory not 0755"
for f in "$D/VNCview" "$X/root/DEBIAN/postinst" "$X/root/DEBIAN/postrm"; do
    [ "$(stat -c %a "$f")" = 755 ] || bad "${f#"$X/root/"} not 0755"
done
find "$X/root" -type f ! -path "$D/VNCview" ! -name postinst ! -name postrm ! -perm 644 | grep . && bad "file not 0644"

echo "== md5sums"
(cd "$X/root" && md5sum --quiet --strict -c DEBIAN/md5sums) || bad "wrong md5sums"
[ "$(cd "$X/root" && find . -type f ! -path './DEBIAN/*' | wc -l)" = "$(wc -l < "$X/root/DEBIAN/md5sums")" ] || bad "md5sums incomplete"

echo "== same app as the .ipa"
cmp "$D/VNCview" "$APP/VNCview" || bad "binary differs from the .ipa"
( cd "$APP" && find . -type f ! -name 'Icon*.png' ) | while read -r f; do cmp -s "$APP/$f" "$D/$f" || echo "$f"; done |
    grep . && bad "resources differ from the .ipa"
for f in res/deb/*.png; do cmp -s "$f" "$D/${f##*/}" || bad "icon not from res/deb: ${f##*/}"; done
python3 -I -c '
import os,struct,sys,plistlib
d=sys.argv[1]
p=plistlib.load(open(d+"/Info.plist","rb"))
assert p["UIPrerenderedIcon"] is True and p["CFBundleShortVersionString"]==sys.argv[2]
for n in p["CFBundleIconFiles"]:
    h=open(os.path.join(d,n),"rb").read(26)
    assert h[25]==6, n+": no alpha channel, not a rounded icon"
' "$D" "$VERSION" || bad "Info.plist or icons"

echo "== binary"
for a in armv7 armv7s; do
    "$B"lipo -info "$D/VNCview" | grep -qw "$a" || bad "missing architecture $a"
    "$B"otool -arch $a -l "$D/VNCview" | grep -A2 LC_VERSION_MIN_IPHONEOS | grep -q 'version 6.0' || bad "$a: minos is not 6.0"
done
"$B"ldid -e "$D/VNCview" | grep -q "<string>$PKG</string>" || bad "entitlements"

echo "== personal data"
grep -rIl '/home/' "$X/root" && bad "path /home"
python3 -B tools/check_private.py "$X/root" || bad "personal data"

[ $R = 0 ] && echo "DEB CHECKS PASSED" || echo "DEB CHECKS FAILED"
exit $R
