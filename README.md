# rp417

RP2350 x CH32H417 — a dev/test board on which an **RP2354B** (RP2350 family) supervises a
**WCH CH32H417MEU6** (QFN88). The RP2350 powers, resets, programs, stimulates and measures the
CH32 so that a PC script can run automated limit tests on it: USB3 throughput, parallel ADC
capture, the CH32's internal ADC/HSADC, and microSD (SDIO). Both chips have their own USB port to
the host, and the board also works with no host on the RP2350's USB (CH32 standalone).

**Project site: <https://kelu124.github.io/rp417/>** (architecture, pin map, power, layout, BOM, production).

KiCad, 6 layers, 63.5 × 88.9 mm (playing-card size), parts on both sides, built for JLCPCB
fab + assembly. **Rev A (v1.0) is built**: two boards from JLC batch 1, board #1 brought up on 2026-12-02.

![rp417 v1.0, board #1 (2026-12-02)](docs/images/rp417_v1.0.jpg)

*Board #1 as assembled: U10 (ADC10065) and the 2.54 mm headers J5/J6/J7 are fitted by hand (DNP). Powered from the
RP USB (left), CH32 USB2 on J2 (right).*

Renders (v1.0):

| Top | Bottom |
|---|---|
| ![rp417 top](docs/images/rp417-v1.0-top.png) | ![rp417 bottom](docs/images/rp417-v1.0-bottom.png) |

![rp417 angled view](docs/images/rp417-v1.0-top-angled.png)

## What's on the board

- **DUT: CH32H417MEU6** (QFN88, 10 × 10 mm, 0.4 mm pitch, D54). User-supplied and consigned to
  JLC for assembly (D43, D58). Internal LDO makes the core rails — no external 1V2 (D25).
- **Supervisor: RP2354B** (RP2350B + 2 MB in-package flash, D24), always powered. Controls the
  CH32 power domain and NRST, programs the CH32 over SDI as a ch32fun/minichlink "funprog"
  programmer (D11), and talks to it over UART, I2C, QSPI (CH32 master, RP PIO slave, D38) and an
  8-line GPIO logic bus. Monitors the CH32 3V3 rail and VSYS with its own ADC (D28).
- **Power tree (D25, D41):** J1/J2/J3 VBUS ORed by 3 × LM66100 ideal diodes → VSYS 5 V → one
  always-on 3V3 buck (TLV62569) → RP2354B, Si5351A, TS3USB221A; plus an RP-controlled
  CH32-domain load switch (TPS22918, quick output discharge, default ON) → CH32, microSD,
  ADC10065, capture switches. Any one USB cable powers the whole board.
- **Back-feed protection (D29):** no bus-isolation ICs. The RP firmware tri-states every line and
  disables the Si5351 outputs before switching the CH32 domain off; series resistors on every
  RP↔CH32 and clock line, I2C pull-ups on the CH32 rail, open-drain NRST, PB8/PB9 isolated by
  the USB switch, Ioff capture switches.
- **USB (D02, D27, D45):**
  - J1 — CH32 USB3 USB-C (SuperSpeed + USBHS D+/D−). SS pairs wired for one plug orientation:
    one way round gives USB3, flipped gives USB2 only.
  - J2 — CH32 USBFS USB-C (PA11/PA12, also the USB ISP port).
  - J3 — RP2354B USB-C.
  - USBLC6-2SC6 ESD on all D± pairs, RClamp0524P on the J1 SS pairs.
  - TS3USB221A on PB8/PB9 selects USB connector (default) or RP SWD — those pins are both USBHS
    and the CH32 debug pins (D14, D26). Doubles as a software "unplug".
- **Clocks (D32):** Si5351A-B-GTR (genuine, D46): CLK0 = ADC10065 clock, CLK1 = DVP PCLK
  (phase-tunable, same PLL), CLK2 = test-signal generator.
- **Generator + LC filter (D31, D33):** Si5351 CLK2 → 50 Ω → 5th-order Butterworth low-pass,
  f<sub>c</sub> ≈ 30 MHz → roughly 1.5–2 Vpp sine (estimate, to bench-verify). Clean sine around
  10–30 MHz; a shaped square below. Intended for throughput tests, not signal fidelity (D05).
- **Capture path (D55, D57):** ADC10065 (10-bit, 65 MSPS) → 3 × SN74CBTLV3257 2:1 switch → CH32
  DVP (D0–D9 + PCLK on PB12). The switch (RP GPIO42 `CAP_SEL`, default = ADC) can instead feed
  a 10-bit counter pattern from the RP PIO, to check exactly for lost, duplicated or reordered
  samples. The ADC10065 is **DNP**: footprint and passives are fitted, the user hand-solders the
  part (D42). Its input range is set on solder jumper JP1 (default 2 Vpp, D44).
- **Analog input select J5 (D34):** 1×4 header GEN | ADC_IN | EXT | GND — jumper 1–2 =
  generator, 2–3 = external input (49.9 Ω terminated, clamped). GEN + GND doubles as a scope probe
  point. ADC_IN also feeds the CH32 ADC + HSADC on PC0 (D35).
- **HSADC test header J6 (D64, D65):** 2×2 — 1 PC1 (HSADC_IN1) via 100 Ω · 2 GND · 3 PC3
  (HSADC_IN3) via 100 Ω · 4 GEN_OUT.
- **SAO header J7 (D66):** 2×3, SAO v1.69bis pinout, on RP I2C0 (GPIO44 SDA / GPIO45 SCL),
  4.7 kΩ pull-ups, VCC = always-on +3V3. Pins 5/6 not connected.
- **Status LEDs (D62, D63, D66):** two RGB LEDs, D6 on the RP2354B and D7 on the CH32.
- **microSD (J4, D04):** TF-01A slot on the CH32 SDIO/SDMMC.
- **Buttons (D51):** CH32 RESET and RP2350 BOOTSEL.
- **Not on rev A:** UHSIF capture (parked, D21), external power input (D41), current monitoring
  (D28), on-board WCH-LinkE (D10).

## Gotchas worth knowing

See `.claude/SPEC.md` §3 for the sources.

- **No BOOT0 pin.** The CH32 enters its bootloader by power-cycle: USB ISP on USBFS (DP high +
  DM low at power-on), or "key-free" UART ISP on **PA9/PA10** (QFN88). Controlling CH32 power is
  itself the fallback programming mechanism.
- **SWD/SDI pins PB8/PB9 are the USBHS D+/D− pins** — hence the TS3USB221A switch.
- **Package:** BOOT/ISP is available on QFN128 and QFN88, not on QFN68 (WEU). QFN88 lacks some
  pins (PE2, PE7, PF13, PA6, PA8, PB6, PB7, VREFP, VBAT) and has only HSADC_IN0–3 and one PCLK
  pin (PB12).
- **Lot number:** older datasheet versions said parts with lot digit 5 = 0 lack some peripherals;
  V1.9 no longer says so, but the EVB reference still says WCHISPTool needs digit 5 ≠ 0. Check
  on receipt.
- **Power-off order:** before switching the CH32 domain off, the RP firmware must tri-state its
  lines and stop the Si5351 outputs (D29) — the hardware relies on this plus series resistors.
- **Still to prove on hardware:** gapless continuous DVP capture, funprog flashing of the H41x,
  generator amplitude, CH32 temperature at full USB3 load, and the RP2350 I2C pin mapping used
  for J7.

## Repository layout

| Path | What |
|---|---|
| `.claude/SPEC.md` | Living specification — the main reference for the design. |
| `.claude/DECISIONS.md` | Append-only log of every design decision (D01–…), with rationale and alternatives. |
| `hw/` | KiCad project (schematic sheets, `rp417.kicad_pcb`), generators in `hw/gen/`, LCSC library and 3D models in `hw/lib/`, v1.0 renders in `docs/images/`. See [`hw/README.md`](hw/README.md). |
| `hw/production/` | Gerber zip (`rp417.zip`), BOM (`bom.csv`), placement (`positions.csv`), IPC netlist. |
| `docs/` | GitHub Pages site (Jekyll, served from `main` /docs); pin map, BOM page and images regenerated by `hw/gen/gen_site.py`. |
| `docs/design/` | Block diagrams, pin plans, BOM and area budget (`block-diagram.html`), plus proposal tables. |
| `fw/` | Firmware v0.1 (D71): `fw/rp` RP2354B supervisor (pico-sdk), `fw/ch32` CH32H417 (ch32fun); see [`fw/README.md`](fw/README.md). |
| `datasheet/` | **rp417 datasheet** (`rp417-datasheet.pdf`, D110): LaTeX, every measured value generated from `docs/bench/2026-12-03-datasheet/` by `analyze.py`; annexes (experiments, lessons, CH32H417 bugs) generated from the repo by `annexes.py`. `make -C datasheet`. |
| `datasheets/` | Datasheets as PDF and their markdown translations (for grepping and citing). |
| `projects/` | List of CH32H417 reference repos (hardware/sdk/firmware/tools) and `clone.sh`; the clones are gitignored. |
| `.claude/userinputs/` | Raw notes — unverified until checked against datasheets. |

## Building / regenerating

The schematic is generated from code (`hw/gen/build.py` is the netlist source of truth, D49);
the placement and plane fan-out come from `hw/gen/pcb.py`. Since D61 the PCB is hand-routed in
KiCad and the generators no longer overwrite it. Rebuild steps, stack-up and 3D-model notes are in
[`hw/README.md`](hw/README.md).

## Status

- **Datasheet:** [`datasheet/rp417-datasheet.pdf`](datasheet/rp417-datasheet.pdf) (rev 0.1, D110), CH32H417 bug list: [`docs/ch32h417-bugs.md`](docs/ch32h417-bugs.md).
- Rev A schematic and layout complete; routing finished by hand (D61).
- Production files are in `hw/production/` as built (batch 1 BOM: `hw/production/bom_batch1.xls`). ⚠️ All three
  crystals were assembled as the **12 MHz** part C50430, including the two 25 MHz ones (Y1 Si5351, Y2 CH32): see `TODO.md`.
- Firmware in `fw/` (D71): RP console + CH32 UART bridge + funprog programmer + `selftest` (11/11 PASS on board #1), and a
  CH32 bring-up firmware. The CH32 is flashed over UART ISP through the RP (`fw/tools/wchuart.py`, D73).
- Board #1 bring-up done (see `TODO.md`): microSD read/write (D75), Si5351 → capture path up to 100 MHz,
  RP counter → DVP pins bit-exact, CH32 ADC1 1.7 MS/s and HSADC 19.1 MS/s (D79), **gapless DVP capture up to 75 MS/s**
  (D81), DAC → ADC loopback and crystal/temperature baseline (D82), SD 48 MHz high-speed at every clock (D86), CH32
  USB full-speed on J2 (D85; IN ≈ 850 kB/s host-limited, OUT 1020 kB/s, D90/D92), ADC1 at 5 MS/s (D87), dual ADC 11.4 MS/s (D89),
  V5F core at 384 MHz (D90); default CH32 clock HCLK 96 MHz (D87). V3F code runs ≈ 15× faster from RAM than flash (E14); with the polling loops in RAM, ADC polling reaches 4.6 MS/s and DVP 32-sample chunks at 75 MS/s (E16); the V5F checks a 75 MS/s DVP stream live (E17); V3F 156 MHz build option (E19); shared SRAM split by block, DVP 32-sample chunks (E20); in-spec clock builds (E21), V5F-run DVP (E23), SD first-read cause fixed (E24). Not yet tested: USB2 high-speed/USB3
  on J1, ADC10065 (not fitted). Experiments: [below](#experiments); chip log: `fw/LEARNINGS.md`.
  Rev B changes: `TODO.md`; open items: `.claude/TODO.md`.

## Experiments

One page per bench experiment ([index](docs/experiments/index.md)); firmware, scripts and results of each run in `fw/tests/`.

- [B1](docs/experiments/B1.md) — 2026-12-02 — Board #1 bring-up and selftest — RP flashed, CH32 flashed over UART ISP, `selftest` 11/11 PASS; HSE found at 12 MHz (BOM error)
- [B2](docs/experiments/B2.md) — 2026-12-02 — microSD, card detect, feature tests — SD read 7.4 MB/s and verified writes 8.1 MB/s; SD_CD polarity; Si5351 → capture path 1–100 MHz; counter → DVP pins bit-exact
- [B3](docs/experiments/B3.md) — 2026-12-02 — ADC1 and HSADC speed — ADC1 1.714 MS/s (DMA), HSADC 19.1 MS/s, step response and noise
- [E1](docs/experiments/E1.md) — 2026-12-02 — Gapless DVP capture of the RP counter — CH32 DVP + DMA ping-pong captures the RP PIO counter bit-exact and gapless up to 75 MS/s
- [E2](docs/experiments/E2.md) — 2026-12-02 — CH32 USB2 high-speed on J1 — USBHS PLL fed from PLLCLK/8 = 24 MHz gives a correct 60 MHz UTMI clock on the 12 MHz board; device firmware pending
- [E3](docs/experiments/E3.md) — 2026-12-02 — DAC → ADC loopback — Unbuffered DAC INL ±1–3 LSB, buffered ±10 LSB bow; ADC1 calibration is bimodal (≈ 15 LSB)
- [E4](docs/experiments/E4.md) — 2026-12-02 — Crystal triangle, die temperature, VREFINT — HSE −27.5 ppm and Si5351 −4.6 ppm vs the RP crystal (closure 0.4 ppm); die 34 °C idle
- [E5](docs/experiments/E5.md) — 2026-12-02 — microSD as capture storage — 100 MB verified write streams, worst write latency ≈ 150 ms, CMD6 high-speed 48 MHz
- [E6](docs/experiments/E6.md) — 2026-12-02 — CH32 clock headroom (HCLK 48/96/120 MHz) — HCLK 48/96/120 MHz all pass selftest; ADC1 1.71/3.42/4.28 MS/s; ×32 became the default (D87)
- [E9](docs/experiments/E9.md) — 2026-12-02 — CH32 USB full-speed device on J2 — ch32fun fsusb ported to the H41x: CDC device enumerates first try; IN 525 kB/s, OUT ≤ 390 kB/s, 0 errors
- [E10](docs/experiments/E10.md) — 2026-12-02 — SD 48 MHz high-speed at every CH32 clock — Rising-edge sampling after CMD6 + RST_LGC before every read: 48 MHz SD works at HCLK 48/96/120 MHz
- [E11](docs/experiments/E11.md) — 2026-12-02 — ADC1 at 5 MS/s — ADC clock = USBHS PLL / 6 = 80 MHz: 4.996 MS/s measured two ways, but DC noise sd 3–9 LSB with this clock source
- [E12](docs/experiments/E12.md) — 2026-12-02 — Dual ADC fast interleaved — ADC1 + ADC2 interleaved at 11.43 MS/s, evenly spaced (80 MHz ADC clock, 1.5-cycle sampling); order verified, mismatch tone below the noise.
- [E13](docs/experiments/E13.md) — 2026-12-02 — V5F core started; SD CMD6 memory overwrite found — V5F runs at 384 MHz next to the V3F (shared-RAM mailbox), 106× the V3F on flash code; its mailbox exposed an SD DMA writing 448 bytes past a buffer (fixed, D91).
- [E14](docs/experiments/E14.md) — 2026-12-02 — V3F code from flash vs RAM — The V3F runs a loop ≈ 15× faster from RAM than from flash (no V3F I-cache); USB ISR in RAM: IN 525 → 880 kB/s, OUT → 775 kB/s.
- [E15](docs/experiments/E15.md) — 2026-12-02 — USBFS on a direct PC port — J2 on a direct PC port: OUT 775 → 1020 kB/s (the hub limited OUT); IN stays ≈ 840–880 kB/s, set by the host (device re-arms in 1.25 µs, next packet comes 75 µs later).
- [E16](docs/experiments/E16.md) — 2026-12-02 — V3F polling loops from flash vs RAM — From RAM, ADC1 polling follows the ADC up to 4 MS/s (flash ≈ 0.45 MS/s) and DVP re-arm handles 32-sample chunks at 75 MS/s; SD per-command time is set by the card.
- [E17](docs/experiments/E17.md) — 2026-12-02 — V5F as a live DVP data checker — The V5F checks every sample of a 75 MS/s DVP stream at 64–72 % load; a V5F loop that only reads shared RAM locks the V3F out.
- [E18](docs/experiments/E18.md) — 2026-12-02 — SD first read after init — The first read after init misses bytes 0–3 whenever the code is slow (flash, or 48 MHz); never from RAM at 96 MHz; throw-away read kept.
- [E19](docs/experiments/E19.md) — 2026-12-02 — V3F at 156 MHz — PLL ×26 + FPRE /2: V3F 156 MHz passes every check; the V5F drops to 312 MHz (shared PLL), so ×32 stays the default.
- [E20](docs/experiments/E20.md) — 2026-12-02 — Shared SRAM split by 128 KB block — Code, DVP buffer, ADC/SD buffers and the V5F mailbox in separate SRAM blocks: 75 MS/s DVP streams with 32-sample chunks at 96 MHz (were all bad), V5F-checked 32-sample chunks at 156 MHz.
- [E21](docs/experiments/E21.md) — 2026-12-03 — Clock limits — ×40 now V5F 240 / V3F 120 MHz; flash clock per RM; ×24 = 144 MHz is the fastest in-spec V3F; ×26 flagged (flash above 150 MHz HCLK).
- [E22](docs/experiments/E22.md) — 2026-12-03 — DVP ring split — V5F check load only ≤ 6 points lower: the shared bus, not the block, sets it. Option only.
- [E23](docs/experiments/E23.md) — 2026-12-03 — V5F-run DVP — re-arm + check from hart 1, 64-sample chunks at 75 MS/s, V3F fully free.
- [E24](docs/experiments/E24.md) — 2026-12-03 — SD register order — DMA address must be written after BLOCK_CFG (WCH order): 0/120 wrong; throw-away read off.
- [E25](docs/experiments/E25.md) — 2026-12-03 — USB3 on a 12 MHz HSE — USBSS_PLL = 125 MHz × 12/ref for every REFSEL (18.7–74.8 MHz), lock flag set anyway, no enumeration: USB3 needs the Y2 25 MHz swap.
- [E26](docs/experiments/E26.md) — 2026-12-03 — CDC1 baud fix, SD first write, SD high speed — RP keeps the host CDC1 baud, selftest uses 115200 (11/11); first SD write clean in both register orders (0/192 each), kept; CMD6 48 MHz +49 % read / +52 % write.
- [E27](docs/experiments/E27.md) — 2026-12-03 — CH32 USB2 high speed on J1 (E2) — enumerates at 480 Mb/s from the 12 MHz crystal (USBHS PLL from PLLCLK/8, REFSEL written directly: WCH `RCC_USBHSPLLReferConfig` never shifts it); bulk loopback 0 wrong in 2 × 12 MiB, 12–16 MB/s Python ping-pong.
- [E28](docs/experiments/E28.md) — 2026-12-03 — RP counter → DVP → USB2 HS → PC — 20 MS/s 10-bit (40 MB/s) for 30 s and 21.5 MS/s peak with every sample checked, USB alone 44 MB/s (EP1 IN burst mode): the PC link is the limit; DVP DMA buffers must be 32-byte aligned; pytest suite fw/tools/streamtest 37/37, both chips' firmware in fw/tests/2026-12-03-6-streamsuite.
- [E29](docs/experiments/E29.md) — 2026-12-04 — RP ↔ CH32 QSPI link — QSPI2 master ↔ RP PIO: CH32 → RP 0 errors up to 48 MHz SCK (24 MB/s), RP → CH32 19.2 MHz (32 MHz with RP synchronisers bypassed), 1.1 MB soaks clean; quad needs CR SIOXEN, a failed transfer leaves BUSY set (RCC reset per set-up), pull nCS up when released.
- [E30](docs/experiments/E30.md) — 2026-12-04 — LOGIC bus at speed and skew — Gray sequence CH32 → RP clean at 4.8 M steps/s, skew ≤ 6.7 ns per port and ~27 ns PD → PC; RP → CH32 clean to 6 M steps/s (CH32 polling limit 7.4 MS/s); TIM3 PWM 48 MHz on LOGIC6.
- [E31](docs/experiments/E31.md) — 2026-12-04 — RP ↔ CH32 I2C link — I2C2 slave at 1 MHz exact (94 / 89 kB/s), up to ~3 MHz requested; the slave loses the pointer byte after a repeated start, so the master sends STOP before each read: 0 errors.
- [E32](docs/experiments/E32.md) — 2026-12-04 — response latency and wake-up — PD10 edge → PB14 at 96 MHz: IRQ 0.8–1.4 µs, poll 93–267 ns, WFI sleep 1.25 µs ± 6 ns, Stop 21.8 µs and Stop+LPDS 52.8 µs (DS 4 / 35 µs); flash handlers ~2× slower.
- [E33](docs/experiments/E33.md) — 2026-12-04 — power-on, reset, reflash soak — rail 3.0 V at 14.4 ms, banner 65.5 ms after PWR_EN (14.9 ms after NRST); 200/200 power cycles, 100/100 resets, 7/7 reflashes.
- [E34](docs/experiments/E34.md) — 2026-12-04 — CRC, AES/SM4, RNG — CRC (MPEG-2) 42 MB/s; AES-128/SM4 vectors pass, RAM mode up to 169 MB/s, single-block input byte-reversed; RNG has little entropy: ~800 distinct words per 2048 reads (seed a DRBG only).
- [E35](docs/experiments/E35.md) — 2026-12-04 — LDO_VDDK performance mode, V5F 480 MHz — `RP417_VDDK=5` build option; V5F 480 MHz ran 4 min of checksummed loops clean in both LDO settings (die ≤ 47 °C); the ×40 boot hang is explained in E37.
- [E36](docs/experiments/E36.md) — 2026-12-04 — RP square wave as ADC stimulus — every ADC1/dual rate confirmed within 0.15 % against the RP clock, full scale 0–4095, edge ~25 ns in every mode; dual mode matched (±0.4 LSB) at 1.5 cycles only.
- [E37](docs/experiments/E37.md) — 2026-12-04 — ×40 boot hang explained — ch32fun SystemInit switches to the PLL with the flash clock at its reset value (HCLK/1 = 120 MHz, RM ≤ 75 MHz); main() now sets SCK before SystemInit: ×40 with RAM loops boots 50/50 and runs V5F 480 MHz clean.

## License

This work follows the licensing of the author's previous open-hardware projects
([pic0rick](https://github.com/kelu124/pic0rick), [the echOmods project](https://github.com/kelu124/echomods/),
the [un0rick project](https://doi.org/10.5281/zenodo.377054) and the
[lit3rick project](https://doi.org/10.5281/zenodo.5792245)).

Copyright Luc Jonveaux (<kelu124@gmail.com>) 2026

* The hardware is licensed under TAPR Open Hardware License (<www.tapr.org/OHL>) — see [`LICENSE.txt`](LICENSE.txt).
* The software components are free software: you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, either version 3 of the License, or (at your option) any later version.
* The docs are licensed under a [Creative Commons Attribution-ShareAlike 3.0 Unported License](http://creativecommons.org/licenses/by-sa/3.0/).

## Disclaimer

This project is distributed WITHOUT ANY EXPRESS OR IMPLIED WARRANTY, INCLUDING OF MERCHANTABILITY, SATISFACTORY QUALITY AND FITNESS FOR A PARTICULAR PURPOSE.
