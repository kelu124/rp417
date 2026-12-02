# 2026-12-02-4 — E1: gapless DVP capture (D81)

RP PIO counter (`cnt run <hz>`, D0–D9 + PCLK on GPIO20–30) → capture switch (`capsel rp`) → CH32 DVP, 10-bit JPEG
mode, DMA ping-pong. Script: `scripts/dvpcap.py` (sweep of linear 64 K captures; `stream()` for sustained runs).

Results (`results.txt`): bit-exact 64 K captures from 1 to 75 MHz (all chunk sizes up to 37.5 MHz; at 75 MHz chunks
≥ 1024: 256-sample chunks are too short for the polling re-point loop). 2 s streams at 10 / 37.5 / 50 / 75 MS/s with
512 / 1024 / 4096-sample chunks: 0 bad chunks, no FIFO overflow. Sync sequence: `hv 0 1`, arm, `hv 0 0`, `hv 1 0`.
