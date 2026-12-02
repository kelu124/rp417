# TODO

## Open questions (user)

## Datasheets
- [ ] Add RP2350 datasheet (verify I2C GPIO mapping used in D66)
- [ ] Get QingKe V5/V3 processor manuals (debug module details for RP-side SDI)

## Design
- [ ] Verify pinouts taken from datasheets/LCSC: TPS22918, ADC10065 D0–D9 order, TF-01A CD pin 9, SN74CBTLV3257
- [ ] KiCad schematic rev A (from design page §1–§8), then placement + routing
- [ ] Hardware: JPEG-mode continuous DVP capture with static HSYNC is gapless (D37; RM supports it)
- [ ] Hardware: measure CH32 temperature at full USB3 load (D25; estimate +20–25 °C)
- [ ] Order/reserve early: RP2354B, AOTA-B201610S3R3 inductor (thin JLC stock)
- [ ] LC filter values (5th order, fc ≈ 30 MHz, 50 Ω) — L now 470 nH (D68): re-check C values / corner on the bench
- [ ] Compare LCSC QFN88 footprint with WCH drawing
- [ ] Bench-check Si5351 → LC filter amplitude into ADC10065 (P2-2)
- [ ] Hardware: verify the RP2350 funprog port (fw/rp v0.1, D71): SWIO/RVSWD bit timings, minichlink H41x flash path, USB_SEL handover
- [ ] Firmware: allocate a real USB PID (pid.codes) to replace the 1209:0001 test PID
- [ ] Firmware: SAO header I2C — GPIO44/45 are on I2C0 like the Si5351 bus (GPIO4/5): use PIO I2C or switch pin functions
- [ ] Firmware v0.2: V5F core, USBHS/USB3 throughput, SD writes (reads done, D75), DVP capture + RP PIO counter, HSADC, I2C/QSPI links
- [ ] fw/rp: `ch_power_on()` → `ch_lines_enable()` re-inits UART0 at 115200 and drops the baud the host set on CDC1 — re-apply the CDC1 line coding after power-on.
- [ ] Power tree incl. standalone power path
- [ ] Sample clock source (programmable clock e.g. Si5351?) and ETR wiring
- [ ] Analog front-end: Si5351 LC filter, input-select header, CH32 ADC stimulus (P2-2..P2-4)

## Hardware — next iteration (rev B)
Moved to [`/TODO.md`](../TODO.md) (2026-12-02), together with the board #1 bring-up findings.

## Firmware — from board #1 bring-up (2026-12-02)
- [ ] Next feature tests (need parts or the user): ADC10065 (fit U10 + J5 jumper GEN→ADC_IN, then DVP capture of the generator); HSADC/ADC with J6 fitted; CH32 USB2 on J2 (USBHS PLL from a 12 MHz HSE: SYS_PLL ÷ USBHSPLL_IN_DIV) or after the Y2 swap; USB3 on J1
- [ ] DVP peripheral capture: counter pattern from an RP PIO program (D55) clocked by CLK1, CH32 DVP + DMA; reference `projects/firmware/ch32h417-tinyml-symbol-recognition` (OV5640 on DVP)
- [ ] fw/ch32: the CH32 runs the HSE crystal with no load-capacitance check: +28…+80 ppm vs Y1 is fine for tests, but measure both against a reference before quoting absolute frequencies
- [ ] SD: find why the first DMA transfer after init skips bytes 0–3 and 0x1F0–0x1FF (throw-away read in sd_init hides it)
- [ ] SD: CMD6 high-speed switch → 48 MHz (SYSPLL/4) in spec; re-check the SDCLK dividers after the 25 MHz crystal swap (SYSPLL changes)
- [ ] SD_CD polarity: read `sd` with the card **removed** (needs the user) to confirm 1 = no card
- [ ] Upstream: report the CH32H417MEU6 ISP chip_id 0x71 to ch32-rs/wchisp (`devices/0x28-CH32H417.yaml` has only QEU6 =
  0x70) once 0x71 is confirmed against WCH docs/WCHISPTool. Ask the user before posting anything.
- [ ] fw/tools/wchuart.py: optional SET_BAUD (0xc5) for faster flashing; read-back of the option bytes after flashing.
- [ ] CH32 clock with the 12 MHz HSE of rev A (D72): SYSCLK is only 48 MHz; raise the PLL multiplier (check the H41x
  PLLMUL table) if a test needs speed, and derive the USBHS PLL reference from SYS_PLL ÷ USBHSPLL_IN_DIV (24 MHz) —
  or rework Y2 to 25 MHz (/TODO.md item 1).
- [ ] RP `selftest`: add a Si5351 output-frequency check (needs a path from a CLK output to an RP pin, or the CH32 to
  count it): would catch a wrong Y1.
- [ ] minichlink `-i` stops with "Unknown chip type" (marchid read 00008000, HARTINFO 00212340 — HARTINFO is stable
  over 30 k reads, so likely the real H417 value). Find which ID path fails (DM reg 0x7f / 0x1ffff704) and fix the
  H41x detection, or pass the chip type explicitly.
- [ ] SWIO link dies after the first session on rev A (see /TODO.md item 2): try keeping the RP pull-up/drive-high on
  GPIO35 between sessions, and RVSWD-only mode, as a rev A workaround.

## Parked
- [ ] UHSIF: revisit as a test target (RP2350 PIO master, or FPGA connector) — D21
