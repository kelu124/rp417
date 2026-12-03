#!/usr/bin/env python3
"""E21 (D99): clock builds inside the datasheet/RM limits, and the flash interface clock.
For each CH32 binary given (name holds mul<N>; flashed first):
  1. `ver`, `v5f start` + `v5f stat`: the V5F clock measured with mcycle against SysTick must match PLL / HPRE;
  2. for each flash SCK_CFG in SCKS (0 = HCLK, 1 = HCLK/2, 2 = HCLK/4; RM V1.8 46.4.1): `flashsum` of the image
     (data reads through the flash interface, loop in RAM) N times, compared with the host's FNV-1a of the .bin;
     `v5f bench alu` (V3F code from flash) and `v5f bench ram` for speed. SCK 0 above 75 MHz HCLK is outside the RM
     recommendation: tried last; if the CH32 stops answering it is reset over UART ISP and the result logged.
  3. then clockspeed.py's suite on the same binary (selftest, SD incl. CMD6, ADC, HSADC, DVP, temperature).
Usage: clockspec.py <bin> [<bin> ...]. Board found by USB identity (dvpcap.py)."""
import os, re, subprocess, sys, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

def fnv(data):
    h = 2166136261
    for i in range(0, len(data) // 4 * 4, 4):
        h = ((h ^ int.from_bytes(data[i:i + 4], "little")) * 16777619) & 0xffffffff
    return h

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
    data = open(binf, "rb").read(); n = len(data) // 4 * 4; want = fnv(data)
    print(f"#### {binf}: flash -> {wch('flash', binf)}; host fnv {want:08x} over {n} bytes", flush=True); time.sleep(1)
    def part1(d):
        B = d.B
        print(B("ver").splitlines()[0])
        print(" ", B("v5f start").splitlines()[0]); time.sleep(0.2)
        print(" ", B("v5f stat").splitlines()[0])
        default = re.search(r"actlr ([0-9a-f]+)", B("flashcfg").splitlines()[0]).group(1)
        return int(default, 16) & 3
    dflt = session(part1)
    for sck in (2, 1, 0):
        def part2(d, sck=sck):
            B = d.B
            r = B(f"flashcfg sck {sck}", 3)
            if not r: return False
            s = B(f"flashsum {n:x} 20", 10)
            if not s: return False
            h = int(re.search(r"fnv ([0-9a-f]+)", s).group(1), 16)
            print(f"  sck {sck}{' (build default)' if sck == dflt else ''}: {s.splitlines()[0]} -> "
                  f"{'MATCH' if h == want else 'MISMATCH'}")
            print(f"     V3F flash loop: {B('v5f bench alu 20000', 5).splitlines()[0][:60]} | RAM loop: "
                  f"{B('v5f bench ram 20000', 5).splitlines()[0][:60]}")
            B(f"flashcfg sck {dflt}")
            return True
        if not session(part2):
            print(f"  sck {sck}: NO ANSWER (V3F code from flash fails at this clock); reset over UART ISP: {wch('reset')}")
            time.sleep(1)
    subprocess.run([sys.executable, "-u", os.path.join(os.path.dirname(os.path.abspath(__file__)), "clockspeed.py"), binf])

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    for b in args: run_bin(b)
