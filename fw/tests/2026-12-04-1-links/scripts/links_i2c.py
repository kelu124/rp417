#!/usr/bin/env python3
"""E31 (2026-12-04): RP I2C1 master (GPIO2/3) -> CH32 I2C2 slave 0x42 (PB10/PB11, interrupt-driven, 256-byte register
file, fw/ch32/links.c `i2cs`). Each chunk: write [0, 64 bytes of xorshift pattern], then write [0] + read 64 bytes and
compare (RP `i2ct <khz> <n> <seed> [stop]`). Read after a repeated start (default) or after a STOP (`stop`).
4.7 k pull-ups on +3V3_CH.
1 speed sweep 100 kHz .. 4 MHz requested, STOP before the read;
2 soak at 1 MHz: repeated start vs STOP, slave ISR variant 0 (STAR2 read on every event) and 1 (only on ADDR).
Results -> i2c.txt."""
import os, re, sys, time
sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log  # noqa: E402
out = sys.argv[1] if len(sys.argv) > 1 else "docs/bench/2026-12-04-links"
os.makedirs(out, exist_ok=True)
log = Log(os.path.join(out, "i2c.txt"))
b = Board()
SOAK = int(os.environ.get("RP417_I2C_SOAK", "10"))
log("# E31 I2C", time.strftime("%Y-%m-%d %H:%M:%S"), b.ch("ver")[0])
log(*b.ch("i2cs on 0"))
log("== 1 speed sweep (STOP before read)")
for khz, n in ((100, 2048), (400, 16384), (1000, 65536), (1500, 65536), (2000, 65536), (3000, 65536), (4000, 1024)):
    for l in b.rp("i2ct %d %d %d stop" % (khz, n, khz), timeout=120):
        log("  " + l)
log("== 2 soak 1 MHz, %d x 64 KB per case" % SOAK)
for var in (0, 1):
    b.ch("i2cs off")
    b.ch("i2cs on %d" % var)
    for mode in ("rs", "stop"):
        bad = chunks = 0
        for seed in range(SOAK):
            r = b.rp("i2ct 1000 65536 %d%s" % (100 + seed, " stop" if mode == "stop" else ""), timeout=120)
            line = next((l for l in r if l.startswith("i2c 1000")), "")
            m = re.search(r" bad (\d+)", line)
            bad += int(m.group(1)) if m else 65536
            chunks += sum(1 for l in r if "badchunk" in l)
        log("  variant %d %-4s: %d bad bytes of %d (%d+ bad chunks)" % (var, mode, bad, SOAK * 65536, chunks))
    log("  " + " ".join(b.ch("i2cs stat")))
log(*b.ch("i2cs off"))
