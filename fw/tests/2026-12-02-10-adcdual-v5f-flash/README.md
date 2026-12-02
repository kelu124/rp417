# 2026-12-02-10 — E12 dual ADC, E13 V5F core, E14 V3F flash vs RAM, D91 SD CMD6 fix

Firmware commit 678b68d (CH32 PLL ×32, HCLK 96 MHz, FLASH enhanced read on, USB ISR in RAM). Results: `results.txt`.

- **E12 (D89):** `adcdual` → 11.43 MS/s evenly spaced (80 MHz, 1.5 cycles); order verified; noise as E11.
- **E13 (D90):** V5F at 384 MHz, 106× the V3F on flash code; cores don't slow each other.
- **E14 (D90):** V3F loop 262 ms from flash vs 17.8 ms from RAM (×14.8); USB IN 880 kB/s, OUT 775 kB/s with the ISR in RAM.
- **D91:** `sd_cmd6` re-armed a 512-byte transfer and overwrote 448 bytes of RAM per `sdhs`; fixed.

Pages: `docs/experiments/E12.md`, `E13.md`, `E14.md`.
