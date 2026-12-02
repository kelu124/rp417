# 2026-12-02-12 — E16–E19: RAM loops, V5F DVP checker, SD first read, V3F 156 MHz

Board #1 (rev A, 12 MHz crystals), RP on the direct PC port, CH32 J2 not connected. Decisions D93–D97.
Pages: `docs/experiments/E16.md` … `E19.md`. Learnings: `fw/LEARNINGS.md` (2026-12-02, E16–E19).

## Binaries (`bin/`, SHA256SUMS)

All CH32 binaries come from the sources in `ch32/` with the build flags below. The only source difference:
`*_mboxdata.bin` were built with `ch32/v5f.c.mboxdata` (V5F mailbox initialised → `.data`, same 128 KB SRAM block as the
V3F RAM code); `*_mboxbss.bin` and `rp417_ch32.bin` with the final `ch32/v5f.c` (mailbox in `.bss`). The mailbox only
matters once the V5F is started (E17, E19 `v5fbench`/`v5fload`); E16 and E18 never start it.

| binary | `make build` flags | used for |
|---|---|---|
| `rp417_ch32.bin` = `rp417_ch32_mul32_mboxbss.bin` | (default: ×32, FPRE 4, RAM loops, RST_LGC) | left on the board; final selftest; v5fload/dvpv5f (mailbox in `.bss`) |
| `rp417_ch32_mul26_fpre2_mboxbss.bin` | `RP417_PLL_MUL=26 RP417_FPRE=2` | E19 v5fload/dvpv5f, mailbox in `.bss` |
| `rp417_ch32_mul32_mboxdata.bin` | default | E16 (RAM), E17, E18, E19 reference |
| `rp417_ch32_mul32_ramloops0_mboxdata.bin` | `RP417_RAMLOOPS=0` | E16 (flash) |
| `rp417_ch32_mul26_fpre2_mboxdata.bin` | `RP417_PLL_MUL=26 RP417_FPRE=2` | E16/E17/E19 at 156 MHz |
| `rp417_ch32_mul32_norstlgc_mboxdata.bin` | `RP417_SD_RSTLGC=0` | E18 |
| `rp417_ch32_mul32_flash_norstlgc_mboxdata.bin` | `RP417_RAMLOOPS=0 RP417_SD_RSTLGC=0` | E18 |
| `rp417_ch32_mul16_ram_norstlgc_mboxdata.bin` | `RP417_PLL_MUL=16 RP417_SD_RSTLGC=0` | E18 |
| `rp417_ch32_mul16_flash_norstlgc_mboxdata.bin` | `RP417_PLL_MUL=16 RP417_RAMLOOPS=0 RP417_SD_RSTLGC=0` | E18 (original B2 conditions) |
| `rp417_ch32_mul16_flash_rstlgc_mboxdata.bin` | `RP417_PLL_MUL=16 RP417_RAMLOOPS=0` | E18 |
| `rp417_rp.uf2` | fw/rp, unchanged | RP supervisor |

In `results.txt` the binaries appear under their scratch names: `rp417_ch32_<variant>.bin` = `<variant>_mboxdata.bin`
here, `rp417_ch32_<variant>_mboxbss.bin` = same name here.

## Results (`results.txt`)

1. Suite (`ramloops.py`, `dvpv5f.py` ×2, `sdfirst.py` ×6 builds, `clockspeed.py` + `v5fbench.py` at 156 and 96 MHz).
2. `v5fload.py` on the `.data`-mailbox builds: V3F RAM loop 1.66× (156 MHz) / 2.1× (96 MHz) slower while the V5F polls.
3. `v5fload.py` + `dvpv5f.py` on the `.bss`-mailbox builds: no slowdown at any polling rate; the 0-nop lock-up remains.
4. Final selftest on `rp417_ch32.bin`: 11/11 twice (the ×32 run in step 1 had one intermittent SWD-probe FAIL, rev B item 2).

Writes only to the LBA 0x400–0x4FF window, saved and restored by the CH32 (`restore ok` in every `sdstream` line).
