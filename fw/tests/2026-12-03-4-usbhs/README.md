# 2026-12-03-4 — CH32 USB2 high speed on J1 (E27)

| path | what |
|---|---|
| `rp/`, `ch32/`, `bin/rp417_rp.uf2`, `bin/rp417_ch32.bin` | main firmware pair on the board before and after the test (unchanged from 2026-12-03-3) |
| `bin/usbhs_ch372.bin` | WCH EVT USBHS CH372Device, V3F, HSE_VALUE 12 MHz, USBHS PLL from PLLCLK/8 with REFSEL 24 MHz written directly |
| `usbhs/build.sh`, `usbhs/src/` | the build script and the patched WCH sources it compiled |
| `scripts/usbhstest.py`, `scripts/usb3test.py` | the test (and the helper module it imports) |
| `scripts/60-rp417.rules` | udev rule for 1a86:5537 (installed by the user before runs 1 and 2) |
| `results.txt` | runs 0a (EVT REFSEL call: no enumeration), 0b (fixed, udev blocked), 1 and 2 (480 Mb/s, 0 errors) |

Results: `docs/experiments/E27.md`.
