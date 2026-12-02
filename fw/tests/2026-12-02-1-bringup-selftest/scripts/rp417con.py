#!/usr/bin/env python3
# rp417 console helper: finds the supervisor by USB identity (VID:PID 1209:0001, product
# "rp417 supervisor", interface 0 = console, 2 = CH32 bridge), never by /dev/ttyACMx.
# usage: con.py [--if N] [--serial SN] cmd...
import serial, sys, time
from serial.tools import list_ports
args = sys.argv[1:]; ifn = "00"; sn = None
while args and args[0].startswith("--"):
    k = args.pop(0)
    if k == "--if": ifn = "%02d" % int(args.pop(0))
    elif k == "--serial": sn = args.pop(0)
def find():
    for p in list_ports.comports():
        if p.vid == 0x1209 and p.pid == 0x0001 and "rp417" in (p.product or "") \
           and (p.location or "").endswith(":1." + str(int(ifn))) and (sn is None or p.serial_number == sn):
            return p
t = time.time()
while not (p := find()):
    if time.time() - t > 15: sys.exit("rp417 supervisor (1209:0001, if %s) not found" % ifn)
    time.sleep(0.3)
print(f"# {p.device}: {p.product} SN {p.serial_number} if{ifn}")
s = serial.Serial(p.device, 115200, timeout=0.2)
time.sleep(0.3); s.reset_input_buffer()
for cmd in args:
    s.write((cmd + "\r\n").encode())
    out = b""; t = time.time(); last = t
    while time.time() - last < 1.5 and time.time() - t < 60:
        d = s.read(4096)
        if d: out += d; last = time.time()
    print(f"===== {cmd}\n" + out.decode(errors="replace"))
