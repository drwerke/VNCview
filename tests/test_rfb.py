#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
"""Protocol tests: vvtest (the core) against fake_server.  usage: test_rfb.py BUILDDIR [group...]"""
import os
import random
import socket
import struct
import subprocess
import sys
import time
import zlib

import test_h264 as h264_suite
from fake_server import END_OF_CONTINUOUS, FENCE_REQUEST, Screen, Server, compact, fence, update

BUILD = os.path.abspath(sys.argv[1])
VVTEST = os.path.join(BUILD, "vvtest")
OK, RESOLVE, CONNECT, PROTOCOL, NO_SECURITY, AUTH, NEED_PASSWORD, CLOSED, IO, MEMORY, STOPPED = range(11)
ENV = dict(os.environ, ASAN_OPTIONS="exitcode=99:detect_leaks=1", UBSAN_OPTIONS="halt_on_error=1:exitcode=98")


def client(port, *args, host="127.0.0.1"):
    dump = os.path.join(BUILD, "fb.bin")
    if os.path.exists(dump):
        os.unlink(dump)
    r = subprocess.run([VVTEST, host, str(port), "-o", dump, *args], capture_output=True, text=True, timeout=60,
                       env=ENV)
    assert r.returncode == 0, f"vvtest exit {r.returncode}\n{r.stdout}\n{r.stderr}"
    out = {}
    for line in r.stdout.splitlines():
        key, _, value = line.partition(" ")
        out.setdefault(key, []).append(value)
    code, _, message = out["end"][0].partition(" ")
    out["code"], out["message"] = int(code), message
    if os.path.exists(dump):
        with open(dump, "rb") as f:
            out["fb"] = f.read()
    return out


def session(script, *args, chunked=False, **handshake):
    """Runs one connection; returns (client result, server)."""
    def run(peer):
        if peer.handshake(**handshake):
            script(peer)
    server = Server(run, chunked)
    result = client(server.port, *args)
    server.join()
    if server.error:
        raise AssertionError(f"server: {server.error!r}; client: {result['end']}")
    return result, server


def compare(result, screen):
    assert "bad_update" not in result, result["bad_update"]
    want = screen.dump()
    got = result["fb"]
    if got != want:
        assert got[:8] == want[:8], f"size {struct.unpack('<II', got[:8])} != {screen.w}x{screen.h}"
        bad = [i for i in range(8, len(want), 4) if got[i:i + 4] != want[i:i + 4]]
        i = (bad[0] - 8) // 4
        raise AssertionError(f"{len(bad)} pixels differ, first at {i % screen.w},{i // screen.w}")
    assert result["shadow"] == ["ok"], "update callbacks do not cover the changes"


def full_script(screen, peer, jpeg):
    s = screen

    seen = [(s.w, s.h)]  # the size the client knows

    def frame(rects, count=None, full=False):
        peer.send(update(rects, count))
        # The next incremental request goes out when the header arrives; a resize adds a full one.
        req = peer.wait_request()
        assert req == (1, 0, 0, *seen[0]), (req, seen)
        seen[0] = (s.w, s.h)
        if full:
            req = peer.wait_request()
            assert req == (0, 0, 0, s.w, s.h), (req, s.w, s.h)

    frame([s.raw(0, 0, s.w, s.h)])
    frame([s.raw(3, 5, 1, 1), s.raw(10, 10, 77, 3)])
    frame([s.copyrect(20, 30, 100, 80, 0, 0), s.copyrect(0, 0, 100, 80, 20, 30),
           s.copyrect(5, 0, 100, 50, 0, 0), s.copyrect(0, 3, 100, 50, 0, 0)])
    frame([s.rre(10, 10, 120, 100, 1500), s.rre(150, 100, 3, 3, 0)])
    peer.send(b"\x02")  # Bell
    peer.send(struct.pack(">B3xI", 3, 5) + b"caf\xe9!")
    peer.send(struct.pack(">BxHH", 1, 0, 3) + bytes(18))  # SetColourMapEntries
    frame([s.hextile(0, 0, s.w, s.h)])
    frame([s.hextile(7, 9, 33, 18)])
    frame([s.zlib_rect(0, 0, s.w, s.h), s.zlib_rect(50, 50, 9, 7)])
    frame([s.zlib_rect(1, 2, 180, 140)])
    frame([s.tight_fill(0, 0, s.w, s.h), s.tight_fill(4, 4, 5, 5)])
    frame([s.tight_basic(0, 0, s.w, s.h), s.tight_basic(1, 1, 3, 1), s.tight_basic(9, 1, 1, 2, explicit=True),
           s.tight_basic(2, 20, 100, 40, explicit=True, stream=1)])
    frame([s.tight_basic(0, 0, 131, 97, "palette", colours=2, stream=1),
           s.tight_basic(131, 0, 9, 4, "palette", colours=2, stream=1),  # under 12 bytes
           s.tight_basic(0, 100, 90, 45, "palette", colours=7, stream=2),
           s.tight_basic(100, 100, 90, 45, "palette", colours=256, stream=2),
           s.tight_basic(150, 0, 5, 2, "palette", colours=3)])
    frame([s.tight_basic(0, 0, 120, 90, "gradient", stream=3), s.tight_basic(150, 100, 2, 1, "gradient"),
           s.tight_basic(121, 0, 1, 70, "gradient", stream=3)])
    frame([s.tight_basic(0, 0, 50, 50, stream=1, reset=2), s.tight_basic(60, 0, 50, 50, stream=3, reset=15),
           s.tight_basic(0, 60, 50, 50, stream=1), s.tight_basic(60, 60, 50, 50, stream=0)])
    if jpeg:
        frame([s.tight_jpeg(10, 20, 60, 40), s.tight_jpeg(100, 20, 50, 50, size=20000)])
    frame([s.zrle_rect(0, 0, s.w, s.h)])
    frame([s.zrle_rect(3, 3, 190, 140), s.zrle_rect(0, 0, 1, 1)])
    frame([s.raw(0, 0, 20, 20), s.last_rect()], count=0xffff)

    frame([s.desktop_size(2100, 90)], full=True)
    frame([s.raw(0, 0, 2100, 40), s.zlib_rect(0, 40, 2100, 30), s.tight_basic(0, 0, 2048, 3),
           s.tight_basic(52, 3, 2048, 3, "gradient"), s.tight_basic(0, 70, 2048, 20, "palette", colours=2),
           s.tight_fill(2000, 60, 100, 30)])
    frame([s.zrle_rect(0, 0, 2100, 90)])
    frame([s.hextile(1000, 10, 1100, 33)])
    frame([s.ext_desktop_size(2100, 90)])  # same size: nothing happens
    frame([s.ext_desktop_size(320, 240)], full=True)
    frame([s.ext_desktop_size(640, 480, reason=1, status=1)])  # refused request: ignored
    frame([s.ext_desktop_size(160, 120, reason=2), s.zrle_rect(0, 0, 160, 120)], full=True)
    peer.send(update([s.tight_basic(0, 0, 160, 60), s.hextile(0, 60, 160, 60)]))
    peer.wait_request()


def test_encodings():
    for version, password, chunked, jpeg in ((b"RFB 003.008\n", "s3cret!pw-long", False, True),
                                             (b"RFB 003.007\n", None, True, False),
                                             (b"RFB 003.003\n", "abc", False, False),
                                             (b"RFB 003.889\n", None, False, True)):
        screen = Screen(200, 150, seed=len(version) + chunked + jpeg + 2 * bool(password))
        args = (["-p", password] if password else []) + (["--jpeg"] if jpeg else [])
        result, server = session(lambda p: full_script(screen, p, jpeg), *args, chunked=chunked, version=version,
                                 password=password, name=b"fake \xe8 screen")
        assert result["code"] == CLOSED, result["end"]
        compare(result, screen)
        assert result["name"] == [b"fake \xc3\xa8 screen".hex()]
        assert result["bell"] == ["1"]
        assert result["cut"] == [b"caf\xe9!".hex()]
        assert result["resize"] == ["200 150", "2100 90", "320 240", "160 120"], result["resize"]
        base = [7, 16, 5, 6, 2, 1, 0, -223, -308, -224, -312, -313]
        assert server.peer.encodings == base + ([-26] if jpeg else []) + [-250], server.peer.encodings
        assert server.peer.shared == 1
        assert int(result["bytes"][0]) > 100000
        print(f"  {version[4:11].decode()} password={bool(password)} chunked={chunked} jpeg={jpeg}: "
              f"{result['frames'][0]} frames, {result['bytes'][0]} bytes")


def test_versions():
    for version in (b"RFB 003.004\n", b"RFB 003.006\n", b"RFB 003.005\n", b"RFB 004.001\n", b"RFB 005.000\n"):
        result, _ = session(lambda p: None, version=version)
        assert result["code"] == CLOSED, result["end"]
    result, server = session(lambda p: None, "-q", "-1", "--jpeg", "--exclusive")
    assert server.peer.shared == 0 and -26 not in server.peer.encodings
    result, server = session(lambda p: None, "-q", "9", "--jpeg", types=[16, 1, 2])
    assert -23 in server.peer.encodings
    # --no-flow: Fence/ContinuousUpdates are not offered.
    result, server = session(lambda p: None, "--no-flow")
    assert -312 not in server.peer.encodings and -313 not in server.peer.encodings
    # A password is preferred over None when both are offered.
    result, server = session(lambda p: None, "-p", "pw", types=[1, 2], password="pw")
    assert result["code"] == CLOSED, result["end"]


def test_auth():
    for version in (b"RFB 003.003\n", b"RFB 003.007\n", b"RFB 003.008\n"):
        result, _ = session(None, "-p", "wrong", version=version, password="right", reason=b"go away")
        assert result["code"] == AUTH, result["end"]
        if version == b"RFB 003.008\n":
            assert "go away" in result["message"], result["message"]

    def refuse(first, second):
        def run(peer):
            peer.send(first)
            peer.recv(12)
            peer.send(second)
        server = Server(run)
        r = client(server.port)
        server.join()
        return r

    reason = struct.pack(">I", 8) + b"too busy"
    for version, data in ((b"RFB 003.008\n", b"\0" + reason), (b"RFB 003.003\n", bytes(4) + reason)):
        r = refuse(version, data)
        assert r["code"] == NO_SECURITY and "too busy" in r["message"], r["end"]
    assert refuse(b"RFB 003.008\n", b"\x02\x10\x13")["code"] == NO_SECURITY
    assert refuse(b"RFB 003.008\n", b"\x01\x02")["code"] == NEED_PASSWORD
    assert refuse(b"RFB 003.003\n", struct.pack(">I", 2))["code"] == NEED_PASSWORD
    assert refuse(b"RFB 003.008\n", b"")["code"] == CLOSED


def test_connect():
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    assert client(port)["code"] == CONNECT
    assert client(5900, host="no-such-host.invalid")["code"] == RESOLVE

    def garbage(peer):
        peer.send(b"HTTP/1.1 400 Bad Request\r\n\r\n")
    server = Server(garbage)
    r = client(server.port)
    assert r["code"] == PROTOCOL, r["end"]


def test_input():
    def script(peer):
        peer.send(update([]))
        want = 1 if peer.view_only else 5
        got = []
        while len(got) < want:
            t, fields = peer.message()
            if t != 3 or fields[0] == 0:
                got.append((t, fields))
        peer.got = got

    for view_only in (False, True):
        def run(peer):
            peer.view_only = view_only
            script(peer)
        result, server = session(run, "--input", *(["--view-only"] if view_only else []))
        full = (3, (0, 0, 0, 200, 150))
        if view_only:
            assert server.peer.got == [full], server.peer.got
        else:
            assert server.peer.got == [(5, (17, 0, 149)), (4, (1, 0x61)), (4, (0, 0x61)), (6, b"h\xe9llo"), full], \
                server.peer.got[:]


def test_pipeline():
    """Without ContinuousUpdates the next request leaves while the current update is still arriving."""
    screen = Screen(200, 150, seed=5)

    def script(peer):
        for _ in range(3):
            data = update([screen.raw(0, 0, 200, 150)])
            peer.send(data[:4])  # the header only
            assert peer.wait_request() == (1, 0, 0, 200, 150)
            peer.send(data[4:])
        peer.send(fence(FENCE_REQUEST, b"x"))  # also answered without ContinuousUpdates
        assert peer.message() == (248, (0, b"x"))

    result, _ = session(script)
    assert result["code"] == CLOSED and result["frames"] == ["3"], result["end"]
    assert result["continuous"] == ["0"], result["continuous"]
    compare(result, screen)


def test_round_trip():
    """Our own fences: rate limited, only with updates or input, and the measured time includes a delay."""
    screen = Screen(200, 150, seed=21)

    def stream(peer, seconds, every=0.1):
        """Updates every 100 ms for a while, answering whatever the client sends."""
        end = time.monotonic() + seconds
        due = 0
        while time.monotonic() < end:
            if time.monotonic() >= due:
                peer.send(update([screen.raw(0, 0, 50, 50)]))
                due = time.monotonic() + every
            if peer.readable(max(0, due - time.monotonic())):
                peer.read_one()

    def script(peer):
        peer.delay = 0.05
        peer.send(update([screen.raw(0, 0, 200, 150)]) + END_OF_CONTINUOUS)
        # An answer we did not ask for, and one of another kind: both ignored.
        peer.send(fence(0, b"VVrt\xff\xff\xff\xff") + fence(0, b"reply"))
        stream(peer, 3.3)
        probes = len(peer.probes)
        assert 3 <= probes <= 5, probes
        assert all(b - a > 0.9 for a, b in zip(peer.probes, peer.probes[1:])), peer.probes
        # An idle screen: nothing leaves the client.
        time.sleep(0.2)
        while peer.readable(0):
            peer.read_one()
        probes = len(peer.probes)
        end = time.monotonic() + 1.8
        while time.monotonic() < end:
            if peer.readable(0.1):
                got = peer.read_one()
                assert got and got[0] != 248, got
        assert len(peer.probes) == probes, "a fence on an idle screen"

    result, server = session(script)
    assert result["code"] == CLOSED, result["end"]
    samples, last, low, avg, supported = map(int, result["rtt"][0].split())
    assert supported == 1 and samples >= 3, result["rtt"]
    for us in (last, low, avg):
        assert 40000 <= us <= 200000, result["rtt"]
    fps, kbps = map(int, result["max_rate"][0].split())
    assert 7 <= fps <= 12 and kbps > 50, result["max_rate"]
    print(f"  {samples} samples, last {last / 1000:.1f} min {low / 1000:.1f} avg {avg / 1000:.1f} ms, "
          f"{fps} frames/s, {kbps} KiB/s")

    # No Fence from the server, or not offered by us: no fences and no estimate.
    for args, hello in (((), b""), (("--no-flow",), fence(FENCE_REQUEST))):
        def quiet(peer):
            peer.send(hello + update([screen.raw(0, 0, 200, 150)]))
            stream(peer, 1.3)
            assert not peer.probes, peer.probes

        result, _ = session(quiet, *args)
        assert result["code"] == CLOSED and result["rtt"] == ["0 0 0 0 0"], (result["end"], result["rtt"])


def test_continuous():
    for chunked in (False, True):
        screen = Screen(200, 150, seed=11 + chunked)
        s = screen
        full_requests = []

        def script(peer):
            def expect(want):
                while True:
                    got = peer.message()
                    if got[0] in (4, 5, 6):  # input from the --input thread
                        continue
                    if got == (3, (0, 0, 0, 200, 150)) and want != got:
                        full_requests.append(got)  # vv_client_request_full, any time
                        continue
                    assert got == want, (got, want)
                    return

            # Request mode first, then the server announces both extensions as ivncd does.
            peer.send(update([s.raw(0, 0, 200, 150)]))
            expect((3, (1, 0, 0, 200, 150)))
            peer.send(fence(FENCE_REQUEST) + END_OF_CONTINUOUS)
            expect((248, (0, b"")))
            expect((150, (1, 0, 0, 200, 150)))
            # Updates flow without requests; fences are answered in order, known flags only.
            for i in range(8):
                payload = struct.pack(">cI", b"u", i)
                peer.send(update([s.tight_basic(i * 10, i * 5, 60, 40), s.zrle_rect(0, 100, 70, 40)])
                          + fence(FENCE_REQUEST | 1 | 2 | 4 | 0x100, payload))
            for i in range(8):
                expect((248, (7, struct.pack(">cI", b"u", i))))
            peer.send(END_OF_CONTINUOUS + fence(0, b"reply") + fence(FENCE_REQUEST | 1, bytes(range(64))))
            expect((248, (1, bytes(range(64)))))
            # A resize moves the area and asks for everything once.
            peer.send(update([s.desktop_size(320, 240)]))
            expect((150, (1, 0, 0, 320, 240)))
            expect((3, (0, 0, 0, 320, 240)))
            peer.send(update([s.zrle_rect(0, 0, 320, 240)]))
            peer.send(update([s.ext_desktop_size(160, 120)]))
            expect((150, (1, 0, 0, 160, 120)))
            expect((3, (0, 0, 0, 160, 120)))
            peer.send(update([s.hextile(0, 0, 160, 120)]) + fence(FENCE_REQUEST, b"end"))
            expect((248, (0, b"end")))  # no incremental request before it

        result, server = session(script, "--input", chunked=chunked)
        assert result["code"] == CLOSED, result["end"]
        compare(result, screen)
        assert len(full_requests) == 1, full_requests  # the one of the --input thread
        assert result["continuous"] == ["1"] and result["fences"] == ["11"], (result["continuous"], result["fences"])


def test_stop():
    def silent_after(data):
        def run(peer):
            peer.send(data)
            try:
                while peer.sock.recv(4096):
                    pass
            except OSError:
                pass
        return run

    def idle(peer):
        try:
            while peer.sock.recv(4096):
                pass
        except OSError:
            pass

    # during the main loop, the handshake, and in the middle of a rectangle
    half = update([Screen.rect(0, 0, 100, 100, 0, bytes(1000))])
    for script in (idle, lambda p: (p.send(half), idle(p))):
        result, _ = session(script, "--stop-after", "300")
        assert result["code"] == STOPPED and int(result["stop_ms"][0]) < 200, result
    for data in (b"", b"RFB 003.008\n"):
        server = Server(silent_after(data))
        r = client(server.port, "--stop-after", "300")
        server.join()
        assert r["code"] == STOPPED and int(r["stop_ms"][0]) < 200, r


def bad(data, code=PROTOCOL, *args, **handshake):
    def script(peer):
        try:
            peer.send(data)
            peer.sock.shutdown(socket.SHUT_WR)
            while peer.sock.recv(4096):
                pass
        except OSError:
            pass
    result, _ = session(script, *args, **handshake)
    assert result["code"] == code, f"{data[:40].hex()}: {result['end']}"
    return result


def rect(x, y, w, h, enc, body=b""):
    return update([Screen.rect(x, y, w, h, enc, body)])


def zrle(tile, w=64, h=64):
    z = zlib.compressobj()
    d = z.compress(tile) + z.flush(zlib.Z_SYNC_FLUSH)
    return rect(0, 0, w, h, 16, struct.pack(">I", len(d)) + d)


def tight(head, data, w=64, h=64):
    z = zlib.compressobj()
    d = z.compress(data) + z.flush(zlib.Z_SYNC_FLUSH)
    return rect(0, 0, w, h, 7, head + compact(len(d)) + d)


def test_malformed():
    for x, y, w, h in ((150, 0, 100, 10), (0, 149, 1, 2), (65535, 65535, 65535, 65535), (0, 0, 201, 150)):
        for enc in (0, 1, 2, 5, 6, 7, 16):
            bad(rect(x, y, w, h, enc, bytes(64)))
    bad(rect(0, 0, 10, 10, 1, struct.pack(">HH", 195, 0)))
    bad(rect(0, 0, 10, 10, 99))
    bad(b"\x55")
    bad(rect(0, 0, 10, 10, 2, struct.pack(">I", 0xffffffff) + bytes(4)))
    bad(rect(0, 0, 10, 10, 2, struct.pack(">I", 1) + bytes(8) + struct.pack(">HHHH", 5, 5, 6, 1)))
    bad(rect(0, 0, 20, 20, 5, b"\x0a" + bytes(4) + b"\x01\xf0\x10"))  # subrect outside tile
    bad(rect(0, 0, 10, 10, 6, struct.pack(">I", 0x7fffffff)))
    bad(rect(0, 0, 10, 10, 6, struct.pack(">I", 8) + b"notzlib!"))
    for n in (399, 401):  # too little and too much inflated data
        d = zlib.compress(bytes(n))[:-4]
        z = zlib.compressobj()
        d = z.compress(bytes(n)) + z.flush(zlib.Z_SYNC_FLUSH)
        bad(rect(0, 0, 10, 10, 6, struct.pack(">I", len(d)) + d))
    # ZRLE: bogus palette sizes, indexes and runs
    for sub in (17, 127, 129):
        bad(zrle(bytes((sub,)) + bytes(20000)))
    bad(zrle(b"\x03" + bytes(9) + b"\xff" * 1024))
    bad(zrle(b"\x82" + bytes(6) + b"\x05" + bytes(100)))
    bad(zrle(b"\x80" + bytes(3) + b"\xff" * 100))
    bad(zrle(b"\x01" + bytes(3) + b"junk"))
    bad(zrle(b"\x00" + bytes(10)))
    bad(rect(0, 0, 10, 10, 16, struct.pack(">I", 0xffffffff)))
    # Tight
    bad(tight(b"\x40\x01\x04" + bytes(15), bytes([9]) * 4096))  # index past the palette
    bad(tight(b"\x40\x01\x00" + bytes(3), bytes(4096)))         # one colour
    bad(tight(b"\x40\x07", bytes(4096 * 3)))                    # unknown filter
    bad(rect(0, 0, 10, 10, 7, b"\xa0"))                         # unknown compression
    bad(rect(0, 0, 10, 10, 7, b"\x00\xff\xff\xff"))             # compact length too large
    bad(rect(0, 0, 10, 10, 7, b"\x90\x05hello"))                # JPEG not asked for
    bad(rect(0, 0, 10, 10, 7, b"\x90\x05hello"), PROTOCOL, "--jpeg")
    bad(rect(0, 0, 10, 10, 7, b"\x90\xff\xff\xff"), PROTOCOL, "--jpeg")
    bad(update([Screen.rect(0, 0, 2100, 90, -223), Screen.rect(0, 0, 2049, 1, 7, b"\x00")]))
    # sizes
    bad(rect(0, 0, 5000, 10, -223), MEMORY)
    bad(rect(0, 0, 0, 10, -223), PROTOCOL)
    for code, init in ((MEMORY, {"w": 4097, "h": 100}), (PROTOCOL, {"w": 0, "h": 100}),
                       (PROTOCOL, {"name": bytes(70000)})):
        def run(peer, init=init):
            try:
                peer.handshake(**init)  # the client hangs up right after ServerInit
            except (EOFError, OSError):
                pass
        server = Server(run)
        r = client(server.port)
        server.join()
        assert r["code"] == code and not server.error, (init.keys(), r["end"], server.error)
    bad(b"", CLOSED, w=4096, h=4096)
    # clipboard: absurd length, and one that is only over the limit (truncated, stream stays in step)
    bad(struct.pack(">B3xI", 3, 0x7fffffff) + bytes(100))
    bad(struct.pack(">B3xI", 3, 0xffffffff))
    r = bad(struct.pack(">B3xI", 3, (1 << 20) + 5000) + b"x" * ((1 << 20) + 5000) + b"\x02", CLOSED)
    assert r["cut_len"] == [str(1 << 20)] and r["bell"] == ["1"], r
    # fences
    bad(fence(FENCE_REQUEST, bytes(65)))
    bad(fence(FENCE_REQUEST, b"ab", length=60), CLOSED)
    bad(fence(0, bytes(65)))  # the same in an answer
    bad(END_OF_CONTINUOUS + fence(0, b"VVrt", length=8), CLOSED)
    bad(b"\xf8\0\0", CLOSED)
    # truncated messages
    bad(b"\x00\x00\x00", CLOSED)
    bad(rect(0, 0, 100, 100, 0, bytes(100)), CLOSED)


def test_fuzz():
    """Mutated copies of a valid stream must never crash (ASan/UBSan) whatever they end with."""
    screen = Screen(200, 150, seed=99)
    s = screen
    frames = [update([s.raw(0, 0, 40, 30), s.copyrect(5, 5, 20, 20, 0, 0), s.rre(0, 0, 50, 50, 30)]),
              update([s.hextile(0, 0, 100, 60), s.zlib_rect(0, 0, 30, 30)]),
              update([s.tight_basic(0, 0, 40, 40), s.tight_basic(0, 0, 40, 40, "palette", colours=5, stream=1),
                      s.tight_basic(0, 0, 30, 30, "gradient", stream=2), s.tight_fill(1, 1, 9, 9),
                      s.tight_jpeg(0, 0, 30, 30)]),
              update([s.zrle_rect(0, 0, 200, 150)]),
              update([s.ext_desktop_size(120, 100), s.hextile(0, 0, 100, 60), s.last_rect()])]
    frames[1:1] = [fence(FENCE_REQUEST | 3, b"ping"), END_OF_CONTINUOUS]
    frames += [fence(FENCE_REQUEST, bytes(64)), fence(0), fence(0, b"VVrt" + bytes(4))]
    good = b"".join(frames)
    rnd = random.Random(12345)
    count = int(os.environ.get("VV_FUZZ", "250"))
    codes = {}
    for i in range(count):
        data = bytearray(good)
        for _ in range(rnd.randrange(1, 6)):
            at = rnd.randrange(len(data))
            kind = rnd.randrange(4)
            if kind == 0:
                data[at] ^= 1 << rnd.randrange(8)
            elif kind == 1:
                data[at:at + 2] = rnd.choice((b"\xff\xff", b"\0\0", b"\x7f\x00", b"\x00\xc9"))
            elif kind == 2:
                del data[at:at + rnd.randrange(1, 30)]
            else:
                data[at:at] = bytes(rnd.randrange(256) for _ in range(rnd.randrange(1, 9)))

        def script(peer, data=bytes(data)):
            try:
                peer.send(data)
                peer.sock.shutdown(socket.SHUT_WR)
                while peer.sock.recv(4096):
                    pass
            except OSError:
                pass
        result, _ = session(script, "--jpeg")
        codes[result["code"]] = codes.get(result["code"], 0) + 1
        assert result["code"] in (PROTOCOL, CLOSED, MEMORY), result["end"]
    print(f"  {count} mutated streams, error codes {codes}")


def test_h264():
    if subprocess.run([VVTEST, "--h264-available"]).returncode:
        print("  SKIPPED: built without FFmpeg (no host libraries, see tools/build_ffmpeg.sh)")
        return
    tests = h264_suite.Tests(BUILD, session, compare, bad,
                                             {"CLOSED": CLOSED, "PROTOCOL": PROTOCOL, "MEMORY": MEMORY})
    tests.all()


def main():
    names = sys.argv[2:] or [n[5:] for n in globals() if n.startswith("test_")]
    failed = 0
    for name in names:
        start = time.monotonic()
        try:
            globals()["test_" + name]()
            print(f"ok   {name} ({time.monotonic() - start:.1f}s)")
        except Exception as e:
            failed += 1
            print(f"FAIL {name}: {e}")
    print("protocol tests:", f"{failed} FAILED" if failed else "all passed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
