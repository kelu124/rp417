#!/usr/bin/env python3
"""E12 (D89): dual-ADC fast alternating mode (ADC2 then ADC1 7 ADC clocks later, continuous, 32-bit DMA).
  1. rates per setting (SysTick and RP 100 kHz square wave on VSYNC -> PA5) vs 2 / T_conv
  2. sample order: every rising edge of the square wave must be monotonic in the merged stream (a swapped ADC1/ADC2
     order would zig-zag at each edge); count of edges with a reversal > 200 LSB
  3. DC: DAC1 -> PA4 (buffered, RP pins released): mean / sd of the ADC1 and ADC2 halves and of the merged stream;
     the offset between the two ADCs appears as a tone at fs/2 of amplitude |m1 - m2| / 2
Usage: adcdual.py"""
import re, statistics, sys, time
sys.argv = sys.argv[:1]
exec(open(__file__.rsplit("/", 1)[0] + "/adc5m.py").read().split('print(q(br, "ver")')[0])
def dual(args):
    r = q(br, "adcdual " + args)
    m = re.search(r"-> (\d+) S/s; min (\d+) max (\d+) mean adc1 (\d+) adc2 (\d+); rises (\d+), samples/period x100 (\d+)", r)
    if not m: raise SystemExit(f"adcdual {args}: {r}")
    return [int(x) for x in m.groups()], r.strip().splitlines()[0]

print(q(br, "ver").strip().splitlines()[0])
print("== 1. rates; RP square wave 100 kHz on PA5")
q(con, "sq vsync 100000")
for name, pre, smp, fl, fadc, cyc in [("USBHS/6", 1, 0, 8, 80e6, 1.5), ("USBHS/6", 1, 4, 0xc, 80e6, 2.5), ("USBHS/6", 1, 5, 0xc, 80e6, 3.5),
                                     ("USBHS/7", 2, 0, 8, 480e6 / 7, 1.5), ("USBHS/8", 3, 0, 8, 60e6, 1.5), ("HCLK/2", 0, 0, 0, 48e6, 1.5)]:
    st, _ = dual(f"5 {pre:x} {smp} 4000 {fl:x}")
    exp = 2 * fadc / (cyc + 12.5)
    print(f"  {name:8} f_ADC {fadc / 1e6:5.1f} MHz smp {cyc} cyc: SysTick {st[0]:>9} S/s, square wave {st[6] / 100 * 100e3:>9.0f} S/s, "
          f"expected {exp:>9.0f} ({'even 7-clock spacing' if cyc == 1.5 else f'spacing alternates 7/{cyc + 12.5 - 7:g} clocks'})")
print("== 2. sample order at the 100 kHz edges (11.43 MS/s)")
for fl in (8, 0xa):
    st, _ = dual(f"5 1 0 4000 {fl:x}"); v = dump(0x4000)
    thr = (min(v) + max(v)) / 2; edges = bad = 0; ex = None
    for i in range(4, len(v) - 4):
        if v[i - 1] < thr <= v[i]:
            edges += 1; w = v[i - 3:i + 4]
            if any(w[k + 1] < w[k] - 200 for k in range(len(w) - 1)): bad += 1
            if ex is None: ex = w
    print(f"  buffers {'off' if fl & 2 else 'on '}: {edges} rising edges, {bad} with a reversal; first edge: {ex}")
q(con, "sq vsync off")
print("== 3. DC, DAC1 buffered -> PA4, 16384 samples (ADC1 = odd, ADC2 = even indices); ref = adcrun HCLK/8, 239.5 cyc")
q(con, "hv off")
for code in (300, 2048, 3800):
    q(br, f"dac 1 {code:x} 0"); time.sleep(0.02)
    run("4 3 7 800 0 1"); ref = statistics.mean(dump(0x800))
    out = []
    for name, args in (("11.4M", "4 1 0 4000 8"), ("10.0M", "4 1 5 4000 c")):
        dual(args); v = dump(0x4000); a2, a1 = v[0::2], v[1::2]
        out.append(f"{name}: ADC1 {statistics.mean(a1) - ref:+5.1f}/{statistics.pstdev(a1):4.2f}  ADC2 {statistics.mean(a2) - ref:+5.1f}/"
                   f"{statistics.pstdev(a2):4.2f}  merged sd {statistics.pstdev(v):4.2f}, fs/2 tone {abs(statistics.mean(a1) - statistics.mean(a2)) / 2:4.1f} LSB")
    print(f"  code {code:4d} (ref {ref:7.1f}; offset/sd in LSB): " + " | ".join(out), flush=True)
q(br, "dac off"); q(con, "hv z")
