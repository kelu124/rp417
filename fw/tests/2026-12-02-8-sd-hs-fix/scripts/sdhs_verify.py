#!/usr/bin/env python3
"""D86 check: with rising-edge sampling in high-speed mode (`sdhs`) and the RST_LGC pulse before every read (`sd_read`), the very first
multi-block reads after the switch must be clean, and a verified write stream must pass, at every PLL build.
Usage: sdhs_verify.py <bin> [<bin> ...]  (flashed in turn over UART ISP; stream = sdstream.py, 10 MB at 24 and 48 MHz)"""
import subprocess, sys, time
sys.path.insert(0, __file__.rsplit("/", 1)[0])

for binf in sys.argv[1:]:
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### {binf.rsplit('/', 1)[-1]}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d
    d.con.reset_input_buffer(); d.br.reset_input_buffer()
    print(d.B("ver").splitlines()[0])
    for k in range(3):
        d.B("sdinit", 5); hs = d.B("sdhs", 5).splitlines()
        print(f"run {k}: {hs[-2] if len(hs) > 1 else hs}; {d.B('sdctl').splitlines()[0]}")
        for lba in ("800", "1000"):
            print(f"   first sdcheck {lba}:", d.B(f"sdcheck {lba} 40 20", 6).splitlines()[0])
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]
    s = subprocess.run([sys.executable, "-I", "fw/tools/bringup/sdstream.py", "0x5000", "24,48"], capture_output=True, text=True, timeout=600)
    print("sdstream 10 MB @24,48:", "\n   ".join(l for l in s.stdout.splitlines() if l.strip())[-1500:], s.stderr[-300:], flush=True)
