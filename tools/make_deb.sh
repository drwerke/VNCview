#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
# Adapted from OpenTerminal's tools/make_deb.sh.
# Cydia package: gzip members, root:wheel (0:0).  make_deb.sh FOLDER.app VERSION
# FOLDER.app is the app built for the .ipa (same signed binary); only the icons are replaced, with those of res/deb.
set -eu
cd "$(dirname "$0")/.."
APP=$1 VERSION=$2 PKG=io.github.drwerke.vncview
S=$(mktemp -d); trap 'rm -rf "$S"' EXIT
D="$S/Applications/VNCview.app"
mkdir -p "$S/DEBIAN" "$S/Applications" debs
cp -R "$APP" "$D"
cp res/deb/*.png packaging/README.txt "$D/"
cp packaging/postinst packaging/postrm "$S/DEBIAN/"
find "$S" -type d -exec chmod 755 {} +
find "$S" -type f -exec chmod 644 {} +
chmod 755 "$D/VNCview" "$S/DEBIAN/postinst" "$S/DEBIAN/postrm"
SIZE=$(cd "$S" && du -sk --apparent-size --exclude=DEBIAN . | cut -f1)
sed -e "s/@VERSION@/$VERSION/" -e "s/@SIZE@/$SIZE/" packaging/control > "$S/DEBIAN/control"
(cd "$S" && find . -type f ! -path './DEBIAN/*' | sed 's|^\./||' | LC_ALL=C sort | xargs -d '\n' md5sum) > "$S/DEBIAN/md5sums"
chmod 644 "$S/DEBIAN/control" "$S/DEBIAN/md5sums"
OUT="debs/${PKG}_${VERSION}_iphoneos-arm.deb"
dpkg-deb --root-owner-group -Zgzip -z9 --build "$S" "$OUT"
ls -l "$OUT"
