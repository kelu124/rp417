#!/usr/bin/env python3
"""E36 (2026-12-04): RP PWM square wave (`sq vsync <hz>`, RP GPIO32 -> 33 ohm -> CH32 PA5 = ADC_IN5) as an ADC stimulus.
1 Rate and swing in every ADC mode (`adcrun` ADC1 single, `adcdual` ADC1+ADC2 fast interleaved): samples per period of
  the RP square wave (RP crystal) vs the SysTick-timed rate (CH32 crystal); min/max codes = the RP output levels.
2 Edge capture: every sample around each rising/falling edge (`adcdump`): count the samples caught mid-edge and their
  values. The RP edge takes a few ns, so a sample is mid-edge only if the sample-and-hold had not settled: the fraction
  and depth of those samples vs the sampling time (1.5 / 3.5 / 7.5 cycles at 80 MHz) measures S/H settling.
3 Dual mode: odd/even (ADC2/ADC1) level offset on the flat parts (gain/offset mismatch).
Results -> adcsq.txt."""
import os, re, statistics, sys, time
sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log  # noqa: E402
out = sys.argv[1] if len(sys.argv) > 1 else "docs/bench/2026-12-04-links"
os.makedirs(out, exist_ok=True)
log = Log(os.path.join(out, "adcsq.txt"))
b = Board()
log("# E36 ADC with the RP square wave", time.strftime("%Y-%m-%d %H:%M:%S"), b.ch("ver")[0])


def dump(n):
    v = []
    for s0 in range(0, n, 0x80):
        for l in b.ch("adcdump %x 80" % s0):
            v += [int(x, 16) for x in l.split() if re.fullmatch(r"[0-9a-f]+", x)]
    return v[:n]


def parse(line):
    m = re.search(r"-> (\d+) S/s; min (\d+) max (\d+) mean (?:adc1 )?(\d+)(?: adc2 (\d+))?; rises (\d+), samples/period x100 (\d+)", line)
    return [int(x) if x else 0 for x in m.groups()] if m else None


def edges(v):
    lo, hi = min(v), max(v)
    span = hi - lo
    t10, t90 = lo + 0.1 * span, lo + 0.9 * span
    mids, n_edges, depth = [], 0, []
    i = 1
    while i < len(v):
        a, c = v[i - 1], v[i]
        if (a < t10 and c > t10) or (a > t90 and c < t90):   # leaving a flat level
            n_edges += 1
            j = i
            while j < len(v) and t10 < v[j] < t90:
                mids.append(v[j])
                depth.append((v[j] - lo) / span)
                j += 1
            i = j + 1
            continue
        i += 1
    return n_edges, len(mids), depth, lo, hi


log(*b.rp("hv z"))
# (name, square Hz, command, samples). 97 kHz is not commensurate with the sample rates: the edge phase walks through
# the sample period, so the fraction of edges caught mid-transition estimates the transition width seen by the S/H.
N = 0x4000
cases = [
    ("ADC1 HCLK/8 239.5cyc", 5000, "adcrun 5 3 7 1000 0 1", 0x1000),
    ("ADC1 HCLK/4 1.5cyc", 97000, "adcrun 5 1 0 %x 0 1" % N, N),
    ("ADC1 USBHS/6 80MHz 1.5cyc", 97000, "adcrun 5 1 0 %x 0 d" % N, N),
    ("ADC1 USBHS/6 80MHz 3.5cyc", 97000, "adcrun 5 1 5 %x 0 d" % N, N),
    ("ADC1 USBHS/6 80MHz 5.5cyc", 97000, "adcrun 5 1 7 %x 0 d" % N, N),
    ("dual USBHS/6 80MHz 1.5cyc", 97000, "adcdual 5 1 0 %x c" % N, N),
    ("dual USBHS/6 80MHz 3.5cyc", 97000, "adcdual 5 1 5 %x c" % N, N),
]
for name, sqhz, cmd, n in cases:
    sl = b.rp("sq vsync %d" % sqhz)
    SQ = float(re.search(r"sq vsync ([\d.]+) Hz", " ".join(sl)).group(1))
    r = b.ch(cmd)
    p = parse(r[0]) if r else None
    if not p:
        log(name, "parse error", r)
        continue
    rate, mn, mx, m1, m2, rises, spp = p
    rate_sq = spp / 100 * SQ
    v = dump(n)
    ne, nm, depth, lo, hi = edges(v)
    line = ("%-28s sq %8.1f Hz SysTick %9d S/s | square %9.0f S/s (%+.3f %%) | low %4d high %4d | edges %3d mid %3d"
            % (name, SQ, rate, rate_sq, (rate_sq / rate - 1) * 100 if rate else 0, lo, hi, ne, nm))
    if depth and ne:
        line += " (%.1f %% -> ~%.0f ns)" % (100.0 * nm / ne, 1e9 / rate * nm / ne)
    if cmd.startswith("adcdual"):
        ev = [x for k, x in enumerate(v) if k % 2 == 0 and x > lo + 0.95 * (hi - lo)]
        od = [x for k, x in enumerate(v) if k % 2 == 1 and x > lo + 0.95 * (hi - lo)]
        el = [x for k, x in enumerate(v) if k % 2 == 0 and x < lo + 0.05 * (hi - lo)]
        ol = [x for k, x in enumerate(v) if k % 2 == 1 and x < lo + 0.05 * (hi - lo)]
        if ev and od and el and ol:
            line += " | ADC2-ADC1 high %+.1f low %+.1f LSB" % (statistics.mean(ev) - statistics.mean(od),
                                                               statistics.mean(el) - statistics.mean(ol))
    log(line)
log(*b.rp("sq vsync off"))
log(*b.rp("hv z"))
