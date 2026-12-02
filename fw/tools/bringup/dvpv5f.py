#!/usr/bin/env python3
"""E17 (D95): the V5F as a real-time checker. The V3F streams the DVP (RP PIO counter, 10-bit, 75 MHz PCLK) into a
ring of 64 K samples (DVP_BUF_SAMPLES / chunk slots) and only re-arms; the V5F (started with `v5f start`) checks every
sample (+1 mod 1024) of every chunk as it arrives, from flash through its I-cache, reading shared RAM.
Runs: chunk 4096 .. 64 at 75 MHz for 2 s; lower rates; and a control that must fail (16-sample chunks: the V3F
re-arm cannot keep up at 75 MHz, E16, so the V5F must report bad samples).
Usage: dvpv5f.py [<bin>] (flashes the bin first if given). Board found by USB identity (dvpcap.py)."""
import subprocess, sys, time
if len(sys.argv) > 1:
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", sys.argv[1]], capture_output=True, text=True, timeout=180)
    print(f"#### {sys.argv[1]}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
sys.argv = sys.argv[:1]
sys.path.insert(0, __file__.rsplit("/", 1)[0])
import dvpcap as d
B, C = d.B, d.C

def ring(hz, chunk, ms=0x7d0):
    pclk = C(f"cnt run {hz}").splitlines()[0]
    C("hv 0 1"); time.sleep(0.02); d.br.reset_input_buffer()
    d.br.write(f"dvpv5f {chunk:x} {ms:x}\n".encode()); time.sleep(0.1)
    C("hv 0 0"); C("hv 1 0")
    r = d.q(d.br, "", ms / 1000 + 15, send=False).strip().splitlines()[0]
    C("hv 0 1")
    return pclk, r

print(B("ver").splitlines()[0])
print(B("v5f start").splitlines()[0]); print(B("v5f stat").splitlines()[0])
C("capsel rp"); B("dvppol 0")
for chunk in (0x1000, 0x400, 0x100, 0x80, 0x40):
    print(" ", ring(75e6, chunk)[1])
for hz in (37.5e6, 10e6):
    p, r = ring(hz, 0x400); print(f"  [{p}]", r)
print("## control: 16-sample chunks at 75 MHz (V3F re-arm too slow, E16): the V5F must see bad samples")
print(" ", ring(75e6, 0x10)[1])
C("cnt stop"); C("hv z")
print(B("v5f stat").splitlines()[0])
