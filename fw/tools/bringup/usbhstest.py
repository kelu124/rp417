#!/usr/bin/env python3
"""E2: CH32 USB2 high-speed on J1 (USBHS PB8/PB9 -> TS3USB221 -> J1), WCH CH372Device example (fw/usbhs/build.sh,
1a86:5537). RP on the PC (J3) and J1 on the PC/hub at the same time. One board process at a time.
  all (default): RP `usbsel usb`, flash fw/usbhs/build/usbhs_ch372.bin over UART ISP, power-cycle the CH32 (RP `pwr cycle`), print the UART log, wait for
       1a86:5537, report the link speed (480 = high speed), then
         EP1 OUT -> EP1 IN (as is), EP3 OUT -> EP4 IN and EP5 OUT -> EP6 IN (bit-inverted): random data, verified,
         and the loopback rate for 512 B .. 4 KiB transfers (device ring buffer 16 x 512 B);
       then flash fw/ch32/rp417_ch32.bin back (`--keep` leaves the USBHS firmware on the CH32).
Usage: usbhstest.py [--mb N] [--keep] [--bin path]"""
import os, sys, time
sys.path.insert(0, os.path.dirname(__file__))
import usb3test as u

ROOT = u.ROOT
BIN = os.path.join(ROOT, "fw/usbhs/build/usbhs_ch372.bin")

def loop(dev, ep_out, ep_in, chunk, mb, invert=False):
    n = max(1, int(mb * 2**20) // chunk); bad = 0; t = time.time()
    for _ in range(n):
        data = os.urandom(chunk)
        dev.write(ep_out, data, 2000)
        back = b""
        while len(back) < chunk: back += bytes(dev.read(ep_in, chunk - len(back), 2000))
        exp = bytes(b ^ 0xff for b in data) if invert else data
        bad += back != exp
    dt = time.time() - t
    print(f"  {ep_out:#04x} -> {ep_in:#04x}{' inverted' if invert else ''}: {n} x {chunk} B, {bad} wrong, "
          f"{2 * n * chunk / dt / 1e6:.2f} MB/s both ways (ping-pong)", flush=True)
    return bad

def main():
    a = sys.argv[1:]
    mb = float(a[a.index("--mb") + 1]) if "--mb" in a else 2
    binf = a[a.index("--bin") + 1] if "--bin" in a else BIN
    if not os.path.exists(binf): sys.exit(f"missing {binf}: run fw/usbhs/build.sh")
    d = u.board()
    print("RP:", d.C("usbsel usb").splitlines()[-1] if d.C("usbsel usb") else "?")
    d.con.close(); d.br.close()
    print("flash:", u.wch("flash", binf))
    d = u.board(); d.br.reset_input_buffer()   # not `wchuart reset`: it holds the bridge while the banner goes out
    d.con.write(b"pwr cycle 300\r\n")
    t = time.time(); buf = b""; dev = None
    while time.time() - t < 8:
        buf += d.br.read(4096)
        if dev is None and u.sysfs_speed()[0]: dev = time.time() - t
    d.con.close(); d.br.close()
    print("UART:\n  " + "\n  ".join(buf.decode(errors="replace").replace("\r", "").strip().splitlines()[:10]))
    import usb.core, usb.util
    dev = u.find(10)
    bad = 0
    if dev is None:
        print("RESULT: NOT FOUND (no 1a86:5537): check dmesg, the J1 cable, `usbsel usb`")
    else:
        node, speed, ver = u.sysfs_speed()
        print(f"RESULT: found at {node}: speed {speed} Mb/s, bcdUSB {ver}")
        dev.set_configuration()
        eps = [e.bEndpointAddress for e in dev.get_active_configuration()[(0, 0)]]
        print("  endpoints:", " ".join(f"{e:#04x}" for e in eps))
        bad += loop(dev, 0x01, 0x81, 512, mb / 4)
        bad += loop(dev, 0x03, 0x84, 512, mb / 4, True)
        bad += loop(dev, 0x05, 0x86, 512, mb / 4, True)
        for chunk in (2048, 4096):   # device ring = 16 x 512 B: larger writes stall until read
            bad += loop(dev, 0x01, 0x81, chunk, mb)
        usb.util.dispose_resources(dev)
        print(f"data errors: {bad}")
    if "--keep" not in a:
        u.restore()

if __name__ == "__main__":
    main()
