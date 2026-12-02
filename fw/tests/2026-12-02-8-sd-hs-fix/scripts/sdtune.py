#!/usr/bin/env python3
"""SD high-speed timing sweep (E5/E6 follow-up, D86): after CMD6 → 48 MHz, try the sample edge (SDMMC CONTROL NEGSMP),
the clock output phase (CLK_DIV PHASEINV) and the data input delay (TUNE_DATI, same value on D0..D3), then read-check
64 blocks (`sdcheck`: two reads compared) once as a warm-up and twice for the verdict. Read-only on the card (LBA 0x800 = start of its FAT32).
Usage: sdtune.py <bin> [<bin> ...]  (each flashed over UART ISP in turn; ends on the last one)"""
import re, subprocess, sys, time
sys.path.insert(0, __file__.rsplit("/", 1)[0])

def main():
    for binf in sys.argv[1:]:
        r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
        print(f"#### {binf.rsplit('/', 1)[-1]}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
        time.sleep(1)
        import dvpcap as d
        d.con.reset_input_buffer(); d.br.reset_input_buffer()
        B = d.B
        print(B("ver").splitlines()[0])
        print(f"{'NEGSMP':>6} {'PHINV':>5} {'DATI':>4}  result")
        for neg in (1, 0):
            for ph in (0, 1):
                for dati in (0, 4, 8, 0xf):
                    init = B("sdinit", 5).splitlines()
                    if not any("ok" in l for l in init): print("sdinit failed:", init[-2:]); continue
                    hs = B("sdhs", 5)
                    m = re.search(r"sd clkdiv ([0-9a-f]+)", hs)
                    if not m: print(f"{neg:>6} {ph:>5} {dati:>4x}  sdhs rejected: {hs.splitlines()[:2]}"); continue
                    clk = int(m.group(1), 16)
                    ctl = int(re.search(r"control ([0-9a-f]+)", B("sdctl")).group(1), 16)
                    B(f"sdctl {(ctl | 0x20) if neg else (ctl & ~0x20):x}")
                    B(f"sdclkraw {(clk | 0x400) if ph else (clk & ~0x400):x}")
                    B(f"sdtune 0 {dati * 0x1111:x} 0")
                    # The first multi-block read after a clock/timing change loses ~470 bytes at block 2 (+239 at
                    # x16): warm up with one throw-away check, then judge on two more.
                    warm = B("sdcheck 800 40 20", 6).splitlines()[0]
                    res = [B("sdcheck 800 40 20", 6).splitlines()[0] for _ in range(2)]
                    good = all(re.search(r": 0 bytes differ$", x) for x in res)
                    bad = next((x for x in res if not re.search(r": 0 bytes differ$", x)), "")
                    print(f"{neg:>6} {ph:>5} {dati:>4x}  {'PASS' if good else 'FAIL'}  clkdiv {clk:04x}  warm-up: "
                          f"{'ok' if re.search(r': 0 bytes differ$', warm) else warm.split(': ', 1)[-1]}  {bad}", flush=True)
        B("sdtune 0 0 0")

if __name__ == "__main__":
    main()
