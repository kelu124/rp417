# 2026-12-02-9 — E11 ADC1 at 5 MS/s (D87), first build with the PLL ×32 default

- ADC clock = USBHS PLL / 6 = 80 MHz, 3.5-cycle sampling: 4.996 MS/s (SysTick) / 4.999 MS/s (RP 100 kHz square wave).
  Every USBHS setting within 0.1 % of f_ADC / (smp + 12.5); up to 5.71 MS/s at 1.5 cycles.
- DC noise with the USBHS-PLL clock: sd 3–9 LSB at every sample time; HCLK/2 at 7.5 cycles: 0.5 LSB.
- Unbuffered DAC + ADC buffer off at 5 MS/s: errors up to 365 LSB (source impedance vs 44 ns sampling).

Numbers: `results.txt`; facts: `fw/LEARNINGS.md`.
