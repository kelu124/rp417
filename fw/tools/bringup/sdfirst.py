#!/usr/bin/env python3
"""E18 (D96): is the throw-away read at the end of sd_init still needed? Board #1 used to leave bytes 0..3 and
0x1F0..0x1FF of the first DMA transfer after init unwritten (B2, D75). Candidates for its disappearance: the RST_LGC
pulse before each read (D86), the sd_cmd6 stray transfer (D91: not used by sd_init), code speed (E14/E16).
For each CH32 binary given: flash it, then `rounds` times: `sdinit 0` (init without the throw-away read), `sdrd 0`
twice (the buffer is pre-filled with 0xEE, so unwritten bytes show), and the same with block 0x800 as first read.
Read-only on the card. Usage: sdfirst.py [rounds] <bin> [<bin> ...]. Board found by USB identity (dvpcap.py)."""
import re, subprocess, sys, time

def dump(txt):   # sdrd output rows -> {offset: bytes}
    rows = {}
    for l in txt.splitlines():
        m = re.match(r"([0-9a-f]{3}):((?: [0-9a-f]{2})+)$", l.strip())
        if m: rows[int(m.group(1), 16)] = m.group(2).split()
    return rows

def run_bin(binf, rounds):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### {binf}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d
    d.br.reset_input_buffer()
    B = d.B
    print(B("ver").splitlines()[0])
    tally = {}
    for lba in (0, 0x800):
        bad_rounds = 0
        for i in range(rounds):
            init = B("sdinit 0", 5).splitlines()
            if not any("width 4" in l for l in init): print("  init:", init); continue
            a, b = dump(B(f"sdrd {lba:x}")), dump(B(f"sdrd {lba:x}"))
            diff = [(o + j, a[o][j], b[o][j]) for o in a for j in range(16) if o in b and a[o][j] != b[o][j]]
            if diff:
                bad_rounds += 1
                print(f"  lba {lba:#x} round {i}: first read differs at {len(diff)} bytes: {diff[:8]}")
        tally[lba] = bad_rounds
        print(f"  lba {lba:#x}: {bad_rounds}/{rounds} first reads after `sdinit 0` differ from the second read "
              f"(rows 0x000-0x01f and 0x1b0-0x1ff compared)")
    B("sdinit 1", 5)
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]
    return tally

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    rounds = int(args.pop(0)) if args and args[0].isdigit() else 10
    for b in args: run_bin(b, rounds)
