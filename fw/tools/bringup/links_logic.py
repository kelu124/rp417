#!/usr/bin/env python3
"""E30 (2026-12-04): LOGIC0..7 bus at speed (RP GPIO12..19 <-> CH32 PD12 PD13 PD14 PD15 PD10 PD11 PC6 PC7, 33 ohm).
1 CH32 -> RP Gray sequence from a RAM loop (`lgray`), RP PIO samples all 8 lines at 150 MS/s (`lsamp`, `lsamp gray`):
  every step must be 0 or +1; run lengths give the CH32 step rate and jitter.
2 Skew: CH32 toggles LOGIC0..5 with one GPIOD write (`lskew n 0`), then all 8 (PD write + PC write, `lskew n 1`);
  RP counts samples that are neither all-0 nor all-1 on the mask (`lsamp skew <mask>`), 6.67 ns per sample.
3 RP -> CH32 Gray sequence from a DMA-fed PIO (`ldrv gray <hz>`), CH32 samples PD/PC input registers (`lcap`).
4 One line at speed: CH32 TIM3_CH1 PWM on PC6 (LOGIC6) counted by the RP (`lpwm <div>`, `freq 18 1000`).
Results -> logic.txt."""
import os, sys, time
sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log  # noqa: E402
out = sys.argv[1] if len(sys.argv) > 1 else "docs/bench/2026-12-04-links"
os.makedirs(out, exist_ok=True)
log = Log(os.path.join(out, "logic.txt"))
b = Board()
log("# E30 LOGIC bus", time.strftime("%Y-%m-%d %H:%M:%S"))


def cap(ch_cmd, res):
    b.rp("lsamp 65536 1")
    c = b.ch(ch_cmd)
    r = [l for l in b.rp(res) if l.startswith("lsamp")]
    log(*(c + r))


for dly in (0, 1, 5, 20):
    cap("lgray 30000 %d" % dly, "lsamp gray")
for rep in range(3):
    cap("lskew 3000 0 20", "lsamp skew 3f")
    cap("lskew 3000 1 20", "lsamp skew ff")
    cap("lskew 3000 1 20", "lsamp skew c0")
for hz in (1e6, 2e6, 3e6, 5e6, 6e6, 7.5e6, 10e6, 25e6, 75e6):
    d = b.rp("ldrv gray %d" % hz)
    c = b.ch("lcap 14336")
    b.rp("ldrv stop")
    log(*(d + c))
for div in (96, 24, 8, 4, 3, 2):
    c = b.ch("lpwm %d" % div)
    f = b.rp("freq 18 1000")
    log(c[0], "->", f[-1], "expected %.0f Hz" % (96e6 / div))
log(*b.ch("lpwm 0"))
