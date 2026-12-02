#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): SDI: reset vs back-to-back sessions
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial
from serial.tools import list_ports
p=[p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.0")][0]
s=serial.Serial(p.device,115200,timeout=0.1); time.sleep(0.3); s.reset_input_buffer()
def cmd(c, wait=0.8):
    s.write((c+"\r\n").encode()); time.sleep(wait); out=s.read(8192).decode(errors="replace")
    return " | ".join(l.strip() for l in out.splitlines() if l.strip() and not l.startswith(">") and l.strip()!=c)
print("A: rst, wait 4 s, then 1st session:")
cmd("rst 20"); time.sleep(4); print("  ", cmd("swd rd 12 50"))
print("B: rst, two sessions back to back:")
cmd("rst 20"); print("  ", cmd("swd rd 12 50")); print("  ", cmd("swd rd 12 50"))
print("C: rst, session, rst, session:")
cmd("rst 20"); print("  ", cmd("swd rd 12 50")); cmd("rst 20"); print("  ", cmd("swd rd 12 50"))
