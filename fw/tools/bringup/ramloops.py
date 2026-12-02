#!/usr/bin/env python3
"""E16 (D94): CPU-limited V3F loops from flash vs from RAM. For each CH32 binary given (built with RP417_RAMLOOPS=0 and
=1), flash it over UART ISP, then measure the three loops that E14 flagged as possibly understated:
  - ADC1 CPU polling (`adcrun` flags 0): every sample code at ADC clock HCLK/2 = 48 MHz and USBHS PLL/6 = 80 MHz;
    the CPU keeps up when the rate equals the conversion rate and `ovr` (EOC already set again) stays 0;
  - DVP chunk re-arm by polling (`dvpcap`, `dvpstream`) at 75 MHz PCLK (RP PIO counter) with shrinking chunks;
  - SD per-command path: 1-block reads (`sdbench` chunk 1) and 1-block writes (`sdstream` chunk 1, 256-block window at
    LBA 0x400, saved and restored by the CH32: never touches the FAT32 from LBA 0x800), at 24 MHz then 48 MHz (sdhs).
Usage: ramloops.py <bin> [<bin> ...]   (ends on the last binary given). Board found by USB identity (dvpcap.py)."""
import re, subprocess, sys, time

ADC = [(0, 0, 0), (0, 1, 0), (0, 2, 0), (0, 3, 0), (1, 0, 8), (1, 1, 8), (1, 2, 8), (1, 3, 8)]   # (pre|code, smp, flags)

def run_bin(binf):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### {binf}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d
    d.con.reset_input_buffer(); d.br.reset_input_buffer()
    B, C = d.B, d.C
    print(B("ver").splitlines()[0])
    print("## ADC1 CPU polling, ch 10 (PC0 bias), 4000 samples")
    for pre, smp, fl in ADC:
        print(" ", B(f"adcrun a {pre} {smp} fa0 0 {fl}", 5).splitlines()[0][:120])
    print("## DVP 75 MHz (RP counter)")
    C("capsel rp"); B("dvppol 0")
    for chunk in (0x100, 0x80, 0x40, 0x20, 0x10):
        p, r = d.run(75e6, chunk, 0x10000 // chunk if chunk >= 0x40 else 0x400)
        print("  dvpcap", r[:170])
    for chunk in (0x200, 0x100, 0x80, 0x40):
        p, r = d.stream(75e6, chunk, 0x7d0)
        print("  dvpstream", r)
    C("cnt stop"); C("hv z")
    print("## SD per-command path")
    print(" ", B("sdinit", 5).splitlines()[-2])
    for sp in ("24", "48"):
        if sp == "48": print(" ", B("sdhs", 5).splitlines()[-2])
        print(f"  [{sp} MHz]", B("sdbench 800 400 1", 30).splitlines()[0])
        print(f"  [{sp} MHz]", B("sdbench 800 800 40", 30).splitlines()[0])
        out = B("sdstream 400 100 1 800", 120).splitlines()
        print(f"  [{sp} MHz]", out[0]); print("   ", out[1] if len(out) > 1 else "")
    B("sdinit", 5)
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    for b in args: run_bin(b)
