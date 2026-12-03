# 2026-12-03-2 — USB3 on the 12 MHz crystal (E25)

| path | what |
|---|---|
| `ch32/`, `bin/rp417_ch32.bin` | main firmware with `usbsspll <r>` and `mco ss2` (E25b), default ×32 build |
| `usb3/src`, `usb3/build.sh` | patched WCH EVT CH372Device sources (as `fw/usb3/build.sh` generates them) |
| `bin/usb3_12m_ref<r>.bin` | `OUT=usb3_12m_ref<r> HSE_HZ=12000000 USB3_REFSEL=<r> fw/usb3/build.sh` (r = 0..7) |
| `bin/usb3_ch372.bin` | `fw/usb3/build.sh` default (HSE 25 MHz, REFSEL reset value) |
| `rp/`, `bin/rp417_rp.uf2` | RP firmware as on the board (unchanged) |
| `results.txt` | E25a sweep (`usb3test.py check`, `sweep`, `restore`), E25b `usb3test.py pll`, selftest after a power cycle |

Results: `docs/experiments/E25.md`.
