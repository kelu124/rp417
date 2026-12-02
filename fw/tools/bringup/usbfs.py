#!/usr/bin/env python3
"""E9 (D85): CH32 USBFS on J2 (12 Mbps) — enumeration and bulk throughput through the CDC ACM test device
(fw/ch32/usbfs_test.c). Turns the device on with the console `usbfs on`, finds it by VID:PID 1209:d035 + product
string, then: IN stream (device -> host, consecutive uint32 words verified), OUT stream (host -> device, the CH32
checks continuity), and an echo-free latency check of the control path (`usbfs stat`).
Usage: usbfs.py [seconds per direction, default 5] [OUT write size in bytes, default 4096]"""
import struct, sys, time, serial
from serial.tools import list_ports
sys.path.insert(0, __file__.rsplit("/", 1)[0])
import dvpcap as d          # opens the RP console / bridge ports (USB identity 1209:0001)

def ch32_port(timeout=5):
    t0 = time.time()
    while True:
        for p in list_ports.comports():
            if p.vid == 0x1209 and p.pid == 0xd035 and (p.product or "").startswith("rp417 CH32 USBFS"):
                return p
        if time.time() - t0 >= timeout: return None
        time.sleep(0.05)

def stat():
    r = d.B("usbfs stat").splitlines()[0]
    return dict(zip(r.split()[1::2], r.split()[2::2]))

def main():
    secs = float(sys.argv[1]) if len(sys.argv) > 1 else 5
    print(d.B("ver").splitlines()[0])
    d.B("usbfs off"); t0 = time.time()
    while ch32_port(0.1) and time.time() - t0 < 5: pass
    print(f"usbfs off -> device gone after {time.time() - t0:.2f} s" if not ch32_port(0.1) else "FAIL: still present after off")
    print(d.B("usbfs on").splitlines()[0])
    t0 = time.time(); p = ch32_port()
    time.sleep(0.5)   # let udev / cdc_acm settle
    if not p: print("FAIL: no 1209:d035 device after 5 s"); print(stat()); return
    print(f"enumerated in {time.time() - t0:.2f} s: {p.device} {p.location} '{p.product}' ser {p.serial_number}")
    try:
        speed = open(f"/sys/bus/usb/devices/{p.location.split(':')[0]}/speed").read().strip()
        print(f"bus speed {speed} Mbps")
    except OSError: pass
    s = serial.Serial(p.device, timeout=0.5)
    s.write(b"P"); time.sleep(0.2); s.reset_input_buffer(); s.write(b"Z"); time.sleep(0.05)
    # IN: device -> host
    s.write(b"S"); n = 0; errs = 0; prev = None; buf = b""; t0 = time.time()
    while time.time() - t0 < secs:
        buf += s.read(65536)
        k = len(buf) // 4 * 4
        for (w,) in struct.iter_unpack("<I", buf[:k]):
            if prev is not None and w != (prev + 1) & 0xffffffff: errs += 1
            prev = w
        n += k; buf = buf[k:]
    dt = time.time() - t0
    s.write(b"P"); time.sleep(0.3); s.reset_input_buffer()
    print(f"IN  {n} bytes in {dt:.2f} s = {n / dt / 1e3:.0f} kB/s ({n * 8 / dt / 1e6:.2f} Mbit/s), word gaps {errs}")
    # device-side IN timing (E14 follow-up): wait = re-arm -> next completion (host), dev = refill time in the ISR
    tl = d.B("usbfs stat timing").splitlines()
    if len(tl) > 1 and tl[1].startswith("usbfs in timed"):
        print("IN timing (device side):", tl[1][len("usbfs in "):], " [hist bins: waits in [2^k, 2^k+1) us, k = 0..11]")
    # OUT: host -> device
    s.write(b"Z"); time.sleep(0.05)
    blk = int(sys.argv[2]) if len(sys.argv) > 2 else 4096; w0 = 0; n = 0; t0 = time.time()
    while time.time() - t0 < secs:
        s.write(struct.pack(f"<{blk // 4}I", *range(w0, w0 + blk // 4))); w0 += blk // 4; n += blk
    s.flush(); dt = time.time() - t0; time.sleep(0.3)
    st = stat()
    print(f"OUT ({blk}-byte writes) {n} bytes in {dt:.2f} s = {n / dt / 1e3:.0f} kB/s ({n * 8 / dt / 1e6:.2f} Mbit/s); CH32 counted "
          f"{st['out_bytes']} bytes in {st['out_pkts']} packets, continuity errors {st['out_errs']}")
    s.close()
    print("final:", stat())

if __name__ == "__main__":
    main()
