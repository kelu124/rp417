#!/usr/bin/env python3
"""E35 (2026-12-04): V5F at 480 MHz from the 12 MHz HSE (PLL x40, HPRE 1), core LDO at the rated setting (LDO_VDDK = 3,
out of the DS 400 MHz limit) and in the performance setting (LDO_VDDK = 5, DS V1.9: V5F <= 500 MHz). For each binary:
flash (wchuart), power-on timing (`pwrt on`), `ver` (sys_cfgr0 bits 6:4 = LDO_VDDK), `v5f start` + `v5f stat` (mcycle over
a SysTick gate), then a load soak: V5F and V3F benchmark loops back to back for --minutes, die temperature (`ts`) and the
benchmark checksums logged every pass (a wrong checksum = a computing error).
  links_perf.py <bin> [<bin> ...] [--minutes 5]  -> perf.txt"""
import argparse, os, re, subprocess, sys, time
sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log  # noqa: E402

ap = argparse.ArgumentParser()
ap.add_argument("bins", nargs="+")
ap.add_argument("--minutes", type=float, default=5)
ap.add_argument("--out", default="docs/bench/2026-12-04-links")
a = ap.parse_args()
log = Log(os.path.join(a.out, "perf.txt"))
log("# E35 V5F 480 MHz soak", time.strftime("%Y-%m-%d %H:%M:%S"))
for binf in a.bins:
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True,
                       timeout=200)
    log("#### %s: flash %s" % (os.path.basename(binf), "verify OK" in r.stdout))
    time.sleep(1)
    b = Board()
    log(*b.rp("pwrt on"))
    ver = b.ch("ver")
    log(*ver)
    log(*b.ch("v5f start"))
    time.sleep(0.2)
    log(*b.ch("v5f stat"))
    ref, t0, temps, bad, passes = None, time.time(), [], 0, 0
    while time.time() - t0 < a.minutes * 60:
        v5 = " ".join(b.ch("v5f bench alu 20000", timeout=20))
        v3 = " ".join(b.ch("v5f bench ram 20000", timeout=20))
        res = tuple(re.findall(r"result ([0-9a-f]+)", v5 + " " + v3))
        if ref is None:
            ref = res
            log("  first pass:", v5, "|", v3)
        if res != ref or len(res) < 2:
            bad += 1
            log("  MISMATCH", v5, "|", v3)
        m = re.search(r"T = ([\d.]+) C", " ".join(b.ch("ts")))
        if m:
            temps.append((time.time() - t0, float(m.group(1))))
        passes += 1
    log("  soak %.1f min: %d passes, %d checksum mismatches; die T start %.1f C max %.1f C end %.1f C" % (
        a.minutes, passes, bad, temps[0][1], max(t for _, t in temps), temps[-1][1]))
    log(*b.ch("v5f stat"))
    b.con.close()
    b.br.close()
