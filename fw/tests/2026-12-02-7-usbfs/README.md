# 2026-12-02-7 — E9 CH32 USBFS on J2 (D85)

- CDC ACM test device (`ch32/usbfs_test.c`, ch32fun `fsusb` ported to the H41x), started with the console `usbfs on`.
- `scripts/usbfs.py`: off → gone in 0.25 s, on → enumerated in ≈ 1.05 s at 12 Mbps (J2 on a dock: bus 1-5.4.1).
- Bulk IN 525–530 kB/s, OUT 290–390 kB/s, 0 sequence errors; identical with `bin/rp417_ch32.bin` (HCLK 48 MHz) and
  `bin/rp417_ch32_pllx32.bin` (96 MHz) → not CPU-bound.

Numbers: `results.txt`; facts: `fw/LEARNINGS.md`.
