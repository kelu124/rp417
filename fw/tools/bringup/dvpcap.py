#!/usr/bin/env python3
"""E1 (D55): gapless DVP capture of the RP counter. RP PIO counter on GPIO20..29 (D0..D9) + GPIO30 (PCLK) through the
capture switch (capsel rp) -> CH32 DVP, 10-bit JPEG mode, DMA ping-pong re-pointed into one linear buffer.
Sequence per run: HSYNC = 0, VSYNC = 1 (inactive), arm `dvpcap`, then VSYNC low (frame start), then HSYNC high: the
DVP starts storing at that HSYNC rising edge, even in JPEG mode (a VSYNC edge alone only sets STR_FRM). The CH32
checks every step is +1 mod 1024. Board found by USB identity (1209:0001, :1.0 console, :1.2 CDC1)."""
import re, sys, time, serial
from serial.tools import list_ports

def port(i): return [p.device for p in list_ports.comports() if p.vid == 0x1209 and p.pid == 1 and p.location.endswith(f":1.{i}")][0]
con = serial.Serial(port(0), 115200, timeout=0.05); br = serial.Serial(port(2), 115200, timeout=0.05)
time.sleep(0.2); con.reset_input_buffer(); br.reset_input_buffer()

def q(s, cmd, tmo=3.0, send=True):
    if send: s.write((cmd + ("\r" if s is con else "\n")).encode())
    t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += s.read(65536)
        if re.search(rb"\n(ok|err[^\n]*)\r?\n", buf): break
    return buf.decode(errors="replace").replace("\r", "")
C = lambda c: q(con, c).strip()
B = lambda c, t=3.0: q(br, c, t).strip()

def run(hz, chunk, n, tmo_ms=0x7d0):
    pclk = C(f"cnt run {hz}").splitlines()[0]
    C("hv 0 1"); time.sleep(0.02); br.reset_input_buffer()
    br.write(f"dvpcap {chunk:x} {n:x} {tmo_ms:x}\n".encode()); time.sleep(0.1)
    C("hv 0 0"); C("hv 1 0")     # frame start (VSYNC falls), then line start (HSYNC rises): data from here
    r = q(br, "", tmo_ms / 1000 + 3, send=False).strip().splitlines()[0]
    C("hv 1 1")
    return pclk, r

if __name__ == "__main__":
    print(C("capsel rp").splitlines()[0]); B("dvppol 0")
    rates = [float(a) for a in sys.argv[1:]] or [1e6, 5e6, 10e6, 18.75e6, 25e6, 37.5e6, 75e6]
    for hz in rates:
        for chunk, n in [(0x400, 0x40), (0x1000, 0x10), (0x100, 0x100)]:
            pclk, r = run(hz, chunk, n)
            print(f"{pclk:28s} {r}")
    C("cnt stop"); C("hv z")

def stream(hz, chunk, ms):
    pclk = C(f"cnt run {hz}").splitlines()[0]
    C("hv 0 1"); time.sleep(0.02); br.reset_input_buffer()
    br.write(f"dvpstream {chunk:x} {ms:x}\n".encode()); time.sleep(0.1)
    C("hv 0 0"); C("hv 1 0")
    r = q(br, "", ms / 1000 + 4, send=False).strip().splitlines()[0]
    C("hv 0 1")
    return pclk, r
