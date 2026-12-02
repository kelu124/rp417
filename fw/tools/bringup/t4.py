#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): SDI: 10 probes with mux releases, long reads, selftest
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial
from serial.tools import list_ports
p=[p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.0")][0]
s=serial.Serial(p.device,115200,timeout=0.1); time.sleep(0.3); s.reset_input_buffer()
def cmd(c, wait=0.8):
    s.write((c+"\r\n").encode()); time.sleep(wait); out=s.read(65536).decode(errors="replace")
    return " | ".join(l.strip() for l in out.splitlines() if l.strip() and not l.startswith(">") and l.strip()!=c and not l.strip().startswith("["))
ok=0
for i in range(10):
    r=cmd("swd"); ok+= "probe 0" in r
    if i in (3,6): time.sleep(4)   # let the mux release to J1
print("probes ok", ok, "/10 (2 after mux release)")
print(cmd("swd rd 12 30000", 3)); print(cmd("swd rd 11 2000", 1))
print(cmd("selftest", 6))
