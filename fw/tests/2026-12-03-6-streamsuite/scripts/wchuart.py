#!/usr/bin/env python3
"""WCH ISP over the rp417 CDC1 bridge (UART ISP on CH32 PA9/PA10), protocol as ch32-rs/wchisp f51b1ce.

The rp417 supervisor is found by USB identity (1209:0001 "rp417 supervisor"; if0 console, if2 bridge).
Entry: 'pwr cycle' on the console, then IDENTIFY is retried until the bootloader answers.

usage: wchuart.py info | flash <file.bin> | verify <file.bin> | reset
"""
import random, sys, time
import serial
from serial.tools import list_ports

DEVICE_TYPE, CHIP_IDS = 0x28, {0x70: "CH32H417QEU6", 0x71: "CH32H417MEU6 (0x71: to verify)"}
SECTOR, CHUNK = 1024, 56


def port(ifn, serial_no=None):
    for p in list_ports.comports():
        if p.vid == 0x1209 and p.pid == 0x0001 and "rp417" in (p.product or "") \
                and (p.location or "").endswith(":1.%d" % ifn) \
                and (serial_no is None or p.serial_number == serial_no):
            return p.device
    sys.exit("rp417 supervisor interface %d not found" % ifn)


class Isp:
    def __init__(self):
        self.con = serial.Serial(port(0), 115200, timeout=0.1)
        self.br = serial.Serial(port(2), 115200, timeout=0.05)

    def raw(self, cmd, payload, timeout=1.0):
        body = bytes([cmd, len(payload) & 0xff, len(payload) >> 8]) + payload
        self.br.reset_input_buffer()
        self.br.write(b"\x57\xab" + body + bytes([sum(body) & 0xff]))
        buf, t = b"", time.time()
        while time.time() - t < timeout:
            buf += self.br.read(256)
            k = buf.find(b"\x55\xaa")
            if k >= 0 and len(buf) >= k + 6:
                n = buf[k + 4] | buf[k + 5] << 8
                if len(buf) >= k + 6 + n + 1:
                    r = buf[k + 2:k + 6 + n]
                    if (sum(r) & 0xff) != buf[k + 6 + n]:
                        raise IOError("bad checksum: " + buf.hex(" "))
                    if r[0] != cmd:
                        raise IOError("reply to 0x%02x for 0x%02x" % (r[0], cmd))
                    return r[1], r[4:]          # status, payload
        return None, buf

    def xfer(self, cmd, payload, timeout=1.0, what=""):
        st, pl = self.raw(cmd, payload, timeout)
        if st is None:
            raise IOError("%s: no answer (%s)" % (what or hex(cmd), pl.hex(" ")))
        if st not in (0x00, 0x82):
            raise IOError("%s: status 0x%02x %s" % (what or hex(cmd), st, pl.hex(" ")))
        return pl

    def enter(self):
        time.sleep(0.2)
        self.con.reset_input_buffer()
        self.con.write(b"pwr cycle 300\r\n")
        t = time.time()
        ident = bytes([0, 0]) + b"MCU ISP & WCH.CN"
        for _ in range(100):
            st, pl = self.raw(0xa1, ident, 0.05)
            if st is not None:
                break
        else:
            raise IOError("bootloader did not answer IDENTIFY after pwr cycle")
        self.chip_id, dtype = pl[0], pl[1]
        print("IDENTIFY after %.2f s: chip_id 0x%02x device_type 0x%02x -> %s" % (
            time.time() - t, self.chip_id, dtype, CHIP_IDS.get(self.chip_id, "UNKNOWN")))
        if dtype != DEVICE_TYPE or self.chip_id not in CHIP_IDS:
            raise IOError("not a CH32H417")
        # wchisp identifies twice (get_chip), then reads all config
        self.xfer(0xa1, ident, what="identify2")
        cfg = self.xfer(0xa7, bytes([0x1f, 0x00]), what="read_config")
        self.cfg, self.btver, self.uid = cfg[2:14], cfg[14:18], cfg[18:26]
        u = self.uid
        le = lambda i: u[i] | u[i + 1] << 8
        if (le(0) + le(2) + le(4)) & 0xffff != le(6):
            raise IOError("UID checksum failed")
        print("BTVER %x%x.%x%x  UID %s  cfg %s" % (*self.btver, u.hex("-").upper(), self.cfg.hex(" ")))
        if self.cfg[0] != 0xa5:
            raise IOError("code flash read-protected (RDPR 0x%02x); refusing to unprotect automatically" % self.cfg[0])
        if self.cfg[8:12] != b"\xff" * 4:
            raise IOError("write protection set (WRP %s)" % self.cfg[8:12].hex())

    def key(self):
        ck = sum(self.uid) & 0xff
        k = [ck] * 8
        k[7] = (k[7] + self.chip_id) & 0xff
        return bytes(k)

    def isp_key(self):
        k = self.key()
        pl = self.xfer(0xa3, bytes(0x1e), what="isp_key")
        if pl[0] != sum(k) & 0xff:
            raise IOError("isp_key checksum 0x%02x != 0x%02x" % (pl[0], sum(k) & 0xff))
        return k

    def chunks(self, cmd, data, k, timeout, what):
        addr = 0
        for i in range(0, len(data), CHUNK):
            ch = data[i:i + CHUNK]
            x = bytes(b ^ k[j % 8] for j, b in enumerate(ch))
            pl = self.xfer(cmd, addr.to_bytes(4, "little") + bytes([random.randrange(256)]) + x, timeout,
                           what="%s 0x%05x" % (what, addr))
            if pl[0] != 0:
                raise IOError("%s 0x%05x rejected (status 0x%02x)" % (what, addr, pl[0]))
            addr += len(ch)
        return addr

    def flash(self, data):
        sectors = max(len(data) // SECTOR + 1, 8)
        self.xfer(0xa4, sectors.to_bytes(4, "little"), 5.0, what="erase")
        print("erased %d sectors" % sectors)
        time.sleep(1)
        k = self.isp_key()
        n = self.chunks(0xa5, data, k, 0.5, "program")
        x = self.xfer(0xa5, n.to_bytes(4, "little") + bytes([random.randrange(256)]), 0.5, what="program end")
        if x[0] != 0:
            raise IOError("program end rejected 0x%02x" % x[0])
        print("programmed %d bytes" % n)
        time.sleep(0.5)

    def verify(self, data):
        k = self.isp_key()
        n = self.chunks(0xa6, data, k, 1.0, "verify")
        print("verify OK (%d bytes)" % n)

    def reset(self):
        try:
            self.xfer(0xa2, bytes([1]), what="isp_end")
        except IOError as e:
            print("isp_end:", e)
        print("reset")


def load(path):
    d = open(path, "rb").read()
    if len(d) % SECTOR:
        d += bytes(SECTOR - len(d) % SECTOR)
    return d


if __name__ == "__main__":
    op = sys.argv[1] if len(sys.argv) > 1 else "info"
    isp = Isp()
    isp.enter()
    if op == "flash":
        data = load(sys.argv[2])
        print("firmware %s: %d bytes (padded)" % (sys.argv[2], len(data)))
        isp.flash(data)
        isp.verify(data)
        isp.reset()
    elif op == "verify":
        isp.verify(load(sys.argv[2]))
        isp.reset()
    elif op == "reset":
        isp.reset()
