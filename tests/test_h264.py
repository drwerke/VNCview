# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
"""H.264 (encoding 50) tests, run by test_rfb.py. The pictures expected on screen come from h264ref (libavcodec
used directly) and a conversion written here."""
import os
import random
import struct
import subprocess

from fake_server import FENCE_REQUEST, Screen, fence, update

HERE = os.path.dirname(os.path.abspath(__file__))
H264 = 50


class Stream:
    """A test stream: the Annex B data of every frame and the pixels it decodes to."""

    def __init__(self, build, name):
        path = os.path.join(HERE, "data", name)
        with open(path, "rb") as f:
            raw = f.read()
        self.w, self.h, n = struct.unpack_from("<III", raw, 4)
        at = 16
        self.data = []
        for _ in range(n):
            size = struct.unpack_from("<I", raw, at)[0]
            self.data.append(raw[at + 8:at + 8 + size])
            at += 8 + size
        yuv = os.path.join(build, name + ".yuv")
        subprocess.run([os.path.join(build, "h264ref"), path, yuv], check=True)
        with open(yuv, "rb") as f:
            self.yuv = f.read()
        w, h, self.full, count = struct.unpack_from("<IIII", self.yuv)
        assert (w, h, count) == (self.w, self.h, n)
        assert not self.full  # video range BT.601, as iVNC's encoder
        self.cache = {}

    def planes(self, i):
        w, h = self.w, self.h
        cw = (w + 1) // 2
        size = w * h + 2 * cw * ((h + 1) // 2)
        frame = self.yuv[16 + i * size:16 + (i + 1) * size]
        chroma = cw * ((h + 1) // 2)
        return frame[:w * h], frame[w * h:w * h + chroma], frame[w * h + chroma:], cw

    def pixels(self, i):
        if i not in self.cache:
            y, u, v, cw = self.planes(i)
            luma = [(c - 16) * 75 + 32 for c in range(256)]
            clamp = lambda c: 0 if c < 0 else 255 if c > 255 else c
            out = []
            for row in range(self.h):
                at = row // 2 * cw
                for col in range(self.w):
                    l, cb, cr = luma[y[row * self.w + col]], u[at + col // 2] - 128, v[at + col // 2] - 128
                    out.append(clamp((l + 102 * cr) >> 6) << 16 | clamp((l - 25 * cb - 52 * cr) >> 6) << 8 |
                               clamp((l + 129 * cb) >> 6))
            self.cache[i] = out
        return self.cache[i]

    def check_matrix(self):
        """The fixed point conversion stays close to BT.601 in floating point."""
        y, u, v, cw = self.planes(0)
        got = self.pixels(0)
        total = count = 0
        for n in range(0, self.w * self.h, 37):
            row, col = divmod(n, self.w)
            l = 1.164383 * (y[n] - 16)
            cb, cr = u[row // 2 * cw + col // 2] - 128, v[row // 2 * cw + col // 2] - 128
            want = (l + 1.596027 * cr, l - 0.391762 * cb - 0.812968 * cr, l + 2.017232 * cb)
            for shift, value in zip((16, 8, 0), want):
                total += abs(max(0, min(255, value)) - (got[n] >> shift & 255))
                count += 1
        assert total / count < 2, total / count


def rect(x, y, w, h, payload, flags=0, length=None):
    return Screen.rect(x, y, w, h, H264, struct.pack(">II", len(payload) if length is None else length, flags) + payload)


def frame(screen, stream, x, y, i, flags=None):
    """The rectangle with frame i, drawn into the model."""
    screen.put(x, y, stream.w, stream.h, stream.pixels(i))
    return rect(x, y, stream.w, stream.h, stream.data[i], (1 if i == 0 else 0) if flags is None else flags)


def step(peer, rects):
    """Sends an update; returns what the client said while handling it, without the incremental request."""
    peer.send(update(rects) + fence(FENCE_REQUEST, b"step"))
    said = []
    while True:
        t, fields = peer.message()
        if t == 248:
            assert fields == (0, b"step"), fields
            return said
        if not (t == 3 and fields[0] == 1):
            said.append((t, fields))


class Tests:
    def __init__(self, build, session, compare, bad, codes):
        self.session, self.compare, self.bad, self.codes = session, compare, bad, codes
        self.a = Stream(build, "h264_320x480.vvh4")
        self.b = Stream(build, "h264_176x144.vvh4")

    def run(self, script, *args, w=640, h=480, chunked=False):
        screen = Screen(w, h, seed=31)
        result, server = self.session(lambda p: script(p, screen), "--no-flow", "--h264", *args, chunked=chunked, w=w, h=h)
        assert result["code"] == self.codes["CLOSED"], result["end"]
        self.compare(result, screen)
        return result, server

    def playback(self):
        a, b = self.a, self.b
        a.check_matrix()

        for chunked in (False, True):
            def script(peer, s):
                assert peer.encodings[0] == H264, peer.encodings
                assert step(peer, [s.tight_fill(0, 0, 640, 480)]) == []
                for i in range(len(a.data)):
                    rects = [frame(s, a, 0, 0, i)]
                    if i < len(b.data):
                        rects.append(frame(s, b, 320, 100, i))
                    if i % 5 == 3:
                        # other encodings over the pictures, as iVNC's lossless refresh does; the next H.264
                        # frame must not be affected
                        rects += [s.tight_basic(0, 0, 320, 120), s.tight_fill(100, 200, 260, 100)]
                    assert step(peer, rects) == [], i
                # flags 2 forgets every stream; both start again
                assert step(peer, [frame(s, b, 320, 100, 0, flags=2), frame(s, a, 0, 0, 0)]) == []
                assert step(peer, [frame(s, a, 0, 0, 1), frame(s, b, 320, 100, 1)]) == []
                # an empty rectangle with a reset, then the stream again
                assert step(peer, [rect(0, 0, 320, 480, b"", flags=1), frame(s, a, 0, 0, 0, flags=0)]) == []

            result, _ = self.run(script, chunked=chunked)
            state, pictures, _ = result["h264"][0].split()
            assert state == "2" and int(pictures) == len(a.data) + len(b.data) + 5, result["h264"]

    def options(self):
        for args, size, offered in ((("--h264-max", "307200"), (640, 480), True),
                                    (("--h264-max", "307199"), (640, 480), False),
                                    (("--h264-max", "0"), (640, 480), False)):
            seen = []
            result, _ = self.session(lambda p: seen.append(p.encodings), "--h264", *args, w=size[0], h=size[1])
            assert (H264 in seen[0]) == offered, (args, seen)
        # never offered: the rectangle is not accepted
        self.bad(update([rect(0, 0, 64, 64, b"abc")]), self.codes["PROTOCOL"])
        self.bad(update([rect(0, 0, 64, 64, b"abc")]), self.codes["PROTOCOL"], "--h264", "--h264-max", "100")
        # length limit, truncation, outside the screen
        self.bad(update([rect(0, 0, 64, 64, b"", length=(4 << 20) + 1)]), self.codes["PROTOCOL"], "--h264")
        self.bad(update([rect(0, 0, 64, 64, b"", length=0xffffffff)]), self.codes["PROTOCOL"], "--h264")
        self.bad(update([rect(0, 0, 64, 64, b"abc", length=4 << 20)]), self.codes["CLOSED"], "--h264")
        self.bad(update([rect(150, 0, 64, 64, b"abc")]), self.codes["PROTOCOL"], "--h264")
        # a picture smaller than its rectangle is a decoding error, not a crash
        self.bad(update([rect(0, 0, 200, 150, self.b.data[0])]), self.codes["CLOSED"], "--h264")
        # ... and one much larger than it is refused before memory is allocated
        self.bad(update([rect(0, 0, 16, 16, self.a.data[0])]), self.codes["CLOSED"], "--h264")

    def recovery(self):
        a = self.a
        full = (3, (0, 0, 0, 640, 480))
        broken = a.data[1][:len(a.data[1]) // 3]

        def script(peer, s):
            assert step(peer, [frame(s, a, 0, 0, 0)]) == []
            assert step(peer, [rect(0, 0, 320, 480, broken)]) == [full]
            # the rest of the old stream is ignored, without more requests
            assert step(peer, [rect(0, 0, 320, 480, a.data[2]), s.tight_fill(0, 0, 100, 100)]) == []
            assert step(peer, [rect(0, 0, 320, 480, a.data[3])]) == []
            # the server starts over
            for i in range(4):
                assert step(peer, [frame(s, a, 0, 0, i)]) == [], i
            # junk in the place of a key frame
            assert step(peer, [rect(0, 0, 320, 480, b"\0\0\0\1\x67" + bytes(range(1, 200)), flags=1)]) == [full]
            assert step(peer, [frame(s, a, 0, 0, 0)]) == []

        result, _ = self.run(script)
        assert result["h264"][0].split()[:2] == ["2", "6"], result["h264"]

    def withdrawal(self):
        a = self.a
        full = (3, (0, 0, 0, 640, 480))
        junk = b"\0\0\0\1\x67" + bytes(range(1, 200))

        def check(said):
            assert len(said) == 2 and said[0][0] == 2 and H264 not in said[0][1] and said[1] == full, said

        def errors(peer, s):
            for _ in range(2):
                assert step(peer, [rect(0, 0, 320, 480, junk)]) == [full]
            check(step(peer, [rect(0, 0, 320, 480, junk)]))
            # rectangles already on their way are consumed and ignored
            assert step(peer, [rect(0, 0, 320, 480, a.data[0], flags=1), s.tight_fill(0, 0, 50, 50)]) == []

        def no_key_frame(peer, s):
            assert step(peer, [rect(0, 0, 320, 480, a.data[1])]) == [full]
            assert step(peer, [rect(0, 0, 320, 480, a.data[1])] * 89) == []
            check(step(peer, [rect(0, 0, 320, 480, a.data[1])]))

        for script in (errors, no_key_frame):
            result, _ = self.run(script)
            assert result["h264"][0].split()[:2] == ["0", "0"], result["h264"]

        # errors far apart are forgotten: 30 good pictures between them
        def forgotten(peer, s):
            for _ in range(4):
                assert step(peer, [rect(0, 0, 320, 480, junk)]) == [full]
                for i in range(len(a.data)):
                    assert step(peer, [frame(s, a, 0, 0, i)]) == []

        self.run(forgotten)

    def resize(self):
        a = self.a

        def script(peer, s):
            assert step(peer, [frame(s, a, 0, 0, 0)]) == []
            said = step(peer, [s.desktop_size(800, 600)])
            assert said[0][0] == 2 and H264 not in said[0][1] and said[1] == (3, (0, 0, 0, 800, 600)), said
            assert step(peer, [rect(0, 0, 320, 480, a.data[1]), s.tight_fill(0, 0, 800, 600)]) == []
            said = step(peer, [s.desktop_size(320, 480)])
            assert said[0][0] == 2 and said[0][1][0] == H264 and said[1] == (3, (0, 0, 0, 320, 480)), said
            assert step(peer, [frame(s, a, 0, 0, 0)]) == []
            assert step(peer, [frame(s, a, 0, 0, 1)]) == []

        self.run(script, "--h264-max", "307200")

    def fallback(self):
        """The chain with a preferred ("hardware") decoder that cannot start, or fails later."""
        a = self.a
        full = (3, (0, 0, 0, 640, 480))

        def plain(peer, s):
            for i in range(5):
                assert step(peer, [frame(s, a, 0, 0, i)]) == [], i

        for mode in ("unavailable", "nocreate"):
            result, _ = self.run(plain, "--h264-hw", mode)
            assert result["h264"][0].split()[:2] == ["2", "5"], (mode, result["h264"])
            assert result["h264_hw"] == ["1" if mode == "unavailable" else "0"], result["h264_hw"]

        # the fake hardware draws 0x00ff00 for its first three pictures, then fails
        def failing(peer, s):
            for i in range(3):
                s.fill(0, 0, 320, 480, 0x00ff00)
                assert step(peer, [rect(0, 0, 320, 480, a.data[i], flags=int(i == 0))]) == [], i
            assert step(peer, [rect(0, 0, 320, 480, a.data[3])]) == [full]
            plain(peer, s)
            # a second stream also goes to software
            assert step(peer, [frame(s, self.b, 320, 0, 0)]) == []

        result, _ = self.run(failing, "--h264-hw", "fail")
        assert result["h264"][0].split()[:2] == ["2", "9"], result["h264"]
        assert result["h264_hw"] == ["4"], result["h264_hw"]  # decode calls of the fake

    def fuzz(self):
        """Mutated H.264 data must never crash (ASan/UBSan)."""
        a, b = self.a, self.b
        rnd = random.Random(4321)
        count = int(os.environ.get("VV_FUZZ", "250")) // 2
        codes = {}
        for n in range(count):
            rects = []
            for i in range(6):
                for stream, x in ((a, 0), (b, 320)):
                    data = bytearray(stream.data[i])
                    if rnd.random() < 0.5:
                        for _ in range(rnd.randrange(1, 6)):
                            at = rnd.randrange(min(len(data), 60) if rnd.random() < 0.6 else len(data))
                            kind = rnd.randrange(4)
                            if kind == 0:
                                data[at] ^= 1 << rnd.randrange(8)
                            elif kind == 1:
                                data[at:at + 2] = rnd.choice((b"\xff\xff", b"\0\0", b"\0\0\1\x67", b"\0\0\1\x68"))
                            elif kind == 2:
                                del data[at:at + rnd.randrange(1, 400)]
                            else:
                                data[at:at] = bytes(rnd.randrange(256) for _ in range(rnd.randrange(1, 9)))
                            if not data:
                                data = bytearray(b"\0")
                    w, h = stream.w, stream.h
                    if rnd.random() < 0.05:
                        w, h = rnd.randrange(0, w + 40), rnd.randrange(0, 480)
                    rects.append(update([rect(x, 0, w, h, bytes(data), int(i == 0) if rnd.random() < 0.9 else
                                              rnd.randrange(4))]))
            stream_bytes = b"".join(rects)
            if n % 4 == 0:  # and damage the framing too
                stream_bytes = bytearray(stream_bytes)
                stream_bytes[rnd.randrange(len(stream_bytes))] ^= 1 << rnd.randrange(8)
                stream_bytes = bytes(stream_bytes)

            def script(peer, data=stream_bytes):
                try:
                    peer.send(data)
                    peer.sock.shutdown(1)
                    while peer.sock.recv(4096):
                        pass
                except OSError:
                    pass
            result, _ = self.session(script, "--h264", w=640, h=480)
            codes[result["code"]] = codes.get(result["code"], 0) + 1
            assert result["code"] in (self.codes["PROTOCOL"], self.codes["CLOSED"], self.codes["MEMORY"]), result["end"]
        print(f"  {count} mutated H.264 streams, error codes {codes}")

    def all(self):
        for name in ("playback", "options", "recovery", "withdrawal", "resize", "fallback", "fuzz"):
            try:
                getattr(self, name)()
            except Exception as e:
                raise AssertionError(f"{name}: {e!r}") from e
