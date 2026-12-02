# 2026-12-02-5 — E3 DAC → ADC loopback, E4 crystals and die temperature (D82)

- **E3** (`scripts/dacadc.py`): DAC1/DAC2 on PA4/PA5 → ADC_IN4/IN5, RP HSYNC/VSYNC released (`hv off` or `hv z`).
  Full 4096-code ramps, 16 readings per code; raw per-code means in `dacadc_raw.txt` (pad, DAC, buffer-off flag, 4096 values).
  Unbuffered: INL ±1–3 LSB (128-code means); buffered: ±10 LSB bow, run-dependent. ADC1 calibration is bimodal (≈ 15 LSB).
- **E4** (`scripts/clocks_ts.py`): HSE −27.5 ppm and Si5351 −4.6 ppm vs the RP crystal, closure 0.4 ppm; RP `freq` needs
  ≥ 1 s gates. Die 34 °C idle (DS typical constants), VREFINT 1.197 V.

Details and numbers: `results.txt`, `fw/LEARNINGS.md`.
