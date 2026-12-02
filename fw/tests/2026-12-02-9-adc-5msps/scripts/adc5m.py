#!/usr/bin/env python3
"""ADC1 at 5 MS/s (D87): ADC clock = USBHS PLL 480 MHz / 6 = 80 MHz (RM max), sample time 3.5 cycles via ADC_SMP_SEL
(AUX), T_conv = 3.5 + 12.5 = 16 cycles. Checks:
  1. rate per setting, SysTick-timed (CH32 `adcrun`, DMA) vs f_ADC / (smp + 12.5)
  2. rate a second way: samples per period of the RP's 100 kHz square wave on VSYNC -> PA5 (`sq vsync`)
  3. accuracy and noise on DC: DAC1 -> PA4 (RP lines released with `hv off`), buffered and unbuffered DAC, at three
     codes; 5 MS/s (ADC buffer on / off) against a slow reference (HCLK/8, 239.5 cycles).
Usage: adc5m.py"""
import re, statistics, sys, time, serial
from serial.tools import list_ports
def port(i): return [p.device for p in list_ports.comports() if p.vid == 0x1209 and p.pid == 1 and p.location.endswith(f":1.{i}")][0]
con = serial.Serial(port(0), 115200, timeout=0.05); br = serial.Serial(port(2), 115200, timeout=0.05)
time.sleep(0.2); con.reset_input_buffer(); br.reset_input_buffer()
def q(s, cmd, tmo=3.0):
    s.write((cmd + ("\r" if s is con else "\n")).encode()); t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += s.read(65536)
        if re.search(rb"\n(ok|err[^\n]*)\r?\n", buf): break
    return buf.decode(errors="replace").replace("\r", "")
def run(args):
    r = q(br, "adcrun " + args)
    m = re.search(r"-> (\d+) S/s; min (\d+) max (\d+) mean (\d+); rises (\d+), samples/period x100 (\d+)", r)
    if not m: raise SystemExit(f"adcrun {args}: {r}")
    return [int(x) for x in m.groups()], r.strip().splitlines()[0]
def dump(n):
    v = []
    for s0 in range(0, n, 0x80):
        v += [int(x, 16) for x in q(br, f"adcdump {s0:x} 80").split()[:-1] if re.fullmatch(r"[0-9a-f]+", x)]
    return v[:n]

print(q(br, "ver").strip().splitlines()[0])
HCLK = 96e6 if "x32" in q(br, "ver") else 48e6
SMP = {0: 1.5, 4: 2.5, 5: 3.5, 6: 4.5, 7: 5.5}
print("== 1. rate (SysTick-timed, 16384 samples by DMA, PA5)")
cases = [("HCLK/2", 0, 0, 1, HCLK / 2)]
for code in (1, 2, 3):
    for smp in (0, 4, 5, 6):
        cases.append((f"USBHS/{code + 5}", code, smp, 1 | 4 | 8, 480e6 / (code + 5)))
for name, pre, smp, fl, fadc in cases:
    st, _ = run(f"5 {pre:x} {smp} 4000 0 {fl:x}")
    exp = fadc / (SMP.get(smp, 1.5) + 12.5) if fl & 4 or smp == 0 else None
    print(f"  {name:9} f_ADC {fadc / 1e6:5.1f} MHz smp {SMP.get(smp, smp):>4} cyc: {st[0]:>8} S/s, expected {exp:>9.0f} "
          f"({(st[0] / exp - 1) * 100:+.2f} %)")
print("== 2. rate from the RP 100 kHz square wave on PA5 (samples per period x 100 kHz)")
print("  " + q(con, "sq vsync 100000").strip().splitlines()[-1])
for name, pre, smp, fl, fadc in [("USBHS/6", 1, 5, 0xd, 80e6), ("USBHS/6", 1, 0, 0xd, 80e6), ("USBHS/6", 1, 5, 0xf, 80e6)]:
    st, line = run(f"5 {pre:x} {smp} 4000 0 {fl:x}")
    spp = st[5] / 100
    print(f"  {name} smp {SMP[smp]} fl {fl:x}: {spp:.2f} samples/period -> {spp * 100e3:.0f} S/s (SysTick {st[0]}); "
          f"swing min {st[1]} max {st[2]}, rises {st[4]}")
q(con, "sq vsync off")
print("== 3. DC accuracy and noise, DAC1 -> PA4 (ADC_IN4), 2048 samples each; ref = HCLK/8, 239.5 cycles")
q(con, "hv off")
for boff in (0, 1):
    for code in (300, 2048, 3800):
        q(br, f"dac 1 {code:x} {boff}"); time.sleep(0.02)
        res = []
        for name, args in (("ref 239.5", "4 3 7 800 0 1"), ("5M buf on", "4 1 5 800 0 d"), ("5M buf off", "4 1 5 800 0 f")):
            run(args); v = dump(0x800)
            res.append((name, statistics.mean(v), statistics.pstdev(v), max(v) - min(v)))
        ref = res[0][1]
        print(f"  DAC buffer {'off' if boff else 'on '} code {code:4d}: " + "; ".join(
            f"{n} mean {m:7.1f} ({m - ref:+5.1f}) sd {s:4.2f} p-p {pp}" for n, m, s, pp in res))
q(br, "dac off"); q(con, "hv z")
