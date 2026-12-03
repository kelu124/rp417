#!/usr/bin/env python3
"""E7: USB3 smoke test on J1 (CH32 USBSS), with the WCH CH372Device example (fw/usb3/build.sh, 1a86:5537).
Steps (run from the repo root; one board process at a time):
  check    RP connected (J3): CH32 HSE measured on MCO by the RP (`mco hse` + `freq 34 1000`). USBSS_PLL needs a 20-80 MHz
           reference from HSE (RM V1.8 RCC_PLLCFGR2 USBSSPLL_REFSEL, no other source): stops unless HSE = 25 MHz
           (the value fw/usb3 is built for). Board #1 as assembled has 12 MHz: swap Y2 first (TODO.md item 1).
  flash    RP connected: flash fw/usb3/build/usb3_ch372.bin over UART ISP (wchuart.py), reset, print the UART banner.
  host     J1 connected to a USB3 port (with a USB3 C cable; the board is powered by J1, the RP boots its standalone
           default = CH32 powered, SPEC §4): finds 1a86:5537, reports the link speed (5000 = SuperSpeed, 480 = HS
           fallback: flip the plug, J1 is single-orientation SS, D27), then
             SS: loopback EP1 OUT -> EP2 IN and EP2 OUT -> EP1 IN with random data (verified), EP3 IN read and EP3 OUT
                 write throughput for --secs s each;
             HS: loopback EP1 OUT -> EP1 IN (verified).
  restore  RP connected: flash fw/ch32/rp417_ch32.bin back, `ver`.
  pll      RP connected, main firmware: per USBSSPLL_REFSEL 0..7, `usbsspll <r>` then `mco ss2` and RP `freq 34`:
           measured USBSS_PLL = 2 x MCO vs the 125 MHz USB3 needs (E7a: what the PLL really makes from a 12 MHz HSE).
  sweep <bin>...  RP and J1 both connected (hub): per binary flash, reset, print the UART (USBSS_PLL lock line from
           build.sh patch 5, link messages) for --secs s, then whether 1a86:5537 enumerated and at which speed (E7a:
           12 MHz HSE with every USBSSPLL_REFSEL, HSE_HZ=12000000 USB3_REFSEL=0..7 builds).
Only one USB port on the bench PC: run check/flash with J3, then move the cable to J1 for `host`, then back to J3 for
`restore`. With a USB3 hub, J3 and J1 can stay connected together (`all` = check, flash, host, restore).
Usage: usb3test.py check|flash|host|restore|all [--mb N] [--secs S] [--force]"""
import os, subprocess, sys, time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
BIN = os.path.join(ROOT, "fw/usb3/build/usb3_ch372.bin")
MAIN = os.path.join(ROOT, "fw/ch32/rp417_ch32.bin")
VID, PID = 0x1A86, 0x5537

def wch(*a):
    r = subprocess.run([sys.executable, "-I", os.path.join(ROOT, "fw/tools/wchuart.py"), *a], capture_output=True,
                       text=True, timeout=240)
    return r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-300:]

def board():   # dvpcap opens the ports at import: drop a cached (closed) copy so every call gets fresh ports
    sys.path.insert(0, os.path.dirname(__file__))
    sys.modules.pop("dvpcap", None)
    import dvpcap as d
    return d

def check(force=False):
    d = board()
    print(d.q(d.br, "ver").strip().splitlines()[0])
    d.q(d.br, "mco hse"); time.sleep(0.1)
    out = d.q(d.con, "freq 34 1000", 5).strip()
    hz = int(out.split(" Hz")[0].split()[-1]) if " Hz" in out else 0
    print(f"CH32 HSE on MCO: {hz} Hz ({out.splitlines()[0] if out else 'no answer'})")
    d.con.close(); d.br.close()
    if abs(hz - 25e6) > 25e6 * 200e-6:
        print("STOP: HSE is not 25 MHz. USBSS_PLL takes HSE only, 20-80 MHz (RM V1.8 RCC_PLLCFGR2); with Y2 = 12 MHz "
              "USB3 cannot come up. Swap Y2 for C9006 (25 MHz), or rebuild fw/usb3 with HSE_HZ=<f> for another "
              "20/24/30/32/40 MHz crystal (and set USBSSPLL_REFSEL).")
        if not force: sys.exit(2)
    else:
        print("OK: HSE 25 MHz, USBSS_PLL reference in range")

def flash():
    if not os.path.exists(BIN): sys.exit(f"missing {BIN}: run fw/usb3/build.sh")
    print("flash:", wch("flash", BIN))
    d = board()
    d.br.reset_input_buffer()
    print("reset:", wch("reset"))
    t = time.time(); buf = b""
    while time.time() - t < 4: buf += d.br.read(4096)
    print("UART banner:\n  " + "\n  ".join(buf.decode(errors="replace").replace("\r", "").strip().splitlines()[:8]))
    d.con.close(); d.br.close()

def find(timeout=30):
    import usb.core
    t = time.time()
    while time.time() - t < timeout:
        dev = usb.core.find(idVendor=VID, idProduct=PID)
        if dev is not None: return dev
        time.sleep(0.5)
    return None

def sysfs_speed():
    base = "/sys/bus/usb/devices"
    for n in os.listdir(base):
        try:
            v = open(f"{base}/{n}/idVendor").read().strip(); p = open(f"{base}/{n}/idProduct").read().strip()
        except OSError:
            continue
        if (v, p) == (f"{VID:04x}", f"{PID:04x}"):
            return n, open(f"{base}/{n}/speed").read().strip(), open(f"{base}/{n}/version").read().strip()
    return None, None, None

def loop(dev, ep_out, ep_in, chunk, mb):
    n = max(1, int(mb * 2**20) // chunk); bad = 0; t = time.time()
    for _ in range(n):
        data = os.urandom(chunk)
        dev.write(ep_out, data, 2000)
        back = bytes(dev.read(ep_in, chunk, 2000))
        bad += back != data
    dt = time.time() - t
    print(f"  loopback {ep_out:#04x} -> {ep_in:#04x}: {n} x {chunk} B, {bad} chunks wrong, "
          f"{2 * n * chunk / dt / 1e6:.1f} MB/s both ways (ping-pong, not a speed figure)")
    return bad

def rate(dev, ep, size, secs, out):
    buf = bytes(size); total = 0; t = time.time()
    while time.time() - t < secs:
        total += dev.write(ep, buf, 5000) if out else len(dev.read(ep, size, 5000))
    dt = time.time() - t
    print(f"  EP {ep:#04x} {'OUT write' if out else 'IN read'}: {total / 2**20:.0f} MiB in {dt:.2f} s = "
          f"{total / dt / 1e6:.1f} MB/s ({size // 1024} KiB transfers)")

def host(mb=4, secs=3):
    import usb.core, usb.util
    print("waiting for 1a86:5537 (plug J1 into a USB3 port) ...")
    dev = find()
    if dev is None:
        sys.exit("NOT FOUND in 30 s: no enumeration at all (check `lsusb`, dmesg; flip the plug; HSE?)")
    node, speed, ver = sysfs_speed()
    names = {1: "low", 2: "full", 3: "high (480M)", 4: "super (5000M)", 5: "super+ (10000M)"}
    print(f"found {VID:04x}:{PID:04x} at {node}: sysfs speed {speed} Mb/s, bcdUSB {ver}, libusb speed "
          f"{names.get(dev.speed, dev.speed)}")
    dev.set_configuration()
    eps = [e.bEndpointAddress for e in dev.get_active_configuration()[(0, 0)]]
    print("  endpoints:", " ".join(f"{e:#04x}" for e in eps))
    bad = 0
    if dev.speed >= 4:
        print("RESULT: USB3 SuperSpeed link up")
        bad += loop(dev, 0x01, 0x82, 16 * 1024, mb)
        bad += loop(dev, 0x02, 0x81, 16 * 1024, mb)
        rate(dev, 0x83, 4 * 2**20, secs, False)
        rate(dev, 0x03, 4 * 2**20, secs, True)
    else:
        print("RESULT: no SuperSpeed (USB2 fallback). Flip the USB-C plug (J1 carries SS in one orientation, D27) and "
              "rerun `host`; if both orientations give USB2, the SS pairs / PLL do not train.")
        bad += loop(dev, 0x01, 0x81, 512, min(mb, 1))
    usb.util.dispose_resources(dev)
    print(f"data errors: {bad}")

def sweep(bins, secs=12):
    d = board()
    for b in bins:
        print(f"#### {os.path.basename(b)}: flash -> {wch('flash', b)}", flush=True)
        d.br.reset_input_buffer()
        print("  reset:", wch("reset"))
        t = time.time(); buf = b""; dev = None
        while time.time() - t < secs:
            buf += d.br.read(4096)
            if dev is None and sysfs_speed()[0]: dev = time.time() - t
        lines = [l for l in buf.decode(errors="replace").replace("\r", "").splitlines() if l.strip()]
        for l in lines[:12]: print("  uart:", l[:150])
        if len(lines) > 12: print(f"  uart: ... {len(lines) - 12} more lines, last: {lines[-1][:120]}")
        node, speed, ver = sysfs_speed()
        print(f"  RESULT: {'enumerated ' + node + ' speed ' + speed + ' Mb/s bcdUSB ' + ver + f' after {dev:.1f} s' if node else 'no 1a86:5537 on the host'}", flush=True)
        if node and speed == "5000":
            d.con.close(); d.br.close(); host(1, 2); d = board()
    d.con.close(); d.br.close()

REF = [20, 24, 25, 30, 32, 40, 60, 80]

def pll():
    d = board()
    hse = d.q(d.br, "ver").split("hse ")[1].split()[0]
    print(f"HSE {int(hse) / 1e6:g} MHz (build); USB3 needs USBSS_PLL = 125 MHz")
    for r in range(8):
        lock = d.q(d.br, f"usbsspll {r}").strip().splitlines()[0]
        d.q(d.br, "mco ss2"); time.sleep(0.1)
        out = d.q(d.con, "freq 34 1000", 5)
        hz = int(out.split(" Hz")[0].split()[-1]) if " Hz" in out else 0
        exp = 125e6 * int(hse) / (REF[r] * 1e6)
        print(f"  refsel {r} ({REF[r]} MHz ref): {lock.split(': ', 1)[-1]}; USBSS_PLL measured {2 * hz / 1e6:.3f} MHz "
              f"(fixed-ratio guess {exp / 1e6:.2f} MHz, {2 * hz / 125e6 * 100:.1f} % of 125)", flush=True)
    print(" ", d.q(d.br, "usbsspll off").strip().splitlines()[0]); d.q(d.br, "mco hse")
    d.con.close(); d.br.close()

def restore():
    print("flash:", wch("flash", MAIN))
    d = board(); print(d.q(d.br, "ver").strip().splitlines()[0]); d.con.close(); d.br.close()

if __name__ == "__main__":
    a = sys.argv[1:]
    mb = float(a[a.index("--mb") + 1]) if "--mb" in a else 4
    secs = float(a[a.index("--secs") + 1]) if "--secs" in a else 3
    force = "--force" in a
    step = a[0] if a else "?"
    if step == "check": check(force)
    elif step == "flash": flash()
    elif step == "host": host(mb, secs)
    elif step == "restore": restore()
    elif step == "all": check(force); flash(); host(mb, secs); restore()
    elif step == "pll": pll()
    elif step == "sweep": sweep([x for x in a[1:] if x.endswith(".bin")], secs if "--secs" in a else 12)
    else: sys.exit(__doc__)
