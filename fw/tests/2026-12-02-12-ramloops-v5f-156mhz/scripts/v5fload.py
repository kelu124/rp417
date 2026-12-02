#!/usr/bin/env python3
"""E17/E19 (D95, D97): what a polling V5F does to the V3F, per clock build.
1. V3F ALU loop from RAM (`v5f bench ram`) and from flash (`alu`) while the V5F polls its mailbox with 0 .. 0x2710 nops
   between polls (V5F:HCLK = 4:1 at x32, 2:1 at x26/FPRE 2).
2. Lock-up check: the V5F DVP checker idles on shared RAM with `chk` nops between loads of one word; `v5f chk` starts and
   stops it with no data. 1 nop must pass; 0 nops locked the V3F out in E17 (then the CH32 is reset over UART ISP).
Usage: v5fload.py <bin> [<bin> ...] (each is flashed first). Board found by USB identity (dvpcap.py)."""
import subprocess, sys, time

def wch(*a):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", *a], capture_output=True, text=True, timeout=180)
    return r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]

def session(fn):
    import dvpcap as d
    d.br.reset_input_buffer()
    try: return fn(d)
    finally:
        d.con.close(); d.br.close(); del sys.modules["dvpcap"]

def run_bin(binf):
    print(f"#### {binf}: flash -> {wch('flash', binf)}", flush=True); time.sleep(1)
    def part1(d):
        B = d.B
        print(B("ver").splitlines()[0])
        print("  V5F stopped:", B("v5f bench ram 20000").splitlines()[0][:52])
        print(" ", B("v5f start").splitlines()[0])
        for n in ("0", "1", "4", "a", "64", "2710"):
            B(f"v5f idle {n}")
            print(f"  mailbox idle {int(n, 16):5d} nops:", B("v5f bench ram 20000").splitlines()[0][:52], "|",
                  B("v5f bench alu 20000").splitlines()[0][:52])
    session(part1)
    for chk in ("1", "0"):
        print(f"## checker idling with {chk} nop(s) between loads of one shared-RAM word")
        def part2(d, chk=chk):
            B = d.B
            B("v5f start"); B(f"v5f idle 64 {chk}")
            r = B("v5f chk", 3)
            print("  ", r.replace("\n", " | ") if r else "NO ANSWER: V3F locked out")
            return bool(r)
        if not session(part2):
            print("   reset over UART ISP:", wch("reset")); time.sleep(1)
            session(lambda d: print("   after reset:", d.B("ver").splitlines()[0]))

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    for b in args: run_bin(b)
