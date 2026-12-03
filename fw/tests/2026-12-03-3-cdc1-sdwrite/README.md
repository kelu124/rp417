# 2026-12-03-3 — RP CDC1 baud fix on the board, SD first-write order, SD high speed (E26)

| path | what |
|---|---|
| `rp/`, `bin/rp417_rp.uf2` | RP firmware flashed this session: CDC1 host baud kept across CH32 power-on (chlink.c), selftest talks at 115200 and gives the host baud back (console.c) |
| `ch32/`, `bin/rp417_ch32.bin` | main firmware with `sdwfirst` and the `RP417_SD_WORDER` switch, default build (= `ch32_sd_worder0.bin`) |
| `bin/ch32_sd_worder0.bin` | `make build` (sd_write: DMA_BEG1 before BLOCK_CFG, as before) |
| `bin/ch32_sd_worder1.bin` | `make build RP417_SD_WORDER=1` (sd_write in WCH EVT SD_WriteBlock order, DMA address last) |
| `scripts/sdwfirst.py` | E26b A/B: first write after init, 1/8/64 blocks, LBA 0x400 and 0x5a0, 32 rounds, + regression |
| `results.txt` | E26a CDC1/selftest, E26b `sdwfirst.py`, E26c 24 MHz vs CMD6 48 MHz |

Results: `docs/experiments/E26.md`.
