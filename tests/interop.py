#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
"""Optional: the core against a host build of ivncd (libvncserver, fake screen).  usage: interop.py BUILDDIR"""
import os
import random
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time

IVNCD = os.environ.get("IVNCD", os.path.expanduser("~/ivnc/build/host/ivncd"))
BUILD = os.path.abspath(sys.argv[1])
W, H = 320, 480
PASSWORD = "t3st-pw!"


def screen_bytes(seed=3):
    rnd = random.Random(seed)
    out = bytearray(bytes((40, 90, 160, 255)) * (W * H))
    for _ in range(60):
        x, y = rnd.randrange(W - 40), rnd.randrange(H - 40)
        flat = bytes((rnd.randrange(256), rnd.randrange(256), rnd.randrange(256), 255))
        noisy = rnd.random() < 0.5
        for row in range(rnd.randrange(1, 40)):
            at = ((y + row) * W + x) * 4
            out[at:at + 160] = bytes(rnd.randrange(256) for _ in range(160)) if noisy else flat * 40
    out[3::4] = b"\xff" * (W * H)
    return bytes(out)


def differing(got, source):
    wrong = sum(got[i:i + 3] != source[i:i + 3] for i in range(0, len(source), 4))
    swapped = sum(got[i:i + 3] != source[i:i + 3][::-1] for i in range(0, len(source), 4))
    return min(wrong, swapped)


def continuous(args, screen, dump, encodings):
    """ivncd offers Fence and ContinuousUpdates: a changing screen keeps arriving."""
    def put(data):
        with open(screen + ".new", "wb") as f:
            f.write(data)
        os.replace(screen + ".new", screen)

    if encodings:
        args = args + ["--encodings", encodings + ",-312,-313"]
    frames = [screen_bytes(10 + i) for i in range(4)]
    put(frames[0])
    client = subprocess.Popen(args[:args.index("--stop-after") + 1] + ["3500"] + args[args.index("--stop-after") + 2:],
                              stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    for i in range(20):
        time.sleep(0.1)
        put(frames[i % len(frames)])
    stdout, stderr = client.communicate(timeout=30)
    assert client.returncode == 0, stderr
    out = dict(line.split(" ", 1) for line in stdout.splitlines())
    assert out["end"].startswith("10 "), out["end"]
    assert out["continuous"] == "1" and int(out["fences"]) >= 5, stdout
    assert int(out["frames"]) >= 8, stdout
    samples, last, _, _, supported = map(int, out["rtt"].split())
    assert supported == 1 and samples >= 2 and 0 < last < 500000, out["rtt"]  # ivncd answered our fences
    with open(dump, "rb") as f:
        data = f.read()
    assert differing(data[8:], frames[19 % len(frames)]) == 0, "the last screen did not arrive"
    return out


def main():
    if not os.access(IVNCD, os.X_OK):
        print(f"interop: skipped, {IVNCD} not found")
        return 0
    with tempfile.TemporaryDirectory() as tmp:
        passwd = os.path.join(tmp, "passwd")
        screen = os.path.join(tmp, "screen")
        env = dict(os.environ, HOME=tmp, IVNC_FAKE_SCREEN=screen, IVNC_FAKE_LOG=os.path.join(tmp, "events"),
                   ASAN_OPTIONS="exitcode=99:detect_leaks=0")
        subprocess.run([IVNCD, "passwd", "--stdin", "--passwd-file", passwd], input=PASSWORD + "\n", text=True,
                       check=True, env=env, capture_output=True)
        source = screen_bytes()
        with open(screen, "wb") as f:
            f.write(source)
        with socket.socket() as s:
            s.bind(("127.0.0.1", 0))
            port = s.getsockname()[1]
        log = open(os.path.join(tmp, "log"), "w+")
        server = subprocess.Popen([IVNCD, "-p", str(port), "--passwd-file", passwd, "--no-status"], env=env,
                                  stdin=subprocess.DEVNULL, stdout=log, stderr=log)
        try:
            end = time.monotonic() + 5
            while True:
                log.seek(0)
                if "ivncd 0." in log.read():
                    break
                assert server.poll() is None and time.monotonic() < end, "ivncd did not start"
                time.sleep(0.05)
            failed = 0
            # (name, SetEncodings list; None = the client's own, which negotiates Tight)
            for name, encodings in (("Tight", None), ("ZRLE", "16"), ("Hextile", "5"), ("Zlib", "6"),
                                    ("Raw", "0")):
                dump = os.path.join(tmp, "fb")
                args = [os.path.join(BUILD, "vvtest"), "127.0.0.1", str(port), "-p", PASSWORD, "-o", dump,
                        "--stop-after", "1500"]
                if encodings:
                    args += ["--encodings", encodings]
                r = subprocess.run(args, capture_output=True, text=True, timeout=30)
                out = dict(line.split(" ", 1) for line in r.stdout.splitlines())
                try:
                    assert r.returncode == 0, r.stderr
                    assert out["end"].startswith("10 "), out["end"]
                    assert out["resize"] == f"{W} {H}" and int(out["frames"]) >= 1, r.stdout
                    with open(dump, "rb") as f:
                        data = f.read()
                    assert struct.unpack("<II", data[:8]) == (W, H)
                    wrong = differing(data[8:], source)
                    assert wrong == 0, f"{wrong} pixels differ"
                    print(f"ok   interop {name}: {out['frames']} frames, {out['bytes']} bytes, pixels exact")
                except (AssertionError, KeyError) as e:
                    failed += 1
                    print(f"FAIL interop {name}: {e!r}\n{r.stdout}{r.stderr}")
                time.sleep(0.3)
            for name, encodings in (("Tight", None), ("ZRLE", "16")):
                dump = os.path.join(tmp, "fb")
                args = [os.path.join(BUILD, "vvtest"), "127.0.0.1", str(port), "-p", PASSWORD, "-o", dump,
                        "--stop-after", "1500"]
                try:
                    out = continuous(args, screen, dump, encodings)
                    print(f"ok   interop continuous {name}: {out['frames']} frames, {out['fences']} fences, "
                          f"pixels exact, round trip {int(out['rtt'].split()[1]) / 1000:.1f} ms")
                except (AssertionError, KeyError) as e:
                    failed += 1
                    print(f"FAIL interop continuous {name}: {e!r}")
                time.sleep(0.3)
            return 1 if failed else 0
        finally:
            server.send_signal(signal.SIGTERM)
            server.wait(10)


if __name__ == "__main__":
    sys.exit(main())
