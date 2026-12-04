# 2026-12-04-1 — E29–E36: inter-chip links and limit tests (board #1, rev A)

Pages: [E29](../../../docs/experiments/E29.md) QSPI, [E30](../../../docs/experiments/E30.md) LOGIC bus,
[E31](../../../docs/experiments/E31.md) I2C, [E32](../../../docs/experiments/E32.md) latency,
[E33](../../../docs/experiments/E33.md) power/reset/reflash, [E34](../../../docs/experiments/E34.md) CRC/AES/SM4/RNG,
[E35](../../../docs/experiments/E35.md) performance mode / V5F 480 MHz, [E36](../../../docs/experiments/E36.md) ADC stimulus.
Decisions D112–D116.

## Firmware, both chips

| chip | binary | build | used for |
|---|---|---|---|
| **RP2350** (supervisor) | `bin/rp417_rp.uf2` | `rp/` (pico-sdk 2.1), new `src/links.c` + `links.pio` | every experiment: QSPI/LOGIC PIO (pio2), I2C master, latency timer (pio1), power/reset timing |
| **CH32H417** main | `bin/rp417_ch32.bin` | `ch32/`, `make build` (×32: V5F 384 MHz, HCLK 96 MHz, RAMLOOPS 1) | E29–E34, E36, E35 baseline |
| CH32H417 | `bin/rp417_ch32_ramloops0.bin` | `make build RP417_RAMLOOPS=0` (built mid-session, before the QSPI fixes; same `lat` code) | E32 "handlers in flash" rows |
| CH32H417 | `bin/rp417_ch32_mul40_vddk5_rl0.bin` | `make build RP417_PLL_MUL=40 RP417_VDDK=5 RP417_RAMLOOPS=0` | E35 performance mode, V5F 480 MHz |
| CH32H417 | `bin/rp417_ch32_mul40_rated_rl0.bin` | `make build RP417_PLL_MUL=40 RP417_ALLOW_OVERCLOCK=1 RP417_RAMLOOPS=0` | E35 rated LDO at 480 MHz (out of spec) |
| CH32H417 | `bin/rp417_ch32_mul32_vddk5.bin` | `make build RP417_VDDK=5` (settle loop 20 000 passes, since cut to 100) | E35: LDO_VDDK 5 accepted at ×32 |
| CH32H417 | `bin/rp417_ch32_mul40_hpre2.bin` | `make build RP417_PLL_MUL=40 RP417_HPRE=2 RP417_FPRE=2` | E35: **does not boot** (×40 + RAM loops, open) |

`bin/SHA256SUMS` lists them. Flash the CH32: `python3 -I fw/tools/wchuart.py flash <bin>`, then `pwr cycle` on the RP.

## Scripts and results

`scripts/links_lib.py` (board by USB identity, CH32 over CDC1) and one script per experiment (`links_qspi.py` E29,
`links_logic.py` E30, `links_i2c.py` E31, `links_latency.py` E32, `links_power.py` E33, `links_crypto.py` E34,
`links_perf.py` E35, `links_adcsq.py` E36). `results/` = the files they wrote (`docs/bench/2026-12-04-links/` also holds
`rail_on.csv`, `rail_off.csv`, `rail.png`). `perfmode.txt` = E21's `clockspec.py` on the ×32 build.
