# 2026-12-02-6 — E5 SD as capture storage, E6 CH32 clock headroom (D83)

- **E5** (`scripts/sdstream.py`): 100 MB cyclic write streams over a 128 KB window at LBA 0x400 (saved in RAM, restored
  and checked after; the card's FAT32 starts at LBA 0x800 and is never touched). 0 errors. 32 KB writes: 3.9 ms at 24 MHz,
  2.77 ms at 48 MHz after CMD6. Worst write latency ≈ 150 ms (1–3 per 100 MB).
- **E6** (`scripts/clockspeed.py`): same tests with `bin/rp417_ch32.bin` (PLL ×16, HCLK 48 MHz), `bin/rp417_ch32_pllx32.bin`
  (96 MHz) and `bin/rp417_ch32_pllx40.bin` (120 MHz). All pass selftest; ADC1 1.71/3.42/4.28 MS/s; CMD6 high-speed SD only
  at ×16. Note: the dvpstream lines with 256-sample chunks show the polling limit (ROW_DONE events missed), not data errors.

Numbers: `results.txt`; facts: `fw/LEARNINGS.md`.
