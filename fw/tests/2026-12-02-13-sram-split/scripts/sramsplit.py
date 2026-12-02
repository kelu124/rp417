#!/usr/bin/env python3
"""E20 (D98): shared SRAM split by 128 KB block (rp417_sram_split.ld) vs ch32fun's single region, same source
(`RP417_SRAM_SPLIT=1/0`). For each CH32 binary given (flashed first):
  1. DVP at 75 MHz (RP counter) with the V5F stopped: `dvpstream` 2 s with shrinking chunks (V3F re-arm vs DMA);
  2. V5F started: `dvpv5f` (V5F checks every sample) with shrinking chunks: bad samples, V5F load;
  3. V3F RAM loop with the V5F polling its mailbox flat out (`v5f idle 0`);
  4. the moved buffers still work: ADC1 DMA + dual ADC (adc_buf), SD check + verified write stream (sd_buf, `first`,
     window saved in dvp_buf and restored; LBA 0x400 window only, never the FAT32 from 0x800), DVP capture (dummy).
Usage: sramsplit.py <bin> [<bin> ...]. Board found by USB identity (dvpcap.py)."""
import subprocess, sys, time

def run_bin(binf):
    r = subprocess.run([sys.executable, "-I", "fw/tools/wchuart.py", "flash", binf], capture_output=True, text=True, timeout=180)
    print(f"#### {binf}: flash -> {r.stdout.strip().splitlines()[-1] if r.stdout.strip() else r.stderr[-200:]}", flush=True)
    time.sleep(1)
    import dvpcap as d
    d.br.reset_input_buffer()
    B, C = d.B, d.C
    def ring(hz, chunk, ms=0x7d0):
        C(f"cnt run {hz}"); C("hv 0 1"); time.sleep(0.02); d.br.reset_input_buffer()
        d.br.write(f"dvpv5f {chunk:x} {ms:x}\n".encode()); time.sleep(0.1)
        C("hv 0 0"); C("hv 1 0")
        out = d.q(d.br, "", ms / 1000 + 15, send=False).strip().splitlines()[0]
        C("hv 0 1"); return out
    print(B("ver").splitlines()[0])
    C("capsel rp"); B("dvppol 0")
    print("## 1. dvpstream 75 MHz, V5F stopped")
    for chunk in (0x40, 0x20, 0x10):
        print(" ", d.stream(75e6, chunk, 0x7d0)[1])
    print("## 2. dvpv5f 75 MHz, V5F checks every sample")
    print(" ", B("v5f start").splitlines()[0])
    for chunk in (0x80, 0x40, 0x20):
        print(" ", ring(75e6, chunk))
    C("cnt stop"); C("hv z")
    print("## 3. V3F RAM loop, V5F polling its mailbox flat out")
    print(" ", B("v5f idle 0").splitlines()[0], "|", B("v5f bench ram 20000").splitlines()[0][:52])
    B("v5f idle 64")
    print("## 4. moved buffers")
    print(" ", B("adcrun a 0 0 4000 0 1", 5).splitlines()[0][:110])
    print(" ", B("adcdual a 1 0 4000 8", 5).splitlines()[0][:110])
    print(" ", B("sdinit", 5).splitlines()[-2])
    print(" ", B("sdcheck 800 80 40", 10).splitlines()[0])
    print(" ", B("sdstream 400 100 40 2000", 60).splitlines()[0])
    C("capsel rp"); B("dvppol 0")
    print(" ", d.run(75e6, 0x400, 0x40)[1][:150])
    C("cnt stop"); C("hv z")
    d.con.close(); d.br.close(); del sys.modules["dvpcap"]

if __name__ == "__main__":
    args = sys.argv[1:]; sys.argv = sys.argv[:1]
    for b in args: run_bin(b)
