#!/usr/bin/env python3
"""E22 (D100): does the V5F's DVP check load come from sharing an SRAM block with the DMA?
`dvpv5f <chunk> <ms> [base1]`: base1 = 0 keeps the ring linear in dvp_buf (block 1: DMA writes and V5F reads in the same
block); base1 = 0x20164000 (block 3) or 0x20140000 (block 2) puts the odd slots in another block, so the V5F, one slot
behind, reads the block the DMA is not writing. 75 MS/s RP counter, 2 s per run, chunks 1024 .. 32; then 37.5 MS/s.
If the V5F busy % drops with the split, block contention with the DMA costs it; if not, its reads are bus-limited.
Usage: dvpsplit.py <bin> [<bin> ...] (each flashed first). Board found by USB identity (dvpcap.py)."""
import subprocess, sys, time

LAYOUTS = [("linear, block 1", None), ("split 1+3", 0x20164000), ("split 1+2", 0x20140000)]

def run_bin(binf):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### {binf}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d
    d.br.reset_input_buffer()
    B, C = d.B, d.C
    def ring(hz, chunk, base1, ms=0x7d0):
        C(f"cnt run {hz}"); C("hv 0 1"); time.sleep(0.02); d.br.reset_input_buffer()
        d.br.write(f"dvpv5f {chunk:x} {ms:x}{'' if base1 is None else f' {base1:x}'}\n".encode()); time.sleep(0.1)
        C("hv 0 0"); C("hv 1 0")
        out = d.q(d.br, "", ms / 1000 + 15, send=False).strip().splitlines()[0]
        C("hv 0 1"); return out
    print(B("ver").splitlines()[0])
    print(" ", B("v5f start").splitlines()[0])
    C("capsel rp"); B("dvppol 0")
    for hz, chunks in ((75e6, (0x400, 0x100, 0x80, 0x40, 0x20)), (37.5e6, (0x400,))):
        print(f"## {hz / 1e6:g} MS/s")
        for chunk in chunks:
            for name, b1 in LAYOUTS:
                o = ring(hz, chunk, b1)
                bad = o.split("bad samples ")[1].split(" ")[0] if "bad samples" in o else "?"
                busy = o.split("busy ")[1].split(" ")[0] if "busy " in o else "?"
                lag = o.split("lag max ")[1].split(" of")[0] if "lag max" in o else "?"
                print(f"  chunk {chunk:5d} {name:16s}: bad {bad:>8s}  V5F busy {busy:>5s} %  lag max {lag:>3s}   | {o[:90]}")
    C("cnt stop"); C("hv z")
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    for b in args: run_bin(b)
