# 2026-12-02 — microSD, card detect, feature tests

- **Firmware:** commit 5ed38cf (`fw/ch32/sd.c` read + write, `sdinit` card-detect check; CH32 `cap`, `capstat`, `fcnt`,
  `adc`; RP `cnt`, Si5351 at 12 MHz D76). Rebuilt from that commit on 2026-12-02.
- **Run:** `scripts/chsd.py sdinit "sdrd 0" "sdcheck …" "sdbench …" "sdwtest 400 400 40"`, `scripts/features.py`.
- **Results:**
  - SD (D75/D77): SDHC 29.8 GB, 4-bit, 24 MHz. Reads 7.4 MB/s (16-block chunks), 0 differences between two reads.
    Writes 8.1 MB/s (64-block chunks), verified and restored in LBA 0x400–0x7FF.
  - SD_CD reads 0 with a card in and 1 without.
  - Si5351 CLK1 → CH32 TIM8_ETR correct from 1 to 100 MHz (+28 to +80 ppm).
  - RP counter → DVP D0–D9 + PCLK: 26 patterns, bit-exact.
  - ADC1 PC0 = 1.652 V.
