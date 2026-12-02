#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): SDI: probe timing vs USB_SEL mux release
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import sys, time, serial
from serial.tools import list_ports
p=[p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.0")][0]
s=serial.Serial(p.device,115200,timeout=0.1); time.sleep(0.3); s.reset_input_buffer()
def cmd(c, wait=0.6):
    s.write((c+"\r\n").encode()); time.sleep(wait); out=s.read(8192).decode(errors="replace")
    return " | ".join(l.strip() for l in out.splitlines() if l.strip() and not l.startswith(">") and l.strip()!=c)
print(time.strftime("%T"), "cycle:", cmd("pwr cycle 500", 1.2))
for i in range(6): print(f"t+{i*0.7:.1f}s fast probe:", cmd("swd", 0.7))
print("sleep 5 s (mux released to J1)"); time.sleep(5)
print("status:", cmd("status"))
for i in range(3): print("after release probe:", cmd("swd", 0.7))
print("cycle:", cmd("pwr cycle 500", 1.2))
print("probe after cycle:", cmd("swd"))
