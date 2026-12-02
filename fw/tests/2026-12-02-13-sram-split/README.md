# 2026-12-02-13 — E20: shared SRAM split by 128 KB block (D98)

Board #1 (rev A, 12 MHz crystals), RP on the direct PC port, RP PIO counter on the CH32 DVP at 75 MHz.
Page: `docs/experiments/E20.md`. Learnings: `fw/LEARNINGS.md` (2026-12-02, E20).

All CH32 binaries come from the sources in `ch32/` (incl. `rp417_sram_split.ld`); only the build flags differ.

| binary | `make build` flags | layout |
|---|---|---|
| `rp417_ch32.bin` = `rp417_ch32_mul32_split1.bin` | default (×32, FPRE 4, split) | split; left on the board |
| `rp417_ch32_mul32_split0.bin` | `RP417_SRAM_SPLIT=0` | ch32fun single region (dvp_buf 0x2010b5e0, mailbox 0x20143740) |
| `rp417_ch32_mul26_fpre2_split1.bin` | `RP417_PLL_MUL=26 RP417_FPRE=2` | split, V3F 156 MHz |
| `rp417_ch32_mul26_fpre2_split0.bin` | `RP417_PLL_MUL=26 RP417_FPRE=2 RP417_SRAM_SPLIT=0` | single region, V3F 156 MHz |
| `rp417_rp.uf2` | fw/rp, unchanged | |

`results.txt`: `sramsplit.py` on the four binaries (split0 then split1 at each clock), then the final selftest on
`rp417_ch32.bin`: 0 failures, then 1 failure (the intermittent SWD probe, rev B item 2). SD writes only in the LBA
0x400–0x4FF window, saved and restored (`restore ok`).
