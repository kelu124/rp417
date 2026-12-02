#!/usr/bin/env python3
"""E3: CH32 DAC -> ADC loopback on PA4 (DAC1_OUT / ADC_IN4) and PA5 (DAC2_OUT / ADC_IN5). The RP HSYNC/VSYNC lines
on the same nets (33 R) are released with `hv off` (input buffer off, RP2350-E9) or `hv z` (input buffer on).
Full ramp, 16 ADC conversions per code, then least-squares line over codes 64..4031: offset, gain, INL, DNL of the
combined DAC + ADC chain (in ADC LSB). Board found by USB identity (1209:0001)."""
import re, sys, time, serial
from serial.tools import list_ports

def port(i): return [p.device for p in list_ports.comports() if p.vid == 0x1209 and p.pid == 1 and p.location.endswith(f":1.{i}")][0]
con = serial.Serial(port(0), 115200, timeout=0.05); br = serial.Serial(port(2), 115200, timeout=0.05)
time.sleep(0.2); con.reset_input_buffer(); br.reset_input_buffer()

def q(s, cmd, tmo=5.0):
    s.write((cmd + ("\r" if s is con else "\n")).encode())
    t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += s.read(65536)
        if re.search(rb"\n(ok|err[^\n]*)\r?\n", buf): break
    return buf.decode(errors="replace").replace("\r", "")

def ramp(ch, boff, smp, avg=16, settle=0x14):
    r = q(br, f"dacramp {ch} 1 {avg:x} {boff} {settle:x} {smp}", 15).strip().splitlines()[0]
    vals = []
    for s0 in range(0, 4096, 0x80):
        vals += [int(x, 16) / avg for x in q(br, f"adcdump {s0:x} 80").split()[:-1] if re.fullmatch(r"[0-9a-f]+", x)]
    q(br, "dac off")
    return r, vals

def analyse(v, lo=64, hi=4031):
    """Least-squares line over codes lo..hi; INL per code and as 128-code means (per-code values carry ~0.3 LSB of
    noise with 16 averages, so per-code DNL extremes over 4000 codes are about +-1.3 LSB from noise alone)."""
    xs = range(lo, hi + 1); n = len(xs); mx = sum(xs) / n; my = sum(v[c] for c in xs) / n
    gain = sum((c - mx) * (v[c] - my) for c in xs) / sum((c - mx) ** 2 for c in xs); off = my - gain * mx
    inl = [v[c] - (off + gain * c) for c in xs]
    blk = [sum(inl[i:i + 128]) / 128 for i in range(0, len(inl) - 127, 128)]
    dnl = [(v[c + 1] - v[c]) / gain - 1 for c in range(lo, hi)]
    return dict(offset=off, gain=gain, inl_min=min(inl), inl_max=max(inl), blk_min=min(blk), blk_max=max(blk),
                dnl_min=min(dnl), dnl_max=max(dnl), zero=v[0], full=v[4095])

if __name__ == "__main__":
    out = []
    runs = [("off", 1, 0, 5), ("off", 1, 0, 5), ("off", 2, 0, 5), ("off", 1, 1, 7), ("off", 1, 1, 7), ("off", 2, 1, 7),
            ("z", 1, 0, 5), ("z", 1, 1, 7), ("z", 2, 1, 7)]
    for pad, ch, boff, smp in runs:
        q(con, f"hv {pad}")
        r, v = ramp(ch, boff, smp)
        a = analyse(v)
        line = (f"pad {pad:3s} DAC{ch} buffer {'off' if boff else 'on '} smp {smp}: {len(v)} pts; code0 {a['zero']:.1f} "
                f"code4095 {a['full']:.1f}; offset {a['offset']:+.2f} LSB gain {a['gain']:.5f}; INL {a['inl_min']:+.2f}/"
                f"{a['inl_max']:+.2f} (128-code means {a['blk_min']:+.2f}/{a['blk_max']:+.2f}) DNL {a['dnl_min']:+.2f}/{a['dnl_max']:+.2f} LSB ({r})")
        print(line, flush=True); out.append((pad, ch, boff, v))
    q(con, "hv z")
    if len(sys.argv) > 1:
        with open(sys.argv[1], "w") as f:
            for pad, ch, boff, v in out: f.write(f"{pad} {ch} {boff} " + " ".join(f"{x:.3f}" for x in v) + "\n")
