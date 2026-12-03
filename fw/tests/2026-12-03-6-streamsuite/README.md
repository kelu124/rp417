# 2026-12-03-6 — E28 transfer suite: RP counter → CH32 DVP → USB2 HS → PC (37/37 pass)

Everything needed to rebuild, flash and rerun the E28 streaming test. The suite itself is `streamtest/` (pytest, every
sample checked); `results/` holds its output.

## Firmware, both chips

| chip | role | sources | binary |
|---|---|---|---|
| **RP2350** (supervisor) | PIO counter on D0..D9 + PCLK (`cnt run <hz>`), HSYNC/VSYNC (`hv`), capture switch (`capsel rp`), USB switch (`usbsel usb`), CH32 power and UART ISP bridge, edge counter (`freq 30`) | `rp/` (pico-sdk project: `CMakeLists.txt`, `src/`, `boards/`, `funprog/`) | `bin/rp417_rp.uf2` (the build on the board, flashed in E26) |
| **CH32H417** (under test) | stream firmware: WCH USBHS stack + `stream.c`, DVP 10-bit → 384 KB ring → EP1 IN burst mode, commands `G`/`D` with run ids | `usbhs/build.sh`, `usbhs/stream.c`, `usbhs/src/` (patched WCH EVT sources as compiled) | `bin/usbhs_stream.bin` (default: ring 384 KB, 32-byte aligned) |
| CH32H417, variants | A/B builds | same, `CFLAGS_EXTRA` | `bin/usbhs_stream_ring256k.bin` (`-DRING_BYTES=262144`, the first E28 default), `bin/usbhs_stream_ofs16.bin` (`-DRP417_RING_OFS=16`, ring 16 B off a 32 B boundary) |
| CH32H417, main | flashed back by the suite at the end | `ch32/` | `bin/rp417_ch32.bin` |

`bin/SHA256SUMS` lists all five. Rebuild the CH32 stream firmware: `APP=stream fw/usbhs/build.sh` (WCH EVT clone from
`projects/clone.sh`, stock `riscv-none-elf-gcc`; `SOURCE_DATE_EPOCH` pins the build date). Flash: `wchuart.py flash
<bin>` (the suite does it).

## Test suite and tools

| path | what |
|---|---|
| `streamtest/README.md` | setup, how to run, every test and its pass criterion, the command protocol |
| `streamtest/conftest.py`, `streamtest/test_stream.py` | the pytest suite (37 tests: link, RP counter, USB ceiling, DVP rates, max rate, chunk/burst sizes, overrun, restart, 30 s endurance, bad commands, alignment A/B) |
| `scripts/dvpusb.py` | the library the suite uses (reader, per-sample check, runs) and a command-line sweep |
| `scripts/usb3test.py`, `scripts/dvpcap.py`, `scripts/wchuart.py` | board access by USB identity, CH32 flashing |
| `scripts/60-rp417.rules` | udev rule for 1a86:5537 |

## Results

| path | what |
|---|---|
| `results/summary.md`, `results/results.json` | the final run: 37 passed in 7 min 40 s, every number |
| `results/pytest.log` | its full pytest output |
| `results/endurance_30s.txt` | 30 s runs that set the 384 KB default (256 KB: 19.5 MS/s held, 20 MS/s overran after ~20 s) |
| `results/suite_history.txt` | the two earlier suite runs and what they exposed |

Page: `docs/experiments/E28.md`.
