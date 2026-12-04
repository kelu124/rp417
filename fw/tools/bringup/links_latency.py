#!/usr/bin/env python3
"""E32 (2026-12-04): CH32 response latency, LOGIC4 (RP GPIO16 -> CH32 PD10) edge -> MARK (PB14 -> RP GPIO33).
The CH32 serves the edges in one of several modes (`lat <mode> <edges>`, fw/ch32/links.c), the RP times each edge with
a PIO loop (`lat <n> <gap_us> <limit_us>`, 2 PIO cycles = 13.3 ns per count at 150 MHz).
  links_latency.py [--n 1000] [--modes irq,poll,sleep,stop,stoplp] [--tag main] [--out docs/bench/2026-12-04-links]"""
import argparse
import os
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("--n", type=int, default=1000)
ap.add_argument("--modes", default="irq,poll,sleep,stop,stoplp")
ap.add_argument("--tag", default="main")
ap.add_argument("--out", default="docs/bench/2026-12-04-links")
a = ap.parse_args()
os.makedirs(a.out, exist_ok=True)
log = Log(os.path.join(a.out, "latency.txt"))
b = Board()
log("# E32 latency", a.tag, time.strftime("%Y-%m-%d %H:%M:%S"), b.ch("ver")[0])

GAP = {"irq": 20, "poll": 20, "sleep": 20, "stop": 3000, "stoplp": 3000}
for mode in a.modes.split(","):
    b.ch_send("lat %s %d" % (mode, 2 * a.n))
    time.sleep(0.2)
    r = b.rp("lat %d %d %d" % (a.n, GAP[mode], 2000 if "stop" not in mode else 5000), timeout=120)
    c = b.ch_wait(timeout=20)
    log("== %s (%s)" % (mode, a.tag))
    for l in r + c:
        log("  " + l)
