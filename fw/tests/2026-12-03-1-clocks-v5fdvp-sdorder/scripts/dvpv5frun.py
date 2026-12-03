#!/usr/bin/env python3
"""E23 (D102): the V5F runs the DVP ring by itself (polls DVP->IFR from hart 1, re-arms the ping-pong buffer, checks
each chunk inline); the V3F only starts/stops it and runs its RAM ALU loop meanwhile (`dvpv5frun`: "v3f free %").
75 MS/s RP counter, 2 s per run, chunk 4096 .. 32; then 37.5 MS/s. Compared with E16/E20 (V3F re-arms, 32-sample
chunks clean at 96 MHz). If the CH32 stops answering (V5F peripheral polling locking the V3F out), it is reset over
UART ISP and the run logged as such. --pauses: instead, sweep the V5F pause between DVP->IFR polls (`v5f idle 64 <n>`,
n = 0, 4, 16, 100 nops) at 256- and 64-sample chunks (E23b: does back-to-back peripheral polling starve the V3F?).
Usage: dvpv5frun.py [--pauses] <bin> [<bin> ...]. Board found by USB identity (dvpcap.py)."""
import subprocess, sys, time

def wch(*a):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", *a], capture_output=True, text=True, timeout=180)
    return r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]

def run_bin(binf, pauses=False):
    print(f"#### {binf}: flash -> {wch('flash', binf)}", flush=True); time.sleep(1)
    import dvpcap as d
    d.br.reset_input_buffer()
    B, C = d.B, d.C
    def ring(hz, chunk, ms=0x7d0):
        C(f"cnt run {hz}"); C("hv 0 1"); time.sleep(0.02); d.br.reset_input_buffer()
        d.br.write(f"dvpv5frun {chunk:x} {ms:x}\n".encode()); time.sleep(0.1)
        C("hv 0 0"); C("hv 1 0")
        out = d.q(d.br, "", ms / 1000 + 6, send=False).strip().splitlines()
        C("hv 0 1"); return out[0] if out else ""
    try:
        print(B("ver").splitlines()[0])
        print(" ", B("v5f start").splitlines()[0])
        C("capsel rp"); B("dvppol 0")
        plan = [(p, 75e6, c) for p in (0, 4, 16, 100) for c in (0x100, 0x40)] if pauses else \
               [(100, hz, c) for hz, cs in ((75e6, (0x1000, 0x400, 0x100, 0x80, 0x40, 0x20)), (37.5e6, (0x400, 0x40))) for c in cs]
        for p, hz, chunk in plan:
            print(f"## {hz / 1e6:g} MS/s, pause {p} nops:", B(f"v5f idle 64 {p:x}").splitlines()[0])
            o = ring(hz, chunk)
            print(f"  {o if o else 'NO ANSWER (V3F locked out?)'}", flush=True)
            if not o: raise RuntimeError("no answer")
        C("cnt stop"); C("hv z")
        print(" ", B("v5f stat").splitlines()[0])
    except (RuntimeError, IndexError) as ex:
        C("cnt stop"); C("hv z")
        print(f"  stopped: {ex}; reset over UART ISP: {wch('reset')}")
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    pauses = "--pauses" in args; args = [a for a in args if a != "--pauses"]
    for b in args: run_bin(b, pauses)
