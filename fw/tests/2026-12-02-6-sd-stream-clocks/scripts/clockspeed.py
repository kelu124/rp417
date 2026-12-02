#!/usr/bin/env python3
"""E6 (D83): CH32 clock headroom. For each firmware build (PLL x16 / x32 / x40 = HCLK 48 / 96 / 120 MHz, V3F core),
flash it over UART ISP, then check: UART + `ver`, the SysTick timebase (CH32 `fcnt` of the RP's exact 12.5 MHz PIO
clock), RP `selftest`, SD (24 MHz default, CMD6 + 48 MHz, short verified stream), ADC1 at HCLK/2, HSADC at <= 96 MHz,
DVP with 256-sample chunks at 75 MHz (CPU-bound at 48 MHz), die temperature.
Usage: clockspeed.py <bin for x16> [<bin x32> ...] ; each bin name must contain mul<N>. Ends on the last one given."""
import math, re, subprocess, sys, time, serial
from serial.tools import list_ports
sys.path.insert(0, __file__.rsplit("/", 1)[0])

def port(i): return [p.device for p in list_ports.comports() if p.vid == 0x1209 and p.pid == 1 and p.location.endswith(f":1.{i}")][0]

def run_variant(binf, mul):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### PLL x{mul}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d     # opens the ports
    d.con.reset_input_buffer(); d.br.reset_input_buffer()
    B, C = d.B, d.C
    pll = 12e6 * mul
    print(B("ver").splitlines()[0])
    C("capsel rp"); C("cnt run 12500000")
    f = int(re.search(r"(\d+) Hz", B("fcnt 7d0", 6)).group(1))
    print(f"fcnt of RP 12.5 MHz: {f} Hz ({(f / 12.5e6 - 1) * 1e6:+.1f} ppm; x16 reference +27.8 ppm)")
    st = d.q(d.con, "selftest", 60)
    print("selftest:", [l.strip() for l in st.splitlines() if "failure" in l or "FAIL" in l])
    C("cnt stop")
    print(B("sdinit", 5).splitlines()[-2]); print(B("sdcheck 800 40", 5).splitlines()[0]); print(B("sdbench 800 800 40", 10).splitlines()[0])
    d48 = math.ceil(pll / 48e6)
    print(f"48 MHz default-speed timing (div {d48}, no CMD6):", B(f"sdclk h {d48:x}").splitlines()[0], "|",
          B("sdcheck 800 40", 5).splitlines()[0], "|", B("sdbench 800 800 40", 10).splitlines()[0])
    print(B("sdstream 400 100 40 2000", 60).splitlines()[0])
    print("CMD6 high speed:", B("sdhs", 5).splitlines()[-2], "|", B("sdcheck 800 40", 5).splitlines()[0])
    print(B("sdinit", 5).splitlines()[-2])
    print(B("adcrun a 0 0 1000 0 1", 5).splitlines()[0][:110])
    div = max(0, math.ceil(pll / 96e6) - 1)
    print(f"hsrun div {div} (HSADC {pll / (div + 1) / 1e6:.0f} MHz):", B(f"hsrun 0 {div:x} 1000", 5).splitlines()[0][:100])
    C("capsel rp"); B("dvppol 0")    # selftest leaves the capture switch on the ADC side
    for chunk, n in [(0x100, 0x100), (0x400, 0x40)]:
        p, r = d.run(75e6, chunk, n); print("dvpcap 75 MHz:", r[:150])
    p, r = d.stream(75e6, 0x100, 2000); print("dvpstream 75 MHz:", r)
    C("cnt stop"); C("hv z")
    print(B("ts 100").splitlines()[0])
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    for b in args:
        run_variant(b, int(re.search(r"mul(\d+)", b).group(1)))
