# 2026-12-03-1 — clocks in spec, DVP ring split, V5F-run DVP, SD register order (E21–E24)

Final sources = commit ebffd43 (`ch32/`, `rp/` = committed RP sources of that time, unchanged `rp417_rp.uf2`).
`results.txt` = the final rerun of all four experiments on these sources (`final7.sh` sequence: `clockspec.py`,
`dvpsplit.py`, `dvpv5frun.py`, `sdgap.py --order`, `sdgap.py --pos`, selftest ×2).

| binary | build | used by |
|---|---|---|
| `rp417_ch32.bin` | default (×32, V3F 96 / V5F 384 MHz, flash SCK /2, RAM loops, WCH SD order) | E21–E24, board default |
| `rp417_ch32_mul40_hpre2_fpre2.bin` | `RP417_PLL_MUL=40 RP417_HPRE=2 RP417_FPRE=2` (V5F 240, V3F 120 MHz) | E21 |
| `rp417_ch32_mul24_fpre2.bin` | `RP417_PLL_MUL=24 RP417_FPRE=2` (V5F 288, V3F 144 MHz) | E21 |
| `rp417_ch32_mul26_fpre2.bin` | `RP417_PLL_MUL=26 RP417_FPRE=2` (V5F 312, V3F 156 MHz, flash /4) | E21, E22, E23 |
| `rp417_ch32_mul32_flash.bin` | `RP417_RAMLOOPS=0` | E24 |
| `rp417_ch32_mul16_flash.bin` | `RP417_PLL_MUL=16 RP417_RAMLOOPS=0` (HCLK 48 MHz) | E24 |
| `rp417_ch32_mul32_order0.bin` | `RP417_SD_WCHORDER=0` (old SD register order) | E24 |

Results: `docs/experiments/E21.md` … `E24.md`. Note: the selftest SWD check failed in the two closing runs (and for ×40);
SWIO is intermittent on rev A (E8), the same binary passed it earlier in the run.
