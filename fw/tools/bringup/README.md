# Board #1 bring-up scripts (2026-12-02)

One-off experiments from the first rev A board, kept as a record so they can be re-run on board #2 or after a rework.
The flasher itself is `../wchuart.py` (D73); the console helper is `../rp417con.py`. All scripts find the board by USB
identity (1209:0001 "rp417 supervisor": interface 0 = console, 2 = CDC1 CH32 bridge). They need `pyserial`; `ispid.py`
also needs `pyusb`. Run with `python3 -I`.

| Script | What it showed |
|---|---|
| `ispid.py` | J2 USB ISP on a blank chip: `1a86:55e0`, device_type 0x28, chip_id 0x71, BTVER 2.40, UID |
| `uartisp.py` | the same identity over UART ISP through CDC1, 0.43 s after `pwr cycle` |
| `sniff.py` | CH32 app UART only answers at 57600 when built for 115200 → clock is 48/100 of the assumed one |
| `chq.py` | MCO survey: HSI 25.10 MHz, **HSE 12.000 MHz**, PLL/2 ≈ 42 MHz → 12 MHz crystal on Y2 (D72) |
| `t1.py` … `t5.py` | SDI over SWIO: only the first session after a CH32 power cycle is reliable; not explained by the mux release alone (`/TODO.md` item 2) |
| `chsd.py` | sends CH32 commands over CDC1 and waits for `ok`/`err` (SD bring-up: `sdinit`, `sdrd`, `sdcheck`, `sdbench`, D75) |
| `features.py` | feature tests: Si5351 CLK1 → CH32 TIM8_ETR 1–100 MHz, RP counter → DVP pins (26 patterns), CH32 ADC1. All PASS on board #1 (2026-12-02) |
| `adcspeed.py` | CH32 ADC1 (RP PWM on VSYNC → PA5) and HSADC: rates, step response, swing vs frequency, noise (D79); output in `fw/tests/2026-12-02-3-adc-hsadc-speed/results.txt` |
| `adc5m.py` | E11 (D87): ADC1 at 5 MS/s (USBHS PLL / 6): rates vs settings, rate from the RP square wave, DC accuracy/noise vs a slow reference |
| `sdtune.py` | D86: SD high-speed timing sweep (NEGSMP × PHASEINV × TUNE_DATI) after CMD6, per PLL build |
| `sdhs_verify.py` | D86: first reads right after `sdhs` + 10 MB verified streams at 24/48 MHz, per PLL build |
| `adcdual.py` | E12 (D89): dual ADC fast interleaved: rates per clock/sample time, sample order at square-wave edges, DC offset/noise per ADC and fs/2 mismatch tone |
| `v5fbench.py` | E13/E14 (D90): V3F loop from flash vs RAM with EHMOD off/on, V5F start/clock, same loops on the V5F, V5F polling load vs V3F speed |
| `usbfs.py` | E9 (D85): CH32 USBFS CDC device on J2 — off/on, enumeration time, bulk IN/OUT throughput with continuity checks; E15 (D92): device-side IN timing (`usbfs stat timing`) |
| `ramloops.py` | E16 (D94): CPU-bound V3F loops from flash vs RAM, per build (`RP417_RAMLOOPS=0/1`): ADC1 polling at every sample time, DVP chunk re-arm at 75 MHz (`dvpcap`, `dvpstream`), SD 1-block reads/writes (LBA 0x400 window, restored) |
| `dvpv5f.py` | E17 (D95): V5F checks every sample of a 75 MS/s DVP stream live (`dvpv5f`), chunk sizes, lower rates, a control that must fail |
| `sdfirst.py` | E18 (D96): first SD read after `sdinit 0` (no throw-away read) vs the second, per build (clock × code location × RST_LGC); read-only |
| `clockspeed.py` | E6 (D83) / E19 (D97): flash each CH32 clock build (name contains `mul<N>`), then timebase, selftest, SD, ADC, HSADC, DVP, temperature |
| `sramsplit.py` | E20 (D98): split vs unsplit SRAM layout: DVP streams with shrinking chunks (V5F off, then checking), V3F RAM loop under V5F polling, moved buffers (ADC, dual ADC, SD, DVP capture) |
| `clockspec.py` | E21 (D99): clock builds in DS/RM limits: V5F clock measured, flash checksum + flash/RAM code speed at each flash SCK_CFG, then `clockspeed.py` |
| `dvpsplit.py` | E22 (D100): V5F DVP check load, ring linear in one SRAM block vs odd slots in another block |
| `dvpv5frun.py` | E23 (D102): the V5F runs the DVP ring alone (re-arm + check), V3F free time; `--pauses` sweeps the V5F poll pause |
| `sdgap.py` | E24 (D101): SD first-read glitch: delay knobs inside sd_read (`--pos`), function bisect builds (`--quick`) |
| `usb3test.py` | E7: USB3 on J1 with the WCH CH372Device example (`fw/usb3/build.sh`): `check` HSE = 25 MHz (USBSS_PLL reference), `flash`, `host` (link speed, verified loopback, EP3 IN/OUT MB/s), `restore` |
| `sdwfirst.py` | E26 (D104): first SD write after init, `RP417_SD_WORDER=0/1` A/B (`sdwfirst`, 1/8/64 blocks in the LBA 0x400 window), then sdcheck/sdwtest/sdstream regression | `sdwfirst.py [--rounds N] <bin>…` |
| `usbhstest.py` | E27 (D105): USB2 HS on J1, WCH CH372Device (`fw/usbhs/build.sh`): flash, RP power cycle + UART log, 480 Mb/s check, verified bulk loopback EP1/EP3→4/EP5→6, rate; main fw restored (`--keep` leaves it) | `usbhstest.py [--mb N] [--keep] [--bin path]` |
| `dvpusb.py` | E28 (D107): RP counter → CH32 DVP → USB2 HS (fw/usbhs `APP=stream`) → PC, every sample checked; `gen` = USB alone per burst size; DVP sweep per PCLK with device backlog/overrun | `dvpusb.py [--rd B] [--bin path] [--save dir] [--secs S] [--chunk N] [--burst B] [--keep] [--noflash] [--gen-only\|--dvp-only] [hz …]` |
| `links_lib.py` | E29–E36 (D112): shared helper: board by USB identity, RP console `rp()`, CH32 straight over CDC1 `ch()` (full replies); CLI `links_lib.py "rp:<cmd>" "<ch32 cmd>" …` |
| `links_qspi.py` | E29 (D113): QSPI2 ↔ RP PIO, write/read sweep over SCK 8–96 MHz with/without RP input synchronisers, then 1.1 MB soaks → `qspi.txt` |
| `links_logic.py` | E30: LOGIC0..7 Gray sequences both ways, skew per port, TIM3 PWM on LOGIC6 → `logic.txt` |
| `links_i2c.py` | E31 (D114): RP I2C1 → CH32 I2C2 slave, speed sweep and repeated-start vs STOP soak per ISR variant → `i2c.txt` |
| `links_latency.py` | E32: LOGIC4 edge → MARK latency per mode (irq/poll/sleep/stop/stoplp), RP PIO timed → `latency.txt` |
| `links_power.py` | E33: rail ramp, boot timing, power-cycle/reset/reflash soak → `power.txt`, `rail_*.csv`, `rail.png` |
| `links_crypto.py` | E34 (D115): CRC, AES/SM4 vectors and speed, RNG statistics → `crypto.txt` |
| `links_perf.py` | E35 (D116): flash each binary, V5F clock, checksummed V3F/V5F loop soak with die temperature → `perf.txt` |
| `links_adcsq.py` | E36: RP square wave → ADC1 / dual ADC: rate vs RP clock, levels, edge width, ADC2−ADC1 offset → `adcsq.txt` |
| `t6.py` | MCO active and ping silent right after power-up (before the HSE fix) |

Results are in `/TODO.md` (bring-up table) and `.claude/LESSONS.md`.
