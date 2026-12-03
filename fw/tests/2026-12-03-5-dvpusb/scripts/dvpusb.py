#!/usr/bin/env python3
"""E28: RP counter -> CH32 DVP -> CH32 USB2 high speed (J1) -> PC, every sample checked. Firmware fw/usbhs (APP=stream,
stream.c): commands on EP1 OUT, data on EP1 IN in burst mode. RP on J3 and J1 on the PC/hub together; one board process
at a time (flock). Board found by USB identity (dvpcap.py).
  1. RP `usbsel usb`, flash fw/usbhs/build/usbhs_stream.bin, RP `pwr cycle`, UART banner, wait for 1a86:5537 (480M).
  2. gen: the CH32 sends a RAM buffer of 10-bit counter samples over and over (no DVP): USB IN ceiling per burst size.
  3. dvp: RP `capsel rp`, `cnt run <hz>` (D0..D9 + PCLK), DVP armed by USB, frame started by RP HSYNC/VSYNC (`hv`, as
     dvpcap.py), --secs of samples streamed; the PC checks every sample (step +1 mod 1024, no bits above 10) and
     reports the rate; the CH32 reports overrun (DVP caught up with unsent ring data) on its UART.
  4. flash fw/ch32/rp417_ch32.bin back (unless --keep).
Usage: dvpusb.py [--rd bytes_per_host_read] [--bin path] [--save dir] [--secs S] [--chunk N] [--burst B] [--keep] [--noflash] [--gen-only] [--dvp-only] [rate_hz ...]"""
import array, os, struct, sys, threading, time
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import usb3test as u

SAVE = None
BIN = os.path.join(u.ROOT, "fw/usbhs/build/usbhs_stream.bin")
RD = 1 << 20

def cmd(dev, c, *a): dev.write(0x01, c.encode() + b"".join(struct.pack("<I", x) for x in a), 1000)

def uart(d, tmo, until=b"rp417 stream "):
    t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += d.br.read(4096)
        i = buf.find(until)
        if i >= 0 and b"\n" in buf[i:]: break
    return buf.decode(errors="replace").replace("\r", "").strip()

class Reader(threading.Thread):
    """Reads `total` bytes from EP1 IN in RD-byte requests into buffers allocated beforehand (pyusb then neither
    allocates nor copies: the gap between two reads is what the CH32 ring must cover); per-read timestamps."""
    def __init__(self, dev, total, tmo=1500):
        super().__init__(daemon=True); self.dev, self.total, self.tmo = dev, total, tmo
        self.parts, self.ts, self.err = [], [], None
    def run(self):
        got = 0
        bufs = [array.array("B", bytes(min(RD, self.total - o))) for o in range(0, self.total, RD)]
        try:
            for b in bufs:
                n = self.dev.read(0x81, b, self.tmo)
                self.ts.append((time.perf_counter(), n)); self.parts.append(memoryview(b)[:n]); got += n
                if n < len(b): break
        except Exception as e:
            self.err = e
    def data(self): return b"".join(bytes(p) for p in self.parts)
    def rate(self):   # bytes after the first read / time from the first read's end to the last's
        if len(self.ts) < 2: return 0.0
        return sum(n for _, n in self.ts[1:]) / (self.ts[-1][0] - self.ts[0][0]) / 1e6

def check(buf):
    a = np.frombuffer(buf[:len(buf) // 2 * 2], dtype="<u2")
    if not len(a): return "no data"
    high = int(np.count_nonzero(a >> 10)); d = (np.diff(a.astype(np.int32)) & 0x3ff)
    bad = np.flatnonzero(d != 1)
    s = f"{len(a)} samples, {len(bad)} steps != +1, {high} with bits above 10"
    if len(bad): s += f" (first at {bad[0]}: {a[max(0, bad[0] - 2):bad[0] + 3].tolist()})"
    return s

def gen(dev, d, mib=64):
    print("## gen: RAM counter buffer, EP1 IN burst, no DVP", flush=True)
    for ln in (2048, 8192, 16384, 32768, 63488):
        n = (mib << 20) // ln
        r = Reader(dev, n * ln); r.start(); d.br.reset_input_buffer(); cmd(dev, "G", ln, n); r.join(60)
        print(f"  burst {ln:6d} B: {r.rate():6.2f} MB/s, {check(r.data())}{' ERR ' + str(r.err) if r.err else ''} | "
              f"{(uart(d, 2, b'rp417 stream gen').splitlines() or ['no UART'])[-1]}", flush=True)

def dvp(dev, d, hz, secs, chunk, burst):
    pclk = d.C(f"cnt run {hz}").splitlines()[0]
    f = float(pclk.split()[2]) if len(pclk.split()) > 2 and pclk.split()[2].replace(".", "").isdigit() else hz
    n = max(4, int(f * secs) // chunk)
    d.C("hv 0 1"); time.sleep(0.02); d.br.reset_input_buffer()
    r = Reader(dev, n * chunk * 2, 1500)
    cmd(dev, "D", chunk, n, burst)
    armed = uart(d, 1, b"armed")
    r.start(); time.sleep(0.05)
    d.C("hv 0 0"); d.C("hv 1 0")          # frame start (VSYNC falls), line start (HSYNC rises): data from here
    r.join(secs * 4 + 10)
    res = uart(d, 3, b"rp417 stream dvp")
    d.C("hv 0 1")
    got = sum(n for _, n in r.ts)
    if SAVE: open(os.path.join(SAVE, f"dvp_{int(f)}.bin"), "wb").write(r.data())
    print(f"  {pclk[:40]:40s} -> {r.rate():6.2f} MB/s ({r.rate() / 2:5.2f} MS/s), {got / 2**20:.1f} MiB, "
          f"{check(r.data())}{' ERR ' + str(r.err) if r.err else ''}", flush=True)
    for l in (armed + "\n" + res).splitlines():
        if "rp417 stream" in l and "armed" not in l: print("     ", l.strip())
    return r.err is None and got == n * chunk * 2

def main():
    a = sys.argv[1:]
    opt = lambda k, dflt: type(dflt)(a[a.index(k) + 1]) if k in a else dflt
    global SAVE, RD
    RD = opt("--rd", RD)
    SAVE = opt("--save", "") or None
    secs, chunk, burst = opt("--secs", 2.0), opt("--chunk", 4096), opt("--burst", 32768)
    rates = [float(x) for x in a if x.replace(".", "").replace("e", "").isdigit() and a[a.index(x) - 1] not in
             ("--secs", "--chunk", "--burst", "--save", "--bin", "--rd")] or [5e6, 10e6, 12.5e6, 15e6, 18.75e6, 25e6]
    import usb.core, usb.util
    if "--noflash" not in a:
        d = u.board(); d.C("usbsel usb"); d.con.close(); d.br.close()
        print("flash:", os.path.basename(opt("--bin", BIN)), u.wch("flash", opt("--bin", BIN)))
    d = u.board(); d.br.reset_input_buffer(); d.C("usbsel usb")
    if "--noflash" not in a:
        d.con.write(b"pwr cycle 300\r\n")
        print("UART:", " | ".join(uart(d, 4, b"E28").splitlines()[-1:]))
    dev = u.find(10)
    if dev is None: sys.exit("1a86:5537 not found")
    node, speed, ver = u.sysfs_speed(); print(f"found at {node}: {speed} Mb/s, bcdUSB {ver}")
    try: dev.get_active_configuration()   # already configured (a rerun): set_configuration would reset the host's
    except usb.core.USBError: dev.set_configuration()   # data toggles but not the device's, and the 1st command is lost
    if "--dvp-only" not in a: gen(dev, d)
    if "--gen-only" not in a:
        print(f"## dvp: RP counter -> DVP 10-bit, chunk {chunk} samples, bursts <= {burst} B, {secs} s per rate",
              flush=True)
        print(" ", d.C("capsel rp").splitlines()[0])
        for hz in rates:
            dvp(dev, d, hz, secs, chunk, burst)
        d.C("cnt stop"); d.C("hv z")
    usb.util.dispose_resources(dev); d.con.close(); d.br.close()
    if "--keep" not in a: u.restore()

if __name__ == "__main__":
    main()
