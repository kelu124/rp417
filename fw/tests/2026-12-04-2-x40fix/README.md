# 2026-12-04-2 — E37: ×40 boot hang = flash clock out of spec during SystemInit (fixed)

Page: [E37](../../../docs/experiments/E37.md). Decision D117. RP firmware unchanged from `2026-12-04-1-links`.

| chip | binary | build | result |
|---|---|---|---|
| CH32 main | `bin/rp417_ch32.bin` | `make build` (×32), SCK set before SystemInit | boots, left on board #1 |
| CH32 | `bin/rp417_ch32_mul40_vddk5_fixed.bin` | `make build RP417_PLL_MUL=40 RP417_VDDK=5` (RAM loops on) | 50/50 boots, 2 min soak at V5F 480 MHz 0 errors |
| CH32 | `bin/rp417_ch32_mul40_hpre2_fixed.bin` | `make build RP417_PLL_MUL=40 RP417_HPRE=2 RP417_FPRE=2` | boots |
| CH32, before | `bin/rp417_ch32_mul40_hpre2_before_hangs.bin` | same, source before the fix (E35) | hangs before the first print |
| CH32, before | `bin/rp417_ch32_mul40_vddk5_rl0_before.bin` | E35 workaround `RP417_RAMLOOPS=0` | boots |

`results/perf.txt`: soak and the 50-cycle boot count. Scripts: `links_perf.py`, `links_lib.py`.
