#!/usr/bin/env python3
"""E4: crystal triangle + temperature/VREFINT baseline on board #1.
  a) RP counts the CH32 HSE on MCO (CH32 PB0 -> RP GPIO34), timebase = RP XOSC Y3: HSE error vs RP.
  b) CH32 counts the RP PIO counter PCLK (exact clk_sys / 12 = 12.5 MHz, from the RP XOSC) on TIM8_ETR, timebase =
     CH32 HSE Y2: the same ratio measured the other way (closure check).
  c) CH32 counts Si5351 CLK1 (crystal Y1) through the capture switch (capsel adc): Si5351 error vs HSE.
  d) CH32 temperature sensor + VREFINT (`ts`), AVDD from VREFINT vs the RP's +3V3_CH monitor.
Board found by USB identity (1209:0001)."""
import re, sys, time, serial
from serial.tools import list_ports

def port(i): return [p.device for p in list_ports.comports() if p.vid == 0x1209 and p.pid == 1 and p.location.endswith(f":1.{i}")][0]
con = serial.Serial(port(0), 115200, timeout=0.05); br = serial.Serial(port(2), 115200, timeout=0.05)
time.sleep(0.2); con.reset_input_buffer(); br.reset_input_buffer()

def q(s, cmd, tmo=8.0):
    s.write((cmd + ("\r" if s is con else "\n")).encode())
    t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += s.read(65536)
        if re.search(rb"\n(ok|err[^\n]*|> ?)\r?\n?$", buf) and (s is br or b"Hz" in buf or b"ok" in buf or b"V" in buf): break
    return buf.decode(errors="replace").replace("\r", "")

def hz(txt): return int(re.search(r"(\d+) Hz", txt).group(1))
ppm = lambda f, nom: (f / nom - 1) * 1e6

q(br, "mco hse"); time.sleep(0.1)
a = [hz(q(con, "freq 34 1000")) for _ in range(3)]
print(f"a) HSE on MCO, RP timebase, 1 s gates: {a} Hz -> HSE vs RP XOSC {ppm(sum(a)/3, 12e6):+.2f} ppm")
print(q(con, "capsel rp").strip().splitlines()[0], q(con, "cnt run 12500000").strip().splitlines()[0])
b = [hz(q(br, "fcnt 7d0")) for _ in range(3)]
print(f"b) RP PCLK 12.5 MHz on TIM8_ETR, CH32 timebase, 2 s gates: {b} Hz -> RP XOSC vs HSE {ppm(sum(b)/3, 12.5e6):+.2f} ppm"
      f" (expected {-ppm(sum(a)/3, 12e6):+.2f})")
q(con, "cnt stop"); q(con, "capsel adc"); q(con, "si 1 25000000"); time.sleep(0.1)
c = [hz(q(br, "fcnt 7d0")) for _ in range(3)]
q(con, "si 1 off")
print(f"c) Si5351 CLK1 25 MHz, CH32 timebase: {c} Hz -> Si5351 vs HSE {ppm(sum(c)/3, 25e6):+.2f} ppm,"
      f" Si5351 vs RP XOSC {ppm(sum(c)/3, 25e6) + ppm(sum(a)/3, 12e6):+.2f} ppm")
for i in range(3):
    print("d)", q(br, "ts 100").strip().splitlines()[0]); time.sleep(1)
print("d) RP:", [l for l in q(con, "status").splitlines() if "3V3" in l or "V" in l][:3])
