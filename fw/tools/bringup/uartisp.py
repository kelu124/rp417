#!/usr/bin/env python3
# rp417 board #1 bring-up (2026-12-02): UART ISP through CDC1: pwr cycle, IDENTIFY + READ_CONFIG (first proof of the D73 path)
# Finds the board by USB identity (1209:0001, if0 console / if2 CDC1 bridge). Kept as a record; see fw/tools/bringup/README.md.
# WCH UART ISP identify through the rp417 CDC1 bridge. Ports found by USB identity.
import time, serial, sys
from serial.tools import list_ports
def port(ifn):
    return [p for p in list_ports.comports() if p.vid==0x1209 and p.pid==1 and p.location.endswith(":1.%d"%ifn)][0]
con=serial.Serial(port(0).device,115200,timeout=0.1)
br=serial.Serial(port(2).device,115200,timeout=0.05)
print("console", port(0).device, " bridge", port(2).device)
def frame(cmd,payload):
    body=bytes([cmd,len(payload)&0xff,len(payload)>>8])+payload
    return b"\x57\xab"+body+bytes([sum(body)&0xff])
def ask(cmd,payload,tries,gap=0.05):
    f=frame(cmd,payload); buf=b""
    for i in range(tries):
        br.write(f); time.sleep(gap); buf+=br.read(256)
        k=buf.find(b"\x55\xaa")
        if k>=0 and len(buf)>=k+6:
            n=buf[k+4]|buf[k+5]<<8
            if len(buf)>=k+6+n+1: return i, buf[k:k+6+n+1]
    return None, buf
time.sleep(0.3); con.reset_input_buffer(); br.reset_input_buffer()
con.write(b"pwr cycle 300\r\n"); t0=time.time()
i,r=ask(0xa1, bytes([0,0])+b"MCU ISP & WCH.CN", 80)
if i is None: print("no ISP answer; got %d bytes: %s" % (len(r), r[:64].hex(" "))); sys.exit(1)
print("IDENTIFY answered on try %d (%.2f s after pwr cycle): %s" % (i, time.time()-t0, r.hex(" ")))
print("  device_type 0x%02x chip_id 0x%02x" % (r[7], r[6]) if len(r)>7 else "")
i,r=ask(0xa7, bytes([0x1f,0x00]), 5)
print("READ_CFG:", r.hex(" ") if r else None)
