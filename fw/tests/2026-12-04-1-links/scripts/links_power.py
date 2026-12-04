#!/usr/bin/env python3
"""E33 (2026-12-04): CH32 power-on / reset timing and soak, driven by the RP (`pwrt`, `rstt`, `pwrdump`).
  links_power.py [--cycles 200] [--resets 100] [--flash 5] [--out docs/bench/2026-12-04-links]
Per power cycle: rail 10/90 % and 3.0 V times, first UART byte and boot banner of the CH32 firmware (us from PWR_EN),
then `ping` and MCO = HSE (12 MHz +/- 0.1 %). Per reset: NRST release -> banner. Optional reflash cycles (wchuart.py)
each followed by a power cycle + ping. Writes power.txt, rail_on.csv, rail_off.csv and rail.png."""
import argparse
import os
import statistics
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log, kv  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("--cycles", type=int, default=200)
ap.add_argument("--resets", type=int, default=100)
ap.add_argument("--flash", type=int, default=5)
ap.add_argument("--out", default="docs/bench/2026-12-04-links")
a = ap.parse_args()
os.makedirs(a.out, exist_ok=True)
log = Log(os.path.join(a.out, "power.txt"))
b = Board()
log("# E33 power/reset timing", time.strftime("%Y-%m-%d %H:%M:%S"))


def trace(name):
    lines = b.rp("pwrdump 1", timeout=30)
    pts = [l.split() for l in lines if len(l.split()) == 2 and l.split()[0].isdigit()]
    with open(os.path.join(a.out, name), "w") as f:
        f.write("t_us,mv\n")
        for t, mv in pts:
            f.write("%s,%s\n" % (t, mv))
    return [(int(t), int(mv)) for t, mv in pts]


# one detailed on/off with traces
r = b.rp("pwrt off")[-1]
log(r)
off = trace("rail_off.csv")
time.sleep(0.3)
r = b.rp("pwrt on")[-1]
log(r)
on = trace("rail_on.csv")

stat = {k: [] for k in ("t10", "t90", "t3v0", "first", "banner")}
fails = []
for i in range(a.cycles):
    r = b.rp("pwrt on", timeout=10)
    line = next((l for l in r if l.startswith("pwrt on")), "")
    d = kv(line)
    ok = d.get("rv") == "0"
    if ok:
        for k in stat:
            stat[k].append(int(d[k]))
    p = b.rp("ch ping")
    ping = any(l == "pong" for l in p)
    if i % 10 == 0:
        b.rp("ch mco hse")
        f = b.rp("freq 34 200")
        hz = int(f[-1].split()[1]) if f and f[-1].startswith("GPIO34") else 0
        mco_ok = abs(hz - 12000000) < 12000
    else:
        hz, mco_ok = 0, True
    if not (ok and ping and mco_ok):
        fails.append((i, line, p, hz))
        log("FAIL cycle", i, line, p, hz)
log("power cycles %d fails %d" % (a.cycles, len(fails)))
for k, v in stat.items():
    if v:
        log("  %-7s us: min %d median %d max %d sd %.0f" % (k, min(v), statistics.median(v), max(v), statistics.pstdev(v)))

rs, rfails = [], 0
for i in range(a.resets):
    d = kv(b.rp("rstt")[-1])
    if d.get("rv") == "0":
        rs.append((int(d["first"]), int(d["banner"])))
    else:
        rfails += 1
    if not any(l == "pong" for l in b.rp("ch ping")):
        rfails += 1
log("resets %d fails %d" % (a.resets, rfails))
if rs:
    for j, k in enumerate(("first", "banner")):
        v = [x[j] for x in rs]
        log("  %-7s us: min %d median %d max %d sd %.0f" % (k, min(v), statistics.median(v), max(v), statistics.pstdev(v)))

if a.flash:
    b.con.close()
    b.br.close()
    ffails = 0
    for i in range(a.flash):
        t = time.time()
        p = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", "fw/ch32/rp417_ch32.bin"],
                           capture_output=True, text=True, timeout=180)
        okf = "verify OK" in p.stdout
        time.sleep(1)
        b = Board()
        b.rp("pwr cycle")
        okp = False
        for _ in range(10):
            time.sleep(0.05)
            if any(l == "pong" for l in b.rp("ch ping")):
                okp = True
                break
        b.con.close()
        b.br.close()
        log("flash %d: verify %s ping %s %.1f s" % (i, okf, okp, time.time() - t))
        ffails += not (okf and okp)
    log("flash cycles %d fails %d" % (a.flash, ffails))

try:
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(1, 2, figsize=(9, 3.2))
    ax[0].plot([t / 1000 for t, _ in on], [v / 1000 for _, v in on])
    ax[0].set_title("+3V3_CH power-on (PWR_EN at 0)")
    ax[1].plot([t / 1000 for t, _ in off], [v / 1000 for _, v in off])
    ax[1].set_title("+3V3_CH power-off")
    for x in ax:
        x.set_xlabel("ms")
        x.set_ylabel("V")
        x.grid(alpha=0.3)
    fig.tight_layout()
    fig.savefig(os.path.join(a.out, "rail.png"), dpi=120)
except ImportError:
    pass
