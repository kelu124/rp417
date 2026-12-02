# 2026-12-02 — CH32 ADC1 and HSADC speed (D79)

- **Firmware:** CH32 `adcrun` (ADC1 continuous, CPU or DMA via DMAMUX request 120), `adcdump`, `hsrun` (HSADC DMA);
  RP `sq` (PWM square wave on HSYNC/VSYNC → CH32 PA4/PA5 = ADC_IN4/5, 33 Ω).
- **Run:** `python3 -I scripts/adcspeed.py` → `results.txt`.
- **Results:**
  - ADC1 at 24 MHz (HCLK 48 MHz / 2, the maximum from HCLK): 1.714 MS/s at 1.5 + 12.5 cycles, every sample-time code
    at its theoretical rate. A full-scale step settles in 1 sample. A square wave up to 800 kHz keeps the full swing.
  - ADC1 noise on PC0 (≈ 5 kΩ source): sd 1.2 LSB with the input buffer on, 28.6 LSB with it off.
  - CPU polling tops out at about 360 kS/s, so use DMA.
  - HSADC at 96 MHz (PLL_CLK 192 / 2): 19.1 MS/s, 5 clocks per conversion. At 192 MHz (out of spec) it runs at 38 MS/s
    but returns garbage.
  - HSADC noise on PC0: sd 8–9 LSB (10-bit) at every clock, because of the source impedance. PC2 driven as an output
    reads 1015–1023 when high and 0 when low.
