#!/usr/bin/env python3
"""E13/E14 (D90): V5F core start + V3F/V5F code-fetch benchmarks over the RP CDC1 bridge.

1. V3F only (V5F stopped): ALU loop (xorshift, ~10 instructions) from flash and from RAM (.data), memory-sum loop,
   with FLASH enhanced read mode (ACTLR EHMOD) off and on.
2. `v5f start`, `v5f stat` (mcycle over a 100 ms SysTick gate = V5F clock), then the same loops on the V5F
   (flash, ITCM, shared RAM) via the shared-RAM mailbox; results must match the V3F's.
3. V5F mailbox polling paced (idle nops) to see whether it slows the V3F.
The V5F only starts once per CH32 reset: reflash or power-cycle the CH32 before rerunning part 1 without it.
Board found by USB identity (dvpcap.py helpers)."""
import sys, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import dvpcap as d
B = d.B

def line(cmd, tmo=4): return B(cmd, tmo).splitlines()[0]

print(line("ver"))
B("adcrun 5 0 0 4000 0 1")            # fills adc_buf (memory benchmark data)
print("== 1. V3F, V5F stopped")
for eh in (0, 1):
    print(" ", line(f"flashcfg ehmod {eh}"))
    for a in ("alu 20000", "ram 20000", "mem 2000"):
        print("   ", line(f"v5f bench {a}").split(" | ")[0])
print("== 2. V5F")
print(" ", line("v5f start")); print(" ", line("v5f stat"))
for a in ("alu 20000", "itcm 20000", "ram 20000", "mem 2000"):
    print("   ", line(f"v5f bench {a}"))
print("== 3. V5F mailbox polling load vs V3F speed")
for nops in (0, 0x100, 0x10000):
    print(" ", line(f"v5f idle {nops:x}"), "|", line("v5f stat"))
    for a in ("alu 20000", "mem 2000"): print("   ", line(f"v5f bench {a}"))
B("v5f idle 100")
