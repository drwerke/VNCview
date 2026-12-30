#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 VNCview contributors
# Latency simulation: a host ivncd with an animated fake 320x480 screen (IVNC_FAKE_SCREEN), reached through a
# Python proxy that delays each direction by half the round trip, measured with vvbench in each mode.
# usage: tests/latency_sim.py [ivncd] [vvbench] [rtt_ms=150] [modes=lockstep,pipeline,fence,continuous]
# Build vvbench for the host first:
#   gcc -std=gnu99 -O2 -Isrc -o tests/build/vvbench tests/vvbench.c src/*.c -lz -lpthread
import os, socket, subprocess, sys, tempfile, threading, time, signal, queue, random
HERE = os.path.dirname(os.path.abspath(__file__))
ivncd = sys.argv[1] if len(sys.argv) > 1 else os.path.expanduser("~/ivnc/build/host/ivncd")
vvbench = sys.argv[2] if len(sys.argv) > 2 else os.path.join(HERE, "build", "vvbench")
delay = float(sys.argv[3]) / 2000 if len(sys.argv) > 3 else 0.075   # argument: round trip in ms
modes = sys.argv[4].split(",") if len(sys.argv) > 4 else ["lockstep", "pipeline", "fence", "continuous"]
tmp = tempfile.mkdtemp()
scr = tmp + "/screen"
def make(i, noisy):
    out = bytearray(bytes((90, 60, 40, 255)) * (320 * 480))
    for k in range(16):
        x, y = (17 + (k % 4) * 76 + i * 9) % 260, 30 + (k // 4) * 88
        r = random.Random(k)
        for row in range(56):
            at = ((y + row) * 320 + x) * 4
            line = bytes(r.randrange(256) for _ in range(224)) if row < noisy else bytes((r.randrange(256), 90, 200, 255)) * 56
            out[at:at + 224] = line
    return bytes(out)
env = dict(os.environ, IVNC_FAKE_SCREEN=scr, ASAN_OPTIONS="detect_leaks=0", HOME=tmp)
open(tmp + "/pwt", "w").write("simpass1\n")
subprocess.run([ivncd, "passwd", "--stdin", "--passwd-file", tmp + "/pw"], input="simpass1\n", text=True, env=env, check=True, capture_output=True)
def pump(a, b, delay):
    q = queue.Queue()
    def w():
        while True:
            t, d = q.get()
            time.sleep(max(0, t - time.monotonic()))
            if not d:
                break
            try: b.sendall(d)
            except OSError: break
        try: b.shutdown(socket.SHUT_WR)
        except OSError: pass
    threading.Thread(target=w, daemon=True).start()
    while True:
        try: d = a.recv(65536)
        except OSError: d = b""
        q.put((time.monotonic() + delay, d))
        if not d: break
def run(noisy, label):
    frames = [make(i, noisy) for i in range(12)]
    def put(i):
        open(scr + ".n", "wb").write(frames[i % 12]); os.replace(scr + ".n", scr)
    put(0)
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0)); port = s.getsockname()[1]
    p = subprocess.Popen([ivncd, "-p", str(port), "--passwd-file", tmp + "/pw", "--no-status"], env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    stop = threading.Event()
    def anim():
        i = 0
        while not stop.wait(0.05):
            i += 1; put(i)
    threading.Thread(target=anim, daemon=True).start()
    time.sleep(0.5)
    try:
        for mode in modes:
            l = socket.socket(); l.bind(("127.0.0.1", 0)); l.listen(1)
            def proxy():
                c, _ = l.accept(); u = socket.create_connection(("127.0.0.1", port))
                threading.Thread(target=pump, args=(c, u, delay), daemon=True).start()
                pump(u, c, delay)
            threading.Thread(target=proxy, daemon=True).start()
            r = subprocess.run([vvbench, "127.0.0.1", str(l.getsockname()[1]), "-P", tmp + "/pwt", "-t", "8", "-m", mode], capture_output=True, text=True, timeout=60)
            print(label, mode, r.stdout.splitlines()[2], r.stderr)
            time.sleep(0.5)
    finally:
        stop.set(); p.send_signal(signal.SIGTERM); p.wait()
run(0, "small frames:")
run(56, "large frames:")
