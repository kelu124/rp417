# Firmware used for each bench test (D78)

One folder per test session: `rp/` and `ch32/` sources, `bin/rp417_rp.uf2` + `bin/rp417_ch32.bin` (with SHA256SUMS),
the host scripts in `scripts/`, `COMMIT` = the commit the sources come from, and a README with what was run and what
came out. Make a new one with `fw/tests/archive.sh <date-n-name> <commit> [tree] [scripts...]` after each test session.

Flash a pair: `picotool load -v -x --ser <rp chip id> bin/rp417_rp.uf2` (RP in BOOTSEL: console `bootsel`), then
`python3 -I fw/tools/wchuart.py flash bin/rp417_ch32.bin` (CH32 over UART ISP via CDC1, D73).
The sources reference `projects/tools/ch32fun` and `~/projets/pico-sdk`: to rebuild, check out `COMMIT` instead.

| Folder | Commit | Tests | Results |
|---|---|---|---|
| `2026-12-02-1-bringup-selftest` | 628a21a | `selftest`, UART ISP flashing (D73), 12 MHz HSE (D72) | 11/11 PASS |
| `2026-12-02-2-sd-features` | 5ed38cf | SD read/write (D75/D77), card detect, Si5351 → capture path, counter → DVP pins, CH32 ADC (`features.py`) | all PASS |
| `2026-12-02-3-adc-hsadc-speed` | 118ba79 | ADC1 + HSADC speed, step response, noise (`adcspeed.py`, D79) | `results.txt` |
| `2026-12-02-4-dvp-gapless` | 05e0380 | E1: RP counter → DVP gapless capture 1–75 MS/s (`dvpcap.py`, D81) | 0 errors, `results.txt` |
| `2026-12-02-5-dac-adc-clocks` | 0e9e9ba | E3 DAC → ADC loopback, ADC calibration; E4 crystal triangle, temperature/VREFINT (`dacadc.py`, `clocks_ts.py`, D82) | `results.txt` |
| `2026-12-02-6-sd-stream-clocks` | 72fe197 | E5 SD 100 MB streams, CMD6; E6 HCLK 48/96/120 MHz (3 CH32 bins) (`sdstream.py`, `clockspeed.py`, D83) | `results.txt` |
| `2026-12-02-7-usbfs` | 1fb87fe | E9: CH32 USBFS CDC device on J2, enumeration + bulk IN/OUT at HCLK 48/96 MHz (`usbfs.py`, D85) | 0 errors, `results.txt` |
| `2026-12-02-8-sd-hs-fix` | 09767ad | D86: SD 48 MHz high-speed at HCLK 48/96/120 MHz, timing sweep, read-length fix (`sdtune.py`, `sdhs_verify.py`) | 0 errors after fix, `results.txt` |
| `2026-12-02-9-adc-5msps` | 3d0a9da | E11: ADC1 5 MS/s from the USBHS PLL, rate two ways, DC noise vs clock source (`adc5m.py`, D87); first PLL ×32 default build | `results.txt` |
| `2026-12-02-10-adcdual-v5f-flash` | 678b68d | E12 dual ADC 11.43 MS/s (D89), E13 V5F core, E14 V3F flash vs RAM ×15 + USB ISR in RAM (D90), SD CMD6 stray-transfer fix (D91) (`adcdual.py`, `v5fbench.py`, `usbfs.py`, `sdstream.py`) | all pass, `results.txt` |
| `2026-12-02-11-usbfs-direct` | 41fbb9f | E15: USBFS with J2 on a direct port, device-side IN timing, EP3 ping-pong (`usbfs.py`, D92) | OUT 1020 kB/s, IN host-limited, `results.txt` |
| `2026-12-02-12-ramloops-v5f-156mhz` | 8ae7778 | E16 V3F loops flash vs RAM (D94), E17 V5F DVP checker (D95), E18 SD first read (D96), E19 V3F 156 MHz (D97); 10 CH32 variant bins (`ramloops.py`, `dvpv5f.py`, `sdfirst.py`, `v5fload.py`, `clockspeed.py`, `v5fbench.py`) | all pass (ADC poll 4.7 MS/s, DVP 32-sample chunks, V5F checks 75 MS/s), `results.txt` |
| `2026-12-02-13-sram-split` | 410f7e0 | E20 SRAM split by 128 KB block vs single region (D98), ×32 and ×26/FPRE 2 (`sramsplit.py`) | split: DVP 32-sample chunks at 96 MHz, V5F-checked 32-sample chunks at 156 MHz; `results.txt` |
| `2026-12-03-1-clocks-v5fdvp-sdorder` | ebffd43 | E21 clock builds in DS/RM limits (D99), E22 DVP ring split (D100), E23 V5F-run DVP ring (D102), E24 SD register order (D101); 7 CH32 bins (`clockspec.py`, `dvpsplit.py`, `dvpv5frun.py`, `sdgap.py`) | ×24 = 144 MHz in spec, split −6 pts max, V5F runs DVP at 64-sample chunks, SD first read 0/360 wrong; `results.txt` |
| `2026-12-03-2-usb3-12mhz` | fced7cb | E25 USB3 on the 12 MHz HSE (D103): WCH CH372Device with every USBSSPLL_REFSEL, USBSS_PLL measured on MCO (`usb3test.py`, `fw/usb3/build.sh`) | USBSS_PLL = 125 × 12/ref MHz, lock flag set, no enumeration; `results.txt` |
| `2026-12-03-3-cdc1-sdwrite` | d6088cc | E26 (D104): RP CDC1-baud fix flashed + selftest at 115200; SD first write in both register orders (`sdwfirst.py`, 2 CH32 bins); SD 24 vs 48 MHz | selftest 11/11 with host at 921600; 0/192 first writes wrong per order; 48 MHz +49 % read / +52 % write; `results.txt` |
| `2026-12-03-4-usbhs` | f4cc9c0 | E27 USB2 HS on J1 (D105): WCH USBHS CH372Device with PLLCFGR2 written directly (`usbhstest.py`, `fw/usbhs/build.sh`), main pair unchanged from E26 | 480 Mb/s, 0 wrong in 2 × 12 MiB, 12–16 MB/s ping-pong; `results.txt` |
| `2026-12-03-5-dvpusb` | 877259e | E28 (D107): RP counter → DVP → USB2 HS stream (`dvpusb.py`, `fw/usbhs` `APP=stream`), aligned / 16-byte-off / 384 KB-ring builds; main pair unchanged | 20.5 MS/s (41.0 MB/s) 0 wrong; USB alone 42.7 MB/s; misaligned ring loses 16 B per pass; `results.txt` |
| `2026-12-03-6-streamsuite` | 803b21c | E28 suite (D109): both chips' firmware (RP `rp/` + uf2, CH32 stream `usbhs/` + 384 KB default, ring256k and ofs16 variants, main), pytest suite `streamtest/`, `results/` | 37/37 pass; 20 MS/s for 30 s clean, 21.5 MS/s peak, USB alone 44 MB/s |
| `2026-12-04-1-links` | dcfabf0 | E29–E36 (D112–D116): QSPI, LOGIC, I2C links, latency, power/reset/reflash soak, CRC/AES/SM4/RNG, LDO performance mode + V5F 480 MHz, RP square wave → ADC; 6 CH32 bins (`links_*.py`) | QSPI 48/32 MHz 0 errors, I2C 1 MHz with STOP 0 errors, Stop wake 21.8 µs, 200 power cycles clean, RNG ~800 distinct words/2048, V5F 480 MHz clean; `results/` |
| `2026-12-04-2-x40fix` | this commit | E37 (D117): flash SCK set before SystemInit; ×40 before/after binaries (`links_perf.py`) | ×40 + RAM loops 50/50 boots, V5F 480 MHz 2 min 0 errors; `results/perf.txt` |

Learnings from these runs: `fw/LEARNINGS.md`.
