#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): J2 USB ISP: power-cycle the CH32 from the RP, then IDENTIFY + READ_CONFIG over USB (pyusb, 1a86:55e0)
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
import time, serial, glob, os, usb.core
from serial.tools import list_ports
p=[p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.0")][0]
s=serial.Serial(p.device,115200,timeout=0.1); time.sleep(0.3)
while usb.core.find(idVendor=0x1a86, idProduct=0x55e0): time.sleep(0.5)
s.write(b"pwr cycle 300\r\n"); t0=time.time()
while not (d:=usb.core.find(idVendor=0x1a86, idProduct=0x55e0)):
    if time.time()-t0>10: raise SystemExit("no ISP device")
    time.sleep(0.02)
time.sleep(0.1)
d.set_configuration()
def xfer(cmd, payload):
    pkt=bytes([cmd, len(payload)&0xff, len(payload)>>8])+payload
    d.write(0x02, pkt, 1000); r=bytes(d.read(0x82, 64, 1000)); return r
r=xfer(0xa1, bytes([0,0])+b"MCU ISP & WCH.CN"); print("IDENTIFY ->", r.hex(" "))
print("  chip_id 0x%02x  device_type 0x%02x" % (r[4], r[5]))
r=xfer(0xa7, bytes([0x1f,0x00])); print("READ_CFG ->", r.hex(" "))
if len(r)>=6+12:
    body=r[6:]
    print("  option bytes:", body[:12].hex(" "))
    print("  bootloader ver:", ".".join(str(x) for x in body[14:18]) if len(body)>=18 else "?", " raw tail:", body[12:].hex(" "))
