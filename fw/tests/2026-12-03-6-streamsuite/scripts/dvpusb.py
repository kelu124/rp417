#!/usr/bin/env python3
"""E28: RP counter -> CH32 DVP -> CH32 USB2 high speed (J1) -> PC, every sample checked. Firmware fw/usbhs (APP=stream,
stream.c): commands on EP1 OUT, data on EP1 IN in burst mode. RP on J3 and J1 on the PC/hub together; one board process
at a time (flock). Board found by USB identity (dvpcap.py). Also the library of the pytest suite fw/tools/streamtest.
  1. RP `usbsel usb`, flash fw/usbhs/build/usbhs_stream.bin, RP `pwr cycle`, UART banner, wait for 1a86:5537 (480M).
  2. gen: the CH32 sends a RAM buffer of 10-bit counter samples over and over (no DVP): USB IN ceiling per burst size.
  3. dvp: RP `capsel rp`, `cnt run <hz>` (D0..D9 + PCLK), DVP armed by USB, frame started by RP HSYNC/VSYNC (`hv`, as
     dvpcap.py), --secs of samples streamed; the PC checks every sample (step +1 mod 1024, no bits above 10) and
     reports the rate; the CH32 reports overrun (DVP caught up with unsent ring data) on its UART.
  4. flash fw/ch32/rp417_ch32.bin back (unless --keep).
Usage: dvpusb.py [--rd bytes_per_host_read] [--bin path] [--save dir] [--secs S] [--chunk N] [--burst B] [--keep]
                 [--noflash] [--gen-only] [--dvp-only] [rate_hz ...]"""
import array, os, re, struct, sys, threading, time
import numpy as np
sys.path.insert(0, os.path.dirname(__file__))
import usb3test as u

SAVE = None
BIN = os.path.join(u.ROOT, "fw/usbhs/build/usbhs_stream.bin")
RD = 4 << 20          # bytes per host read (E28: preallocated 4 MiB reads reach 20.5 MS/s)
GEN_SIZES = (2048, 8192, 16384, 32768, 63488)

_rid = [int(time.time()) & 0xffff]
def cmd(dev, c, *a):
    """One command packet: byte c, up to 3 u32 arguments (zero-padded), run id at bytes 13..16. Returns the id the
    CH32 echoes ("id N") in every report line of this command."""
    _rid[0] += 1
    a = (list(a) + [0, 0, 0])[:3]
    dev.write(0x01, c.encode() + struct.pack("<4I", *a, _rid[0]), 1000)
    return _rid[0]

def reply(d, tmo, rid, kind=r"\w+"):
    """Wait up to tmo s for the CH32 UART line `rp417 stream <kind> ... id <rid>`; returns it ('' if none)."""
    rx = re.compile(rf"rp417 stream {kind}\b[^\n]* id {rid}\r?\n".encode())
    t = time.time(); buf = b""
    while time.time() - t < tmo:
        buf += d.br.read(4096)
        m = rx.search(buf)
        if m: return m[0].decode(errors="replace").strip()
    return ""

def drain(dev, tmo=100):
    """Read EP1 IN until it stays empty for tmo ms (a burst still in flight from a stopped run); returns bytes read."""
    import usb.core
    n = 0
    while True:
        try: n += len(dev.read(0x81, 65536, tmo))
        except usb.core.USBTimeoutError: return n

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
    def __init__(self, dev, total, tmo=1500, rd=None):
        super().__init__(daemon=True); self.dev, self.total, self.tmo, self.rd = dev, total, tmo, rd or RD
        self.parts, self.ts, self.err = [], [], None
        # allocated (and touched) here, before the CH32 is armed: allocating in run() cost ~1 ms per 4 MiB while the
        # stream was already running, and overran the ring before the first read on long runs (E28)
        self.bufs = [array.array("B", bytes(min(self.rd, total - o))) for o in range(0, total, self.rd)]
    def run(self):
        try:
            for b in self.bufs:   # a short read (never expected: bursts are whole packets) just moves on to the next buffer
                n = self.dev.read(0x81, b, self.tmo)
                self.ts.append((time.perf_counter(), n)); self.parts.append(memoryview(b)[:n])
        except Exception as e:
            self.err = e
    def got(self): return sum(n for _, n in self.ts)
    def data(self): return b"".join(bytes(p) for p in self.parts)
    def rate(self):   # MB/s: bytes after the first read / time from the first read's end to the last's
        if len(self.ts) < 2: return 0.0
        return sum(n for _, n in self.ts[1:]) / (self.ts[-1][0] - self.ts[0][0]) / 1e6

def check_parts(parts):
    """Every 16-bit sample: step +1 mod 1024 from the previous one (across reads), nothing above bit 9.
    Returns dict(samples, bad, high, first_bad, bad_idx (first 64 indices), context)."""
    n = bad = high = 0; prev = None; first = None; idx = []; ctx = None
    for p in parts:
        a = np.frombuffer(p[:len(p) // 2 * 2], dtype="<u2")
        if not len(a): continue
        high += int(np.count_nonzero(a >> 10))
        x = a.astype(np.int32) if prev is None else np.concatenate(([prev], a.astype(np.int32)))
        b = np.flatnonzero((np.diff(x) & 0x3ff) != 1) + (n - (0 if prev is None else 1))
        if len(b):
            if first is None:
                first = int(b[0]); loc = first - n + (0 if prev is None else 1)
                ctx = x[max(0, loc - 2):loc + 4].tolist()
            idx += b[:64 - len(idx)].tolist()
        bad += len(b); n += len(a); prev = int(a[-1])
    return dict(samples=n, bad=bad, high=high, first_bad=first, bad_idx=idx, context=ctx)

def describe(c):
    s = f"{c['samples']} samples, {c['bad']} steps != +1, {c['high']} with bits above 10"
    return s + (f" (first at {c['first_bad']}: {c['context']})" if c["bad"] else "")

RES = re.compile(r"rp417 stream dvp chunk (\d+) n (\d+) done (\d+) sent (\d+) bursts (\d+) maxbacklog (\d+)/(\d+) "
                 r"(\w+) flags (\w+) status (\w+)")
GRES = re.compile(r"rp417 stream gen len (\d+) n (\d+) sent (\d+)")

def run_gen(dev, d, ln, mib=64, rd=None):
    """USB alone: the CH32 sends a ln-byte RAM counter buffer n times (EP1 IN bursts of ln bytes)."""
    n = (mib << 20) // ln
    dr = drain(dev); d.br.reset_input_buffer()
    r = Reader(dev, n * ln, rd=rd); r.start(); rid = cmd(dev, "G", ln, n); r.join(120)
    line = reply(d, 3, rid, "(gen|err)"); m = GRES.search(line)
    return dict(burst=ln, n=n, expect=n * ln, got=r.got(), rate=r.rate(), err=str(r.err) if r.err else None,
                device=dict(n=int(m[2]), sent=int(m[3])) if m else None, uart=[line] if line else [], drained=dr,
                **check_parts(r.parts))

def run_dvp(dev, d, hz, secs=2.0, chunk=4096, burst=32768, rd=None, keep_data=False):
    """RP counter at hz -> DVP -> USB for secs; returns the host check, the rate and the CH32's own report."""
    pclk = d.C(f"cnt run {hz}").splitlines()[0]
    m = re.search(r"cnt pclk ([\d.]+) Hz", pclk); f = float(m[1]) if m else hz
    n = max(4, int(f * secs) // chunk)
    d.C("hv 0 1"); time.sleep(0.02)
    dr = drain(dev); d.br.reset_input_buffer()
    rd_ = rd or RD
    r = Reader(dev, n * chunk * 2, max(1500, int(3000 * rd_ / (2 * f))), rd_)   # 3x the time one read should take
    rid = cmd(dev, "D", chunk, n, burst)
    armed = reply(d, 1, rid, "(armed|err)")
    r.start(); time.sleep(0.05)
    d.C("hv 0 0"); d.C("hv 1 0")          # frame start (VSYNC falls), line start (HSYNC rises): data from here
    r.join(secs * 4 + 10)
    line = reply(d, 3, rid, "dvp")
    d.C("hv 0 1")
    m = RES.search(line)
    dv = dict(zip(("chunk", "n", "done", "sent", "bursts", "maxbacklog", "slots"), map(int, m.groups()[:7])),
              state=m[8], flags=m[9], status=m[10]) if m else None
    res = dict(hz=hz, pclk=f, chunk=chunk, burst=burst, secs=secs, n=n, expect=n * chunk * 2, got=r.got(),
               rate=r.rate(), err=str(r.err) if r.err else None, device=dv, armed="armed" in armed, drained=dr,
               **check_parts(r.parts))
    if SAVE: open(os.path.join(SAVE, f"dvp_{int(f)}.bin"), "wb").write(r.data())
    if keep_data: res["data"] = r.parts
    return res

def show_dvp(r):
    dv = r["device"] or {}
    print(f"  cnt pclk {r['pclk']:12.1f} Hz -> {r['rate']:6.2f} MB/s ({r['rate'] / 2:5.2f} MS/s), "
          f"{r['got'] / 2**20:.1f} MiB, {describe(r)}{' ERR ' + r['err'] if r['err'] else ''}", flush=True)
    if dv: print(f"      device: done {dv['done']}/{dv['n']} sent {dv['sent']} bursts {dv['bursts']} "
                 f"maxbacklog {dv['maxbacklog']}/{dv['slots']} {dv['state']} flags {dv['flags']} status {dv['status']}")
    else: print("      device: no UART report")

def open_rig(binf=BIN, flash=True):
    """RP `usbsel usb`, optionally flash binf and power-cycle the CH32; returns (dvpcap module, usb device, banner)."""
    import usb.core
    if flash:
        d = u.board(); d.C("usbsel usb"); d.con.close(); d.br.close()
        fl = u.wch("flash", binf)
    d = u.board(); d.br.reset_input_buffer(); d.C("usbsel usb")
    banner = ""
    if flash:
        d.con.write(b"pwr cycle 300\r\n")
        banner = uart(d, 4, b"E28 DVP")
        time.sleep(0.3); d.con.reset_input_buffer()   # drop the `pwr cycle` echo before the next console command
        banner = f"flash: {fl}\n{banner}"
    dev = u.find(10)
    if dev is None: return d, None, banner
    try: dev.get_active_configuration()   # already configured (a rerun): set_configuration would reset the host's
    except usb.core.USBError: dev.set_configuration()   # data toggles but not the device's, and the 1st command is lost
    return d, dev, banner

def main():
    a = sys.argv[1:]
    opt = lambda k, dflt: type(dflt)(a[a.index(k) + 1]) if k in a else dflt
    global SAVE, RD
    RD = opt("--rd", RD)
    SAVE = opt("--save", "") or None
    secs, chunk, burst = opt("--secs", 2.0), opt("--chunk", 4096), opt("--burst", 32768)
    rates = [float(x) for x in a if x.replace(".", "").replace("e", "").isdigit() and a[a.index(x) - 1] not in
             ("--secs", "--chunk", "--burst", "--save", "--bin", "--rd")] or [5e6, 10e6, 15e6, 18.75e6, 20e6, 20.5e6]
    import usb.util
    d, dev, banner = open_rig(opt("--bin", BIN), "--noflash" not in a)
    if banner: print(banner)
    if dev is None: sys.exit("1a86:5537 not found")
    node, speed, ver = u.sysfs_speed(); print(f"found at {node}: {speed} Mb/s, bcdUSB {ver}")
    if "--dvp-only" not in a:
        print("## gen: RAM counter buffer, EP1 IN burst, no DVP", flush=True)
        for ln in GEN_SIZES:
            g = run_gen(dev, d, ln)
            print(f"  burst {ln:6d} B: {g['rate']:6.2f} MB/s, {describe(g)}{' ERR ' + g['err'] if g['err'] else ''} | "
                  f"{(g['uart'] or ['no UART'])[-1]}", flush=True)
    if "--gen-only" not in a:
        print(f"## dvp: RP counter -> DVP 10-bit, chunk {chunk} samples, bursts <= {burst} B, {secs} s per rate",
              flush=True)
        print(" ", d.C("capsel rp").splitlines()[0])
        for hz in rates: show_dvp(run_dvp(dev, d, hz, secs, chunk, burst))
        d.C("cnt stop"); d.C("hv z")
    usb.util.dispose_resources(dev); d.con.close(); d.br.close()
    if "--keep" not in a: u.restore()

if __name__ == "__main__":
    main()
