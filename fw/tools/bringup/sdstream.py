#!/usr/bin/env python3
"""E5: microSD as capture storage. Non-destructive: the card in board #1 holds FAT32 from LBA 0x800, so writes go
cyclically over a 256-block window at LBA 0x400 (in the MBR-partition gap) that the CH32 saves first and restores
after (`sdstream`). Runs: read bench + 100 MB stream at 24 MHz default speed, CMD6 high-speed switch (`sdhs`), then
the same at 48 MHz. Board found by USB identity (1209:0001)."""
import re, sys, time, serial
from serial.tools import list_ports

def port(i): return [p.device for p in list_ports.comports() if p.vid == 0x1209 and p.pid == 1 and p.location.endswith(f":1.{i}")][0]
br = serial.Serial(port(2), 115200, timeout=0.05); time.sleep(0.2); br.reset_input_buffer()

def B(cmd, tmo=10.0):
    br.write((cmd + "\n").encode()); t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += br.read(65536)
        if re.search(rb"\n(ok|err[^\n]*)\r?\n", buf): break
    return buf.decode(errors="replace").replace("\r", "").strip()

total = int(sys.argv[1], 0) if len(sys.argv) > 1 else 0x32000   # 100 MiB
print(B("sdinit"))
speeds = sys.argv[2].split(",") if len(sys.argv) > 2 else ["24", "48"]
for speed in [{"24": "24 MHz default speed", "48": "48 MHz high speed"}[x] for x in speeds]:
    if speed.startswith("48"):
        print(B("sdhs"))   # firmware picks the divider for 48 MHz (D86; "sdhs 4" was 96 MHz at PLL x32)
        print(B("sdcheck 800 40"))
    print(f"## {speed}")
    for chunk in (0x10, 0x40):
        print(B(f"sdbench 800 800 {chunk:x}"))
    for chunk in (0x20, 0x40):
        print(B(f"sdstream 400 100 {chunk:x} {total:x}", 600))
