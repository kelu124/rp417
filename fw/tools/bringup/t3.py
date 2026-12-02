#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): SDI: which reset sequence revives the link
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial
from serial.tools import list_ports
p=[p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.0")][0]
s=serial.Serial(p.device,115200,timeout=0.1); time.sleep(0.3); s.reset_input_buffer()
def cmd(c, wait=0.8):
    s.write((c+"\r\n").encode()); time.sleep(wait); out=s.read(8192).decode(errors="replace")
    return " | ".join(l.strip() for l in out.splitlines() if l.strip() and not l.startswith(">") and l.strip()!=c)
def t(name, pre):
    for c in pre: cmd(c)
    print(f"{name:40s}", cmd("swd rd 12 50"))
t("baseline", [])
t("rst 200", ["rst 200"])
t("rst hold 1s, release", ["rst hold", "", "rst release"])
t("rst hold + probe(fail) + release", ["rst hold", "swd", "rst release"])
t("again: plain", [])
t("rst hold + probe + release", ["rst hold", "swd", "rst release"])
