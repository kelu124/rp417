# CH32 ADC1 speed / step-response test with an RP PWM square wave on VSYNC (RP GPIO32 -> 33R -> CH32 PA5 = ADC_IN5).
# Needs fw/rp `sq` and fw/ch32 `adcrun` / `adcdump` (DMA). Run: python3 -I fw/tools/bringup/adcspeed.py
import re, sys, time, serial, statistics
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
    r = q(br, "adcrun " + args); m = re.search(r"-> (\d+) S/s; min (\d+) max (\d+) mean (\d+); rises (\d+)", r)
    return [int(x) for x in m.groups()] if m else None, r
def dump(n):
    v = []
    for s0 in range(0, n, 0x80):
        v += [int(x, 16) for x in re.findall(r"\b[0-9a-f]{3}\b", q(br, f"adcdump {s0:x} 80").split("\n", 1)[1])]
    return v[:n]

print("== step response at 1.714 MS/s (24 MHz, 1.5 cycles): 10 kHz square, samples around the first rising edge")
q(con, "sq vsync 10000")
for smp, fl, name in ((0, 1, "1.5 cyc"), (4, 5, "2.5 cyc"), (1, 1, "7.5 cyc"), (3, 1, "28.5 cyc")):
    st, _ = run(f"5 0 {smp} 400 0 {fl}")
    v = dump(0x400); thr = 2048
    i = next(i for i in range(1, len(v)) if v[i - 1] < thr <= v[i])
    print(f"  {name:9} {st[0]:>8} S/s  edge: " + " ".join(f"{x:4d}" for x in v[i - 3:i + 6]))
print("== swing vs square-wave frequency (1.714 MS/s)")
for hz in (10_000, 50_000, 100_000, 250_000, 500_000, 800_000):
    print("  " + q(con, f"sq vsync {hz}").strip().splitlines()[-1], end="")
    st, _ = run("5 0 0 4000 0 1")
    print(f"   min {st[1]:4} max {st[2]:4} mean {st[3]:4} rises {st[4]:5} -> {st[4] / (16384 / st[0]):9.0f} Hz seen")
q(con, "sq vsync off")
print("== noise on DC: PC0 = CH_AIN0 (10k/10k bias), 4096 samples per setting")
for smp, fl, name in ((0, 1, "1.5 cyc, buffer on"), (0, 3, "1.5 cyc, buffer off"), (7, 1, "239.5 cyc, buffer on")):
    st, _ = run(f"a 0 {smp} 1000 0 {fl}")
    v = dump(0x1000)
    print(f"  {name:22} mean {statistics.mean(v):7.1f}  sd {statistics.pstdev(v):5.2f} LSB  p-p {max(v) - min(v)}")

print("== HSADC (10-bit, PLL_CLK 192 MHz / (div+1), 5 clocks per conversion, DMA)")
def hs(args):
    r = q(br, "hsrun " + args); m = re.search(r"-> (\d+) S/s; min (\d+) max (\d+) mean (\d+)", r)
    return [int(x) for x in m.groups()] if m else None, r
for div in (9, 3, 1, 0):
    st, _ = hs(f"0 {div} 1000"); v = dump(0x1000)
    note = "  (out of spec: > 100 MHz)" if div == 0 else ""
    print(f"  PC0 div {div} ({192 / (div + 1):5.1f} MHz) {st[0]:>9} S/s  mean {statistics.mean(v):6.1f} sd {statistics.pstdev(v):6.2f} p-p {max(v) - min(v)}{note}")
q(br, "led 0"); st, _ = hs("2 1 1000"); print(f"  PC2 output high (LED off): min {st[1]} max {st[2]}")
q(br, "led 1"); st, _ = hs("2 1 1000"); print(f"  PC2 output low  (LED on):  min {st[1]} max {st[2]}")
q(br, "led hb")
for ch in (1, 3):
    st, _ = hs(f"{ch} 1 1000"); print(f"  PC{ch} (floating, J6 DNP): mean {st[3]} min {st[1]} max {st[2]}")
