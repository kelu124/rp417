# Board #1 feature tests (2026-12-02): Si5351 CLK1 frequency on CH32 TIM8_ETR, capture-path wiring through the
# 2:1 switches (RP counter bus -> CH32 DVP pins), CH32 ADC1 on the CH_AINx pins. Needs fw/rp with `cnt` and
# fw/ch32 with `fcnt` / `cap` / `capstat` / `adc`. Run: python3 -I fw/tools/bringup/features.py
import re, sys, time, serial
from serial.tools import list_ports
port = [p.device for p in list_ports.comports() if p.vid == 0x1209 and p.pid == 1 and p.location.endswith(":1.0")][0]
con = serial.Serial(port, 115200, timeout=0.05)
time.sleep(0.2); con.reset_input_buffer()
def q(cmd, tmo=3.0):
    con.write((cmd + "\r").encode()); t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += con.read(4096)
        if re.search(rb"\n(ok|err[^\n]*|\?)\r?\n", buf): break
    return buf.decode(errors="replace").replace("\r", "")
fails = 0
def check(name, ok, detail):
    global fails
    fails += not ok
    print(f"{'PASS' if ok else 'FAIL'}  {name:34} {detail}")

q("pwr on"); time.sleep(0.3)
print("== T1 Si5351 CLK1 -> capture switch B1 -> CH32 PF2 (TIM8_ETR, /8 prescaler, 100 ms gate)")
q("capsel adc")
for hz in (1_000_000, 10_000_000, 25_000_000, 50_000_000, 65_000_000, 100_000_000):
    q(f"si 1 {hz}"); time.sleep(0.05)
    m = re.search(r"= (\d+) Hz", q("ch fcnt"))
    got = int(m.group(1)) if m else -1
    check(f"CLK1 {hz/1e6:g} MHz", got > 0 and abs(got - hz) <= max(200, hz * 2e-4), f"measured {got} Hz ({(got-hz)/hz*1e6:+.0f} ppm)")
q("si 1 off")
m = re.search(r"= (\d+) Hz", q("ch fcnt")); check("CLK1 off", m and int(m.group(1)) == 0, m.group(0) if m else "?")

print("== T2 RP counter bus GPIO20..30 -> switch B2 -> CH32 D0..D9 + PCLK")
q("capsel rp")
pats = [0x000, 0x7ff, 0x555, 0x2aa] + [1 << i for i in range(11)] + [0x7ff ^ (1 << i) for i in range(11)]
bad = []
for p in pats:
    q(f"cnt {p:x}")
    m = re.search(r"cap ([0-9a-f]+)", q("ch cap"))
    got = int(m.group(1), 16) if m else -1
    if got != p: bad.append(f"{p:03x}->{got:03x}")
check("26 patterns (walking 1/0)", not bad, "all match" if not bad else " ".join(bad))
q("cnt z")
print(q("ch capstat").strip().splitlines()[1:2], "(RP released, switch on B2)")
q("capsel adc")
print(q("ch capstat").strip().splitlines()[1:2], "(switch on B1 = ADC10065 side, U10 not fitted -> floating/pulled)")

print("== T3 CH32 ADC1 (12-bit, AVDD 3.3 V)")
for ch, name, lo, hi in ((10, "PC0 CH_AIN0 (10k/10k bias)", 1500, 1800), (11, "PC1 CH_AIN1 (info: floats, J6 DNP)", 0, 3300), (13, "PC3 CH_AIN3 (info: floats, J6 DNP)", 0, 3300)):
    r = q(f"ch adc {ch:x}")
    m = re.search(r"avg (\d+) min (\d+) max (\d+).*= (\d+) mV", r)
    mv = int(m.group(4)) if m else -1
    check(f"ADC ch{ch} {name}", lo <= mv <= hi, m.group(0) if m else r.strip()[-60:])
print(f"== {fails} failure(s)")
sys.exit(1 if fails else 0)
