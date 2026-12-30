#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Legacygram contributors
# Copyright (C) 2026 PLX6amp contributors
# Modified on 2026-12-23 for PLX6amp: paths adapted to this repository (copied from Legacygram's ios/tools/setup_toolchain.sh).
# Modified on 2026-12-24 for PLX6amp: the OpenSSL 3.5 recipe comes from the openssl-ios6 repository.
# Copyright (C) 2026 VNCview contributors
# Modified on 2026-12-30 for VNCview: OpenSSL removed (copied from PLX6amp).
# Prepares toolchain/ (Linux x86_64): Theos toolchain and iPhoneOS 9.3 SDK.
#   tools/setup_toolchain.sh     then   make TC=toolchain ipa
# Needs no root. Downloads about 100 MB; the files are checked against fixed SHA-256 hashes. The Apple SDK is not part
# of this repository: check that you are allowed to use it.
set -euo pipefail
TOOLS="$(cd "$(dirname "$0")" && pwd)"
ROOT="${TOOLS%/*}/toolchain"
mkdir -p "$ROOT/dl"; cd "$ROOT"
get() { # url file sha256
  [ -f "dl/$2" ] || curl -fL -o "dl/$2" "$1"
  echo "$3  dl/$2" | sha256sum -c -
}
get https://github.com/L1ghtmann/llvm-project/releases/download/test-210562a/iOSToolchain-x86_64.tar.xz iOSToolchain-x86_64.tar.xz \
    a72a7a577e2fbe2838b6b5e9c72034fa7d114af96f0e1d4b016f18730ce4056e
get https://github.com/theos/sdks/releases/download/master-146e41f/iPhoneOS9.3.sdk.tar.xz sdk93.tar.xz \
    39df195271aadab894e740ae957005b9af8090593399dffc9aa6204008de3cc1
[ -d linux ] || tar xJf dl/iOSToolchain-x86_64.tar.xz
[ -d iPhoneOS9.3.sdk ] || tar xJf dl/sdk93.tar.xz
# The package mentions liblaunch.dylib but does not ship its .tbd: ld64 would stop.
sed -i 's# /usr/lib/system/liblaunch.dylib,##' iPhoneOS9.3.sdk/usr/lib/libSystem.B.tbd
# The libsystem_c stub omits the functions resolved at run time (memcpy & co.), present on every iOS.
C=iPhoneOS9.3.sdk/usr/lib/system/libsystem_c.tbd
for f in _memchr _memcmp _memcpy _memmove _memset _strchr _strcmp _strncmp; do
  grep -qE "[ ,]$f[ ,]" "$C" || sed -i "0,/symbols: *\[ /s//&$f, /" "$C"
done
echo "Now the FFmpeg H.264 decoder (LGPL, see THIRD_PARTY.md): tools/build_ffmpeg.sh armv7 armv7s host"
echo "Then: make TC=toolchain ipa"
