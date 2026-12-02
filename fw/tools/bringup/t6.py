#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): MCO frequency and CH32 ping over time after power-up
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial
from serial.tools import list_ports
p=[p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.0")][0]
s=serial.Serial(p.device,115200,timeout=0.1); time.sleep(0.3); s.reset_input_buffer()
def cmd(c, wait=1.0):
    s.write((c+"\r\n").encode()); time.sleep(wait); out=s.read(65536).decode(errors="replace")
    return " | ".join(l.strip() for l in out.splitlines() if l.strip() and not l.startswith(">") and l.strip()!=c)
print("cycle:", cmd("pwr cycle 300"))
t0=time.time()
for i in range(12):
    print("t+%.1fs" % (time.time()-t0), "freq:", cmd("freq 34 100", 0.4), " ping:", cmd("ch ping", 0.8))
