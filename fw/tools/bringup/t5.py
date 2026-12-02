#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): SDI: power-cycle + session pattern, 4 rounds
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial
from serial.tools import list_ports
p=[p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.0")][0]
s=serial.Serial(p.device,115200,timeout=0.1); time.sleep(0.3); s.reset_input_buffer()
def cmd(c, wait=0.6):
    s.write((c+"\r\n").encode()); time.sleep(wait); out=s.read(65536).decode(errors="replace")
    return out
def rd(): 
    o=cmd("swd rd 12 20"); return "OK" if "1 distinct" in o else ("ff" if "probe" not in o else "DEAD")
for k in range(4):
    cmd("pwr cycle 1000", 1.5)
    r=[rd() for _ in range(3)]; time.sleep(4); r.append("|4s|"); r.append(rd()); r.append(rd())
    raw=[l for l in cmd("swd raw 11").splitlines() if "raw" in l][:1]
    print(k, r, raw)
