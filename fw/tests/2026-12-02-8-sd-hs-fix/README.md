# 2026-12-02-8 — SD 48 MHz high-speed at every CH32 clock (D86)

- Before (`bin/before-fix/`): 48 MHz high-speed after CMD6 failed at PLL ×32/×40 (D83).
- Sweep (`scripts/sdtune.py`): falling-edge sampling is the failing setting; TUNE delays irrelevant.
- ⚠️ In `results.txt` section 1 (first sweep run) the PASS/FAIL column is wrong (substring test): the two ×16 rows marked
  PASS show 470 bad bytes, so nothing passed in that run. Section 2 is the valid sweep.
- Found on the way: in high-speed mode the first read of a new length after a multi-block read returns wrong data
  (no flag) or fails (0x8080). Fix: `CONTROL.RST_LGC` pulse before every read (`ch32/sd.c`).
- Final firmware (`bin/rp417_ch32.bin` ×16, `_pllx32`, `_pllx40`): 72/72 mixed-length reads clean, 10 MB verified write
  streams at 24 and 48 MHz on all three (`scripts/sdhs_verify.py`). 48 MHz reads 11.5–12.0 MB/s.

Numbers: `results.txt`; facts: `fw/LEARNINGS.md`.
