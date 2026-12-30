# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
"""A scripted RFB server that keeps a model of what the client's framebuffer must contain."""
import random
import select
import socket
import struct
import threading
import time
import zlib

# ---- DES (independent of the C implementation) ----

_IP = [58, 50, 42, 34, 26, 18, 10, 2, 60, 52, 44, 36, 28, 20, 12, 4, 62, 54, 46, 38, 30, 22, 14, 6, 64, 56, 48, 40,
       32, 24, 16, 8, 57, 49, 41, 33, 25, 17, 9, 1, 59, 51, 43, 35, 27, 19, 11, 3, 61, 53, 45, 37, 29, 21, 13, 5,
       63, 55, 47, 39, 31, 23, 15, 7]
_E = [32, 1, 2, 3, 4, 5, 4, 5, 6, 7, 8, 9, 8, 9, 10, 11, 12, 13, 12, 13, 14, 15, 16, 17, 16, 17, 18, 19, 20, 21,
      20, 21, 22, 23, 24, 25, 24, 25, 26, 27, 28, 29, 28, 29, 30, 31, 32, 1]
_P = [16, 7, 20, 21, 29, 12, 28, 17, 1, 15, 23, 26, 5, 18, 31, 10, 2, 8, 24, 14, 32, 27, 3, 9, 19, 13, 30, 6, 22,
      11, 4, 25]
_PC1 = [57, 49, 41, 33, 25, 17, 9, 1, 58, 50, 42, 34, 26, 18, 10, 2, 59, 51, 43, 35, 27, 19, 11, 3, 60, 52, 44, 36,
        63, 55, 47, 39, 31, 23, 15, 7, 62, 54, 46, 38, 30, 22, 14, 6, 61, 53, 45, 37, 29, 21, 13, 5, 28, 20, 12, 4]
_PC2 = [14, 17, 11, 24, 1, 5, 3, 28, 15, 6, 21, 10, 23, 19, 12, 4, 26, 8, 16, 7, 27, 20, 13, 2, 41, 52, 31, 37, 47,
        55, 30, 40, 51, 45, 33, 48, 44, 49, 39, 56, 34, 53, 46, 42, 50, 36, 29, 32]
_S = [bytes.fromhex(s) for s in (
    "e4d12fb83a6c5907 0f74e2d1a6cb9538 41e8d62bfc973a50 fc8249175b3ea06d",
    "f18e6b34972dc05a 3d47f28ec01a69b5 0e7ba4d158c6932f d8a13f42b67c05e9",
    "a09e63f51dc7b428 d709346a285ecbf1 d6498f30b12c5ae7 1ad069874fe3b52c",
    "7de3069a1285bc4f d8b56f03472c1ae9 a690cb7df13e5284 3f06a1d8945bc72e",
    "2c417ab6853fd0e9 eb2c47d150fa3986 421bad78f9c5630e b8c71e2d6f09a453",
    "c1af92680d34e75b af427c9561de0b38 9ef528c3704a1db6 432c95fabe17608d",
    "4b2ef08d3c975a61 d0b7491ae35c2f86 14bdc37eaf680592 6bd814a7950fe23c",
    "d2846fb1a93e50c7 1fd8a374c56b0e92 7b419ce206adf358 21e74a8dfc90356b")]
_SHIFTS = [1, 1, 2, 2, 2, 2, 2, 2, 1, 2, 2, 2, 2, 2, 2, 1]


def _perm(v, table, bits):
    r = 0
    for t in table:
        r = r << 1 | (v >> (bits - t)) & 1
    return r


def des_encrypt(key, block):
    k = _perm(int.from_bytes(key, "big"), _PC1, 64)
    c, d = k >> 28, k & 0xfffffff
    v = _perm(int.from_bytes(block, "big"), _IP, 64)
    left, right = v >> 32, v & 0xffffffff
    for s in _SHIFTS:
        c = (c << s | c >> (28 - s)) & 0xfffffff
        d = (d << s | d >> (28 - s)) & 0xfffffff
        x = _perm(right, _E, 32) ^ _perm(c << 28 | d, _PC2, 56)
        f = 0
        for i in range(8):
            six = x >> (42 - 6 * i) & 63
            nibbles = _S[i]
            index = ((six >> 4 & 2) | (six & 1)) * 16 + (six >> 1 & 15)
            byte = nibbles[index // 2]
            f = f << 4 | (byte >> 4 if index % 2 == 0 else byte & 15)
        left, right = right, left ^ _perm(f, _P, 32)
    fp = [0] * 64
    for i, t in enumerate(_IP):
        fp[t - 1] = i + 1
    return _perm(right << 32 | left, fp, 64).to_bytes(8, "big")


def vnc_response(password, challenge):
    key = bytes(int(f"{b:08b}"[::-1], 2) for b in password.encode("latin-1")[:8].ljust(8, b"\0"))
    return des_encrypt(key, challenge[:8]) + des_encrypt(key, challenge[8:])


assert des_encrypt(bytes.fromhex("133457799BBCDFF1"), bytes.fromhex("0123456789ABCDEF")).hex() == "85e813540f0ab405"


# ---- pixels ----

def PIXEL(c):
    return struct.pack("<I", c)


def TPIXEL(c):
    return bytes((c >> 16 & 255, c >> 8 & 255, c & 255))


def CPIXEL(c):
    return bytes((c & 255, c >> 8 & 255, c >> 16 & 255))


def compact(n):
    out = [n & 0x7f]
    if n > 0x7f:
        out[0] |= 0x80
        out.append(n >> 7 & 0x7f)
        if n > 0x3fff:
            out[1] |= 0x80
            out.append(n >> 14 & 0xff)
    return bytes(out)


class Screen:
    """Model framebuffer plus one encoder per rectangle type."""

    def __init__(self, w, h, seed=1):
        self.rnd = random.Random(seed)
        self.zlib = zlib.compressobj()
        self.zrle = zlib.compressobj()
        self.tight = [zlib.compressobj() for _ in range(4)]
        self.resize(w, h)

    def resize(self, w, h):
        self.w, self.h = w, h
        self.fb = [0] * (w * h)

    def colour(self):
        return self.rnd.randrange(1 << 24)

    def noise(self, w, h, colours=None):
        """Pixels with runs, optionally from a fixed palette."""
        out = []
        while len(out) < w * h:
            c = self.rnd.choice(colours) if colours else self.colour()
            n = 1 if self.rnd.random() < 0.7 else self.rnd.randrange(1, 40)
            out.extend([c] * n)
        return out[:w * h]

    def put(self, x, y, w, h, pix):
        assert x + w <= self.w and y + h <= self.h
        for j in range(h):
            self.fb[(y + j) * self.w + x:(y + j) * self.w + x + w] = pix[j * w:(j + 1) * w]

    def fill(self, x, y, w, h, c):
        self.put(x, y, w, h, [c] * (w * h))

    @staticmethod
    def rect(x, y, w, h, enc, body=b""):
        return struct.pack(">HHHHi", x, y, w, h, enc) + body

    def raw(self, x, y, w, h):
        pix = self.noise(w, h)
        self.put(x, y, w, h, pix)
        # The unused fourth byte may hold anything.
        return self.rect(x, y, w, h, 0, b"".join(struct.pack("<I", p | 0xab000000) for p in pix))

    def copyrect(self, x, y, w, h, sx, sy):
        pix = [p for j in range(h) for p in self.fb[(sy + j) * self.w + sx:(sy + j) * self.w + sx + w]]
        self.put(x, y, w, h, pix)
        return self.rect(x, y, w, h, 1, struct.pack(">HH", sx, sy))

    def rre(self, x, y, w, h, n):
        bg = self.colour()
        self.fill(x, y, w, h, bg)
        body = PIXEL(bg)
        for _ in range(n):
            sw, sh = self.rnd.randrange(1, min(w, 20) + 1), self.rnd.randrange(1, min(h, 20) + 1)
            sx, sy, c = self.rnd.randrange(w - sw + 1), self.rnd.randrange(h - sh + 1), self.colour()
            self.fill(x + sx, y + sy, sw, sh, c)
            body += PIXEL(c) + struct.pack(">HHHH", sx, sy, sw, sh)
        return self.rect(x, y, w, h, 2, struct.pack(">I", n) + body)

    def hextile(self, x, y, w, h):
        out = b""
        bg = fg = None
        index = 0
        for ty in range(0, h, 16):
            for tx in range(0, w, 16):
                tw, th = min(16, w - tx), min(16, h - ty)
                kind = ("plain", "raw", "coloured", "fg", "bg", "same", "many")[index % 7]
                index += 1
                if kind == "raw":
                    pix = self.noise(tw, th)
                    self.put(x + tx, y + ty, tw, th, pix)
                    out += b"\x01" + b"".join(map(PIXEL, pix))
                    bg = fg = None
                    continue
                flags, body = 0, b""
                if bg is None or kind in ("plain", "bg"):
                    bg = self.colour()
                    flags |= 2
                    body += PIXEL(bg)
                self.fill(x + tx, y + ty, tw, th, bg)
                if kind in ("coloured", "fg", "same", "many"):
                    coloured = kind == "coloured"
                    if not coloured and (fg is None or kind != "same"):
                        fg = self.colour()
                        flags |= 4
                        body += PIXEL(fg)
                    n = 255 if kind == "many" else self.rnd.randrange(1, 9)
                    flags |= 8 | (16 if coloured else 0)
                    body += bytes((n,))
                    for _ in range(n):
                        sx, sy = self.rnd.randrange(tw), self.rnd.randrange(th)
                        sw, sh = self.rnd.randrange(1, tw - sx + 1), self.rnd.randrange(1, th - sy + 1)
                        c = self.colour() if coloured else fg
                        self.fill(x + tx + sx, y + ty + sy, sw, sh, c)
                        if coloured:
                            body += PIXEL(c)
                        body += bytes((sx << 4 | sy, (sw - 1) << 4 | (sh - 1)))
                    if coloured:
                        fg = None
                out += bytes((flags,)) + body
        return self.rect(x, y, w, h, 5, out)

    def zlib_rect(self, x, y, w, h):
        pix = self.noise(w, h)
        self.put(x, y, w, h, pix)
        data = self.zlib.compress(b"".join(map(PIXEL, pix))) + self.zlib.flush(zlib.Z_SYNC_FLUSH)
        return self.rect(x, y, w, h, 6, struct.pack(">I", len(data)) + data)

    def tight_fill(self, x, y, w, h):
        c = self.colour()
        self.fill(x, y, w, h, c)
        return self.rect(x, y, w, h, 7, b"\x80" + TPIXEL(c))

    def tight_jpeg(self, x, y, w, h, size=100):
        self.fill(x, y, w, h, 0x112233)
        data = b"FAKEJPEG" + bytes(size - 8)
        return self.rect(x, y, w, h, 7, b"\x90" + compact(len(data)) + data)

    def tight_basic(self, x, y, w, h, filt="copy", stream=0, reset=0, colours=0, explicit=None):
        head = b""
        if filt == "palette":
            palette = [self.colour() for _ in range(colours)]
            pix = self.noise(w, h, palette)
            head = bytes((1, colours - 1)) + b"".join(map(TPIXEL, palette))
            if colours == 2:
                data = bytearray()
                for j in range(h):
                    row = bytearray((w + 7) // 8)
                    for i in range(w):
                        if pix[j * w + i] == palette[1]:
                            row[i // 8] |= 0x80 >> (i % 8)
                    data += row
            else:
                data = bytes(palette.index(p) for p in pix)
        else:
            pix = self.noise(w, h)
            if filt == "gradient":
                head = b"\x02"
                data = bytearray()
                for j in range(h):
                    for i in range(w):
                        for shift in (16, 8, 0):
                            def at(a, b):
                                return pix[b * w + a] >> shift & 255 if a >= 0 and b >= 0 else 0
                            pred = max(0, min(255, at(i - 1, j) + at(i, j - 1) - at(i - 1, j - 1)))
                            data.append((at(i, j) - pred) & 255)
            else:
                if explicit:
                    head = b"\x00"
                data = b"".join(map(TPIXEL, pix))
        self.put(x, y, w, h, pix)
        for i in range(4):
            if reset & 1 << i:
                self.tight[i] = zlib.compressobj()
        ctl = stream << 4 | reset | (0x40 if head else 0)
        data = bytes(data)
        if len(data) >= 12:
            z = self.tight[stream]
            packed = z.compress(data) + z.flush(zlib.Z_SYNC_FLUSH)
            data = compact(len(packed)) + packed
        return self.rect(x, y, w, h, 7, bytes((ctl,)) + head + data)

    def zrle_rect(self, x, y, w, h):
        out = bytearray()
        kinds = ("raw", "solid", "p2", "p4", "p16", "p3", "rle", "prle", "prle127", "long")
        index = 0
        for ty in range(0, h, 64):
            for tx in range(0, w, 64):
                tw, th = min(64, w - tx), min(64, h - ty)
                kind = kinds[index % len(kinds)]
                index += 1
                if kind == "raw":
                    pix = self.noise(tw, th)
                    out += b"\x00" + b"".join(map(CPIXEL, pix))
                elif kind == "solid":
                    c = self.colour()
                    pix = [c] * (tw * th)
                    out += b"\x01" + CPIXEL(c)
                elif kind in ("p2", "p3", "p4", "p16"):
                    n = int(kind[1:])
                    bits = 1 if n == 2 else 2 if n <= 4 else 4
                    palette = [self.colour() for _ in range(n)]
                    pix = self.noise(tw, th, palette)
                    out += bytes((n,)) + b"".join(map(CPIXEL, palette))
                    for j in range(th):
                        row = bytearray((tw * bits + 7) // 8)
                        for i in range(tw):
                            row[i * bits // 8] |= palette.index(pix[j * tw + i]) << (8 - bits - i * bits % 8)
                        out += row
                else:
                    palette = None
                    if kind.startswith("prle"):
                        palette = [self.colour() for _ in range(127 if kind == "prle127" else 2)]
                        out += bytes((128 + len(palette),)) + b"".join(map(CPIXEL, palette))
                    else:
                        out += b"\x80"
                    if kind == "long":  # one run longer than 255*3
                        c = self.colour()
                        pix = [c] * (tw * th)
                    else:
                        pix = self.noise(tw, th, palette)
                    i = 0
                    while i < len(pix):
                        n = 1
                        while i + n < len(pix) and pix[i + n] == pix[i]:
                            n += 1
                        rest, length = n - 1, bytearray()
                        while rest >= 255:
                            length.append(255)
                            rest -= 255
                        length.append(rest)
                        if palette is None:
                            out += CPIXEL(pix[i]) + length
                        elif n == 1:
                            out.append(palette.index(pix[i]))
                        else:
                            out.append(128 | palette.index(pix[i]))
                            out += length
                        i += n
                self.put(x + tx, y + ty, tw, th, pix)
        data = self.zrle.compress(bytes(out)) + self.zrle.flush(zlib.Z_SYNC_FLUSH)
        return self.rect(x, y, w, h, 16, struct.pack(">I", len(data)) + data)

    def desktop_size(self, w, h):
        self.resize(w, h)
        return self.rect(0, 0, w, h, -223)

    def ext_desktop_size(self, w, h, reason=0, status=0):
        if not (reason == 1 and status):
            if (w, h) != (self.w, self.h):
                self.resize(w, h)
        body = bytes((1, 0, 0, 0)) + struct.pack(">IHHHHI", 0, 0, 0, w, h, 0)
        return self.rect(reason, status, w, h, -308, body)

    def last_rect(self):
        return self.rect(0, 0, 0, 0, -224)

    def dump(self):
        return struct.pack("<II", self.w, self.h) + struct.pack(f"<{len(self.fb)}I", *self.fb)


FENCE_REQUEST = 0x80000000


def fence(flags, payload=b"", length=None):
    return struct.pack(">B3xIB", 248, flags, len(payload) if length is None else length) + payload


END_OF_CONTINUOUS = b"\x96"


def update(rects, count=None):
    return struct.pack(">BBH", 0, 0, len(rects) if count is None else count) + b"".join(rects)


class Peer:
    """The server side of one connection."""

    def __init__(self, sock, chunked=False):
        self.sock = sock
        self.chunked = chunked
        self.rnd = random.Random(7)
        self.messages = []  # (type, fields) received from the client
        self.probes = []    # arrival times of the client's own fences
        self.delay = 0      # seconds before one of them is answered
        self.sock.settimeout(20)

    def send(self, data):
        if not self.chunked:
            self.sock.sendall(data)
            return
        i = 0
        while i < len(data):
            n = self.rnd.choice((1, 3, 17, 500, 4000, 30000))
            self.sock.sendall(data[i:i + n])
            i += n
            if self.rnd.random() < 0.05:
                time.sleep(0.001)

    def recv(self, n):
        out = b""
        while len(out) < n:
            piece = self.sock.recv(n - len(out))
            if not piece:
                raise EOFError
            out += piece
        return out

    def message(self):
        """The next message; the client's round trip fences are answered on the way and not returned."""
        while True:
            got = self.read_one()
            if got:
                return got

    def readable(self, timeout):
        return bool(select.select([self.sock], [], [], timeout)[0])

    def read_one(self):
        """Reads one message; None if it was a fence of the client, which is answered here."""
        t = self.recv(1)[0]
        if t == 0:
            fields = self.recv(19)[3:]
        elif t == 2:
            n = struct.unpack(">xH", self.recv(3))[0]
            fields = list(struct.unpack(f">{n}i", self.recv(4 * n)))
        elif t == 3:
            fields = struct.unpack(">BHHHH", self.recv(9))
        elif t == 4:
            fields = struct.unpack(">BxxI", self.recv(7))
        elif t == 5:
            fields = struct.unpack(">BHH", self.recv(5))
        elif t == 6:
            n = struct.unpack(">3xI", self.recv(7))[0]
            fields = self.recv(n)
        elif t == 150:  # EnableContinuousUpdates
            fields = struct.unpack(">BHHHH", self.recv(9))
        elif t == 248:  # Fence
            flags, n = struct.unpack(">3xIB", self.recv(8))
            fields = (flags, self.recv(n))
            if flags & FENCE_REQUEST:
                # Request alone, "VVrt" and a number.
                assert flags == FENCE_REQUEST and n == 8 and fields[1][:4] == b"VVrt", (flags, fields)
                self.probes.append(time.monotonic())
                time.sleep(self.delay)
                try:
                    self.sock.sendall(fence(0, fields[1]))
                except OSError:
                    pass  # the script is done with the connection
                return None
        else:
            raise AssertionError(f"unknown client message {t}")
        self.messages.append((t, fields))
        return t, fields

    def wait_request(self):
        while True:
            t, fields = self.message()
            if t == 3:
                return fields

    def handshake(self, version=b"RFB 003.008\n", password=None, w=200, h=150, name=b"fake", types=None,
                  reason=b"bad password"):
        self.send(version)
        reply = self.recv(12)
        minor = int(version[8:11])
        major = int(version[4:7])
        want = 8 if major > 3 or minor >= 8 else 7 if minor == 7 else 3
        assert reply == b"RFB 003.00%d\n" % want, reply
        sec = 2 if password is not None else 1
        if want == 3:
            self.send(struct.pack(">I", sec))
        else:
            offered = types or [sec]
            self.send(bytes((len(offered), *offered)))
            sec = self.recv(1)[0]
        if sec == 2:
            challenge = bytes(self.rnd.randrange(256) for _ in range(16))
            self.send(challenge)
            ok = self.recv(16) == vnc_response(password, challenge)
            self.send(struct.pack(">I", 0 if ok else 1))
            if not ok:
                if want == 8:
                    self.send(struct.pack(">I", len(reason)) + reason)
                return False
        elif want == 8:
            self.send(struct.pack(">I", 0))
        self.shared = self.recv(1)[0]
        fmt = struct.pack(">BBBBHHHBBB3x", 16, 16, 1, 1, 31, 63, 31, 11, 5, 0)
        self.send(struct.pack(">HH", w, h) + fmt + struct.pack(">I", len(name)) + name)
        t, fields = self.message()
        assert t == 0 and fields == bytes((32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0, 0, 0, 0)), fields
        t, self.encodings = self.message()
        assert t == 2
        assert self.wait_request() == (0, 0, 0, w, h)
        return True


class Server:
    """Listens on a free port and runs script(peer) for one connection in a thread."""

    def __init__(self, script, chunked=False):
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen(1)
        self.listener.settimeout(20)
        self.port = self.listener.getsockname()[1]
        self.error = None
        self.peer = None

        def run():
            try:
                sock, _ = self.listener.accept()
                sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
                with sock:
                    self.peer = Peer(sock, chunked)
                    script(self.peer)
                    # Close only after the client: with its bytes unread a close would reset the
                    # connection and it could lose the last messages of the script.
                    try:
                        sock.shutdown(socket.SHUT_WR)
                        sock.settimeout(5)
                        while sock.recv(4096):
                            pass
                    except OSError:
                        pass
            except BaseException as e:  # reported by the test
                self.error = e
            finally:
                self.listener.close()

        self.thread = threading.Thread(target=run, daemon=True)
        self.thread.start()

    def join(self):
        self.thread.join(30)
        assert not self.thread.is_alive(), "server thread stuck"
