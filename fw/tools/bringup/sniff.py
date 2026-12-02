#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): CH32 UART baud scan: power-cycle, set CDC1 baud, send ping (found the 57.6k = 12 MHz HSE symptom)
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial, sys
from serial.tools import list_ports
P=lambda i:[p.device for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.%d"%i)][0]
con=serial.Serial(P(0),115200,timeout=0.1); br=serial.Serial(P(2),115200,timeout=0.1)
for baud in [int(b) for b in sys.argv[1:]]:
    br.baudrate=9600; time.sleep(0.05)
    con.write(b"pwr off\r\n"); time.sleep(0.6); con.read(4096)
    con.write(b"pwr on\r\n"); time.sleep(0.15)
    br.baudrate=baud; br.reset_input_buffer()   # re-send line coding after ch_lines_enable reset it
    time.sleep(2.5); d=br.read(4096)
    br.write(b"ping\n"); time.sleep(0.5); d2=br.read(4096)
    print(f"{baud:8d} boot {len(d):3d}B {d[:48]!r}  ping-> {d2[:40]!r}")
