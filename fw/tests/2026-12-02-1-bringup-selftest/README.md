# 2026-12-02 — board #1 bring-up and selftest

- **Firmware:** commit 628a21a (fw v0.1 + D72 12 MHz HSE default + RP `swd rd/raw/t`). Binaries rebuilt from that commit on
  2026-12-02, so the `ver` date string is the rebuild time; the code is the same.
- **Board:** #1, RP chip ID 12A716003B085081, CH32 UID 74-39-16-64-7F-9C-09-3A, as-built 12 MHz crystals.
- **Run:** `picotool load` of the RP, CH32 over UART ISP (`scripts/wchuart.py flash`), console `selftest`.
- **Results:** selftest 11/11 PASS: VSYS 5.06–5.13 V, rail off 0.26 V / on 3.1–3.3 V, CH32 UART ping, MCO = HSE 12.000 MHz,
  LOGIC0..7 both ways, HSYNC/VSYNC, MARK, Si5351 on I2C0, SDI probe. Details: `/TODO.md` bring-up table, D72/D73.
