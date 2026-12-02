#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): send CH32 commands on CDC1 at 57600 and RP console commands (MCO source survey hsi/hse/pll2)
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial, sys
from serial.tools import list_ports
P=lambda i:[p.device for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.%d"%i)][0]
br=serial.Serial(P(2),9600,timeout=0.1); time.sleep(0.05); br.baudrate=57600; time.sleep(0.1); br.reset_input_buffer()
con=serial.Serial(P(0),115200,timeout=0.1)
def ch(c):
    br.write((c+"\n").encode()); time.sleep(0.4); return br.read(4096).decode(errors="replace").replace("\r\n"," | ")
def rp(c, w=0.6):
    con.write((c+"\r\n").encode()); time.sleep(w); return con.read(4096).decode(errors="replace").split("\n")[1].strip()
for c in sys.argv[1:]:
    if c.startswith("rp:"): print("RP ", c[3:], "->", rp(c[3:]))
    else: print("CH ", c, "->", ch(c))
