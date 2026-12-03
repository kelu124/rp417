#!/usr/bin/env python3
"""E24 (D101): which gap inside sd_read makes the first read after sd_init lose bytes 0..3 (E18: slow code only)?
CH32 `sdfirst <lba> <d1> <d2> <rounds>` re-inits the card without the throw-away read, then does the first read with a
busy-wait of d1 us before CMD17 (DMA armed) or d2 us after its response, into a buffer with 0xEE guards on both sides,
and compares with a second read. Sweeps d1 and d2 separately. Read-only (LBA 0x800, FAT boot sector, and 0).
Usage: sdgap.py [--quick] <bin> [<bin> ...]; --quick = no delays (bisect builds, RP417_SD_FLASHFN);
--pos = delay d3 at positions 1..4 inside sd_read before BLOCK_CFG (sd.c SD_DBG), 5 = between sd_init and the buffer
prefill, 6 = between the prefill and sd_read (sdfirst);
--order = no delay and delays at positions 5, 1..4 on LBA 0x800 and 0, then a regression check of the SD path
(sdcheck, 1- and 64-block sdbench, verified sdstream in the LBA 0x400 window, saved and restored): for the
RP417_SD_WCHORDER=0/1 builds (each flashed first). Board found by USB identity (dvpcap.py)."""
import subprocess, sys, time

DELAYS = [0, 1, 2, 3, 5, 10, 20, 50, 200]

def run_bin(binf, rounds=10, quick=False, pos=False, order=False):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### {binf}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d
    d.br.reset_input_buffer()
    B = d.B
    print(B("ver").splitlines()[0])
    print(" ", B("sdinit", 5).splitlines()[-2])
    if order:
        for lba in (0x800, 0):
            for p, us in ((0, 0), (5, 100), (4, 20), (1, 20), (2, 20), (3, 20)):
                out = B(f"sdfirst {lba:x} 0 0 {rounds:x} {p:x} {us:x}", 60).splitlines()
                summ = [l for l in out if l.startswith("sdfirst")]
                print(f"  lba {lba:#06x} pos {p} d3 {us:3d} us: {summ[0] if summ else out[-2:]}")
        print(" ", B("sdinit", 5).splitlines()[-2])
        for c in ("sdcheck 800 80 40", "sdbench 800 400 1", "sdbench 800 800 40", "sdstream 400 100 40 800"):
            print(" ", B(c, 60).splitlines()[0])
        d.con.close(); d.br.close(); del sys.modules["dvpcap"]; return
    if pos:
        for p in (5, 6, 4, 1, 2, 3):
            for us in (2, 20, 200):
                out = B(f"sdfirst 800 0 0 {rounds:x} {p:x} {us:x}", 60).splitlines()
                summ = [l for l in out if l.startswith("sdfirst")]
                print(f"  pos {p} d3 {us:4d} us: {summ[0] if summ else out[-2:]}")
        d.con.close(); d.br.close(); del sys.modules["dvpcap"]; return
    for lba in (0x800, 0):
        for knob in ("d1",) if quick else ("d1", "d2"):
            for us in ([0] if quick else DELAYS):
                if us == 0 and knob == "d2": continue
                a = f"{us:x} 0" if knob == "d1" else f"0 {us:x}"
                out = B(f"sdfirst {lba:x} {a} {rounds:x}", 60).splitlines()
                summ = [l for l in out if l.startswith("sdfirst")]
                det = [l for l in out if l.startswith("round") and "differ" in l and not l.split("differ")[0].endswith(" 0 bytes ")]
                print(f"  lba {lba:#06x} {knob} {us:4d} us: {summ[0] if summ else out[-2:]}")
                if det: print("     e.g.", det[0][:200])
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    quick = "--quick" in args; args = [a for a in args if a != "--quick"]
    pos = "--pos" in args; args = [a for a in args if a != "--pos"]
    order = "--order" in args; args = [a for a in args if a != "--order"]
    for b in args: run_bin(b, quick=quick, pos=pos, order=order)
