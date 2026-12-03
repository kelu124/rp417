#!/usr/bin/env python3
"""E26: does the first SD write after sd_init lose data, as the first read did before D101 (E18/E24)?
CH32 `sdwfirst <lba> <rounds> <nblk>` (hex): per round saves the blocks, re-inits the card without the throw-away read,
writes a pattern as the FIRST transfer after init, reads it back, compares, writes the original back and verifies.
Only LBA 0x400..0x7ff (firmware-enforced scratch window; the card's FAT32 starts at 0x800).
Per binary (RP417_SD_WORDER=0 = DMA_BEG1 before BLOCK_CFG, 1 = WCH EVT order, DMA address last): flash, then
1-, 8- and 64-block first writes at two LBAs, then a regression check (sdcheck, sdwtest, verified sdstream in the window).
Usage: sdwfirst.py [--rounds N] <bin> [<bin> ...]   (run from the repo root; board found by USB identity, dvpcap.py)"""
import subprocess, sys, time

def run_bin(binf, rounds):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### {binf}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d
    d.br.reset_input_buffer()
    B = d.B
    print(B("ver").splitlines()[0])
    print(" ", B("sdinit", 5).splitlines()[-2])
    for lba in (0x400, 0x5a0):
        for nb in (1, 8, 64):
            out = B(f"sdwfirst {lba:x} {rounds:x} {nb:x}", 120).splitlines()
            summ = [l for l in out if l.startswith("sdwfirst")]
            det = [l for l in out if l.startswith("round") and " 0 words wrong" not in l]
            fail = [l for l in out if "failed" in l or l.startswith("err")]
            print(f"  lba {lba:#06x} n {nb:2d}: {summ[0] if summ else out[-3:]}", flush=True)
            for l in (det[:2] + fail[:2]): print("     ", l[:160])
            if fail and any("RESTORE" in l for l in fail): sys.exit("RESTORE FAILED: stop (window holds a test pattern)")
    print(" ", B("sdinit", 5).splitlines()[-2])
    for c in ("sdcheck 800 80 40", "sdwtest 400 100 40", "sdwtest 400 40 1", "sdstream 400 100 40 800"):
        print(" ", B(c, 90).splitlines()[0], flush=True)
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]

if __name__ == "__main__":
    a = sys.argv[1:]
    rounds = int(a[a.index("--rounds") + 1]) if "--rounds" in a else 32
    bins = [x for x in a if x.endswith(".bin")]
    if not bins: sys.exit(__doc__)
    sys.argv = sys.argv[:1]
    sys.path.insert(0, "fw/tools/bringup")
    for b in bins: run_bin(b, rounds)
