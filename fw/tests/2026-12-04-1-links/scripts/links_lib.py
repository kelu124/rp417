#!/usr/bin/env python3
"""rp417 E29–E36 (2026-12-04): shared host helper. Finds board #1 by USB identity (1209:0001, if0 console, if2 CDC1
bridge to the CH32 USART1), never by /dev/ttyACMx. RP console commands with rp(), CH32 commands straight over CDC1
with ch() (no 1 s bridge window, full multi-line replies)."""
import re
import sys
import time

import serial
from serial.tools import list_ports


def port(intf, serial_no=None):
    for p in list_ports.comports():
        if p.vid == 0x1209 and p.pid == 0x0001 and p.location and p.location.endswith(":1.%d" % intf):
            if serial_no is None or p.serial_number == serial_no:
                return p.device
    raise SystemExit("rp417 board not found (1209:0001 if%d)" % intf)


class Board:
    def __init__(self, ch_baud=115200):
        self.con = serial.Serial(port(0), 115200, timeout=0.05)
        self.br = serial.Serial(port(2), ch_baud, timeout=0.05)
        time.sleep(0.2)
        self.con.reset_input_buffer()
        self.br.reset_input_buffer()

    def rp(self, cmd, timeout=10.0):
        """Send an RP console command, return its output lines (without echo and prompt)."""
        self.con.reset_input_buffer()
        self.con.write((cmd + "\r").encode())
        buf, t = b"", time.time()
        while time.time() - t < timeout:
            buf += self.con.read(65536)
            if buf.endswith(b"> ") or b"\n> " in buf:
                break
        txt = buf.decode(errors="replace").replace("\r", "")
        lines = [l for l in txt.split("\n") if l.strip() and l.strip() != ">" and l.strip() != cmd]
        return [l[2:] if l.startswith("> ") else l for l in lines]

    def ch_send(self, cmd):
        self.br.reset_input_buffer()
        self.br.write((cmd + "\n").encode())

    def ch_wait(self, timeout=10.0):
        buf, t = b"", time.time()
        while time.time() - t < timeout:
            buf += self.br.read(65536)
            txt = buf.decode(errors="replace").replace("\r", "")
            lines = txt.split("\n")
            if any(l == "ok" or l.startswith("err") for l in lines):
                return [l for l in lines if l and l != "ok" and not l.startswith("#")]
        return ["timeout: " + buf.decode(errors="replace")]

    def ch(self, cmd, timeout=10.0):
        self.ch_send(cmd)
        return self.ch_wait(timeout)


def kv(line):
    """Every 'name value' pair whose value is a number: 'pwrt on rv 0 t10 1881' -> {'rv': '0', 't10': '1881'}."""
    return dict(re.findall(r"([A-Za-z_][\w]*) (-?(?:0x)?[0-9a-fA-F.]+)\b", line))


def num(s):
    try:
        return int(s, 0) if re.fullmatch(r"-?(0x)?[0-9a-fA-F]+", s) and not re.fullmatch(r"-?\d+\.\d+", s) else float(s)
    except ValueError:
        return float(s)


class Log:
    """Print and append to a results file."""
    def __init__(self, path):
        self.f = open(path, "a")

    def __call__(self, *a):
        s = " ".join(str(x) for x in a)
        print(s)
        self.f.write(s + "\n")
        self.f.flush()


if __name__ == "__main__":
    b = Board()
    for c in sys.argv[1:]:
        if c.startswith("rp:"):
            print("\n".join(b.rp(c[3:])))
        else:
            print("\n".join(b.ch(c)))
