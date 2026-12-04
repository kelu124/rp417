#!/usr/bin/env python3
"""E29 (2026-12-04): CH32 QSPI2 master (PE10..15, AF7, SIOXEN set) <-> RP PIO slave on GPIO6..11 (fw/rp/src/links.pio).
write: CH32 indirect write, quad data only (`qspiw n pre seed`), RP samples on SCK rising edges (`qspi rx`, `qspi chk`).
read:  RP drives a nibble after each SCK falling edge (`qspi tx`), CH32 indirect quad read checks it (`qspir`).
SCK = HCLK 96 MHz / (pre + 1). byp = RP input synchroniser bypass on the QSPI pins. Results -> qspi.txt."""
import os, sys, time
sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log, kv  # noqa: E402
out = sys.argv[1] if len(sys.argv) > 1 else "docs/bench/2026-12-04-links"
N = int(os.environ.get("RP417_QSPI_N", "32768"))
REPS = int(os.environ.get("RP417_QSPI_REPS", "3"))
os.makedirs(out, exist_ok=True)
log = Log(os.path.join(out, "qspi.txt"))
b = Board()
log("# E29 QSPI", time.strftime("%Y-%m-%d %H:%M:%S"), "n", N, "reps", REPS)
log("dir   pre  sck_MHz byp  bad/total   MB/s")
for pre in (11, 7, 5, 4, 3, 2, 1, 0):
    for byp in (0, 1):
        bad = tot = 0
        mbps = 0.0
        for r in range(REPS):
            seed = 1000 * pre + 10 * byp + r + 1
            b.rp("qspi rx %d %d" % (N, byp))
            w = kv(b.ch("qspiw %d %d %d" % (N, pre, seed))[0])
            c = kv(next(l for l in b.rp("qspi chk %d" % seed) if l.startswith("qspi rx")))
            bad += int(c.get("bad", N)); tot += N
            us = int(w.get("us", 0))
            mbps = N / us if us > 1 else 0
        log("write %4d %7.2f %3d  %6d/%-7d %6.2f" % (pre, 96 / (pre + 1), byp, bad, tot, mbps))
for pre in (11, 7, 5, 4, 3, 2, 1):
    for byp in (0, 1):
        for dcyc in (0,):
            bad = tot = 0
            for r in range(REPS):
                seed = 5000 + 1000 * pre + 10 * byp + r
                b.rp("qspi tx %d %d %d" % (N, seed, byp))
                c = kv(b.ch("qspir %d %d %d %d" % (N, pre, seed, dcyc))[0])
                b.rp("qspi stop")
                bad += int(c.get("bad", N)); tot += N
                us = int(c.get("us", 0))
            log("read  %4d %7.2f %3d  %6d/%-7d %6.2f" % (pre, 96 / (pre + 1), byp, bad, tot, N / us if us > 1 else 0))
# endurance at the best settings: write 48 MHz (byp 0), read 32 MHz (byp 1), 56 KB per transfer
SOAK = int(os.environ.get("RP417_QSPI_SOAK", "20"))
M = 57344
for name, pre, byp in (("write", 1, 0), ("read", 2, 1)):
    bad = 0
    for r in range(SOAK):
        seed = 90000 + r
        if name == "write":
            b.rp("qspi rx %d %d" % (M, byp))
            b.ch("qspiw %d %d %d" % (M, pre, seed))
            c = kv(next(l for l in b.rp("qspi chk %d" % seed) if l.startswith("qspi rx")))
        else:
            b.rp("qspi tx %d %d %d" % (M, seed, byp))
            c = kv(b.ch("qspir %d %d %d 0" % (M, pre, seed))[0])
            b.rp("qspi stop")
        bad += int(c.get("bad", M))
    log("soak %-5s %.0f MHz byp %d: %d bad of %d bytes" % (name, 96 / (pre + 1), byp, bad, SOAK * M))
