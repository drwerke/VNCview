#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
"""Exported symbols of the libraries in an (old format) dyld shared cache.
usage: dsc_syms.py CACHE REGEX-OF-LIBRARY-PATHS [REGEX-OF-SYMBOLS]"""
import re, struct, sys

d = open(sys.argv[1], 'rb').read()
u32 = lambda o: struct.unpack_from('<I', d, o)[0]
moff, mcount, ioff, icount = struct.unpack_from('<4I', d, 16)
maps = [struct.unpack_from('<3Q', d, moff + 32 * i) for i in range(mcount)]  # address, size, fileoff

def off(a):
    return next(f + a - s for s, n, f in maps if s <= a < s + n)

for i in range(icount):
    addr, _, _, poff, _ = struct.unpack_from('<QQQII', d, ioff + 32 * i)
    path = d[poff:d.index(0, poff)].decode()
    if not re.search(sys.argv[2], path):
        continue
    h = off(addr)
    p = h + 28
    syms = []
    for _ in range(u32(h + 16)):
        cmd, size = struct.unpack_from('<2I', d, p)
        if cmd == 2:  # LC_SYMTAB: offsets into the cache file
            so, n, st, _ = struct.unpack_from('<4I', d, p + 8)
            for k in range(n):
                strx, typ, sect, _, val = struct.unpack_from('<IBBHI', d, so + 12 * k)
                if typ & 1 and typ & 0x0e == 0x0e:  # external, defined in a section
                    a = st + strx
                    syms.append(d[a:d.index(0, a)].decode('ascii', 'replace'))
        p += size
    print('== %s (%d exported)' % (path, len(syms)))
    for s in sorted(syms):
        if len(sys.argv) < 4 or re.search(sys.argv[3], s):
            print('  ' + s)
