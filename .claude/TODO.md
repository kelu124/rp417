# TODO

## Open questions (user)
- [x] (answered 2026-12-02 by the user: x32, D87) **Default CH32 clock for firmware v0.2 (D83):** keep PLL x16 (HCLK 48 MHz, every archived test so far) or move to
      x32 (HCLK 96 MHz: ADC1 3.4 MS/s, faster CPU loops, PLL 384 MHz still within the V5F 400 MHz limit)? Claude recommends x32.
      Update 2026-12-02 (D86): SD high-speed now works at x32 too, so x32 has no known drawback left.
      x40 (120 MHz) also works but puts the PLL at 480 MHz, above the V5F limit if that core is started with HPRE /1.

- [x] (answered 2026-12-23 by the user: yes, PD6/PD7, D124) **Rev B: move LOGIC6/7 to GPIOD? (E30, 2026-12-04)** LOGIC0–5 are on PD10–15, LOGIC6/7 on PC6/PC7: two register
      writes, lines ~27 ns apart (≤ 6.7 ns within one port), two reads to sample the bus. PD8/PD9 are not bonded on the
      QFN88; PD1 and PD3–PD7 are free (pins 66–72, SD side of the package). Moving LOGIC6/7 there makes the 8-bit bus one
      atomic write/read. Cost: 2 nets re-routed; check the PD1/PD3–PD7 alternate functions first. Claude: optional, only
      worth it if bus tests need < 10 ns skew. (The QSPI nCS 10 kΩ pull-up, E29, is already in /TODO.md, recommended.)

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
- [ ] Firmware: board-revision option for v2.0A (D124): LOGIC6/7 on PD6/PD7 instead of PC6/PC7 (`fw/ch32/links.c`, `rp417_ch32.c`), TIM3_CH4 on PD6 for the
      LOGIC6 timer test (AF to verify), 25 MHz HSE and Si5351 crystal defaults; keep v1.0 supported
- [ ] Regenerate `docs/pinmap.md` and `docs/bom.md` for v2.0A once it is ordered (they describe v1.0)
- [ ] Firmware: allocate a real USB PID (pid.codes) to replace the 1209:0001 test PID
- [ ] Firmware: SAO header I2C — GPIO44/45 are on I2C0 like the Si5351 bus (GPIO4/5): use PIO I2C or switch pin functions
- [ ] Firmware v0.2: V5F core, USBHS/USB3 throughput, SD writes (reads done, D75), DVP capture + RP PIO counter, HSADC, I2C/QSPI links
- [x] fw/rp: `ch_power_on()` → `ch_lines_enable()` re-inits UART0 at 115200 and drops the baud the host set on CDC1 — re-apply the CDC1 line coding after power-on.
      (done 2026-12-03, E26/D104: flashed; host baud survives `pwr cycle`; selftest now talks 115200 and restores it, 11/11 with the host at 921600)
- [ ] Power tree incl. standalone power path
- [ ] Sample clock source (programmable clock e.g. Si5351?) and ETR wiring
- [ ] Analog front-end: Si5351 LC filter, input-select header, CH32 ADC stimulus (P2-2..P2-4)

## Hardware — next iteration (rev B)
Moved to [`/TODO.md`](../TODO.md) (2026-12-02), together with the board #1 bring-up findings.

## 🔴 HIGH PRIORITY bench tests — waiting for J5/J6 (user, 2026-12-02)
Run as soon as the headers are fitted on board #1 (J5/J6/J7 are DNP, D68). Add each one to `fw/tools/bringup/features.py`.
- [ ] **J6 → CH32 ADC/HSADC on the generator**: jumper J6 3–4 (GEN_OUT raw into PC3 via R92), Si5351 CLK2 at a few
      frequencies (D76 driver, 12 MHz Y1). Check `adc d` (ADC_IN13) min/max swing at low frequency, then the HSADC
      (HSADC_IN3) sample rate and an FFT of the capture. Then jumper 1–3 (PC1 + PC3 tied): IN1 and IN3 must agree.
- [ ] **J5 → generator amplitude and the CH_AIN0 path**: jumper J5 1–2 (GEN_OUT → ADC_IN). CH_AIN0 (PC0) is
      AC-coupled from ADC_IN with a 10 k/10 k mid-rail bias (1.652 V measured). Measure the swing vs frequency to
      check the LC filter corner (≈ 28.6 MHz with 470 nH, D68) and the ≈ 1.5–2 Vpp estimate (SPEC §5, ⚠️ bench-verify).
- [ ] **J5 + U10 (ADC10065, user-fitted, D42) → DVP capture** of the generator via capture switch B1, PCLK = Si5351
      CLK1 (path already verified to 100 MHz). Needs the DVP + DMA firmware (see below).

## Proposed experiments, board #1 (Claude, 2026-12-02): need the user's pick
No hardware change needed unless marked. Order = recommended.
- [x] E1 (done 2026-12-02, D81: 0 errors up to 75 MS/s) **DVP gapless capture of the RP counter** (SPEC §3 open point, D16/D55): RP PIO counter on GPIO20–30 at
      a few MHz → CH32 DVP + DMA ping-pong, check that the sequence has no gap across lines/frames, then raise the rate
- [x] E2 (done 2026-12-03 as E27, D105: 480 Mb/s, loopback 0 errors; EVT REFSEL bug worked around) **CH32 USB2 high-speed on J1** (USBHS PB8/PB9 → TS3USB221 → J1 D±; J2 is the 12 Mbps USBFS port): clock
      prerequisite done (D84: USBHS PLL from PLLCLK/8 = 24 MHz, no crystal swap needed). Next: port a USBHS vendor-bulk
      device (WCH EVT CH372Device registers, ch32fun hsusb has no H41x clock code), enumerate, bulk throughput to the PC.
      **Needs: J1 cabled to the PC (user).**
- [x] E3 (done 2026-12-02, D82: unbuffered INL ±1–3 LSB, ADC cal bimodal) **DAC → ADC loopback on PA4/PA5** (DAC1/DAC2 outputs, RP lines tri-stated): ramp the DAC, read ADC1
      (and HSADC on PC0–3 not possible) → ADC+DAC linearity (INL/DNL) without the generator
- [x] E4 (done 2026-12-02, D82: HSE −27.5 ppm, Si −4.6 ppm vs RP; die 34 °C) Quick ones: internal temperature + Vrefint (TSVREFE), as a baseline for the USB3 thermal test (D25);
      three-crystal ppm table (CH32 HSE vs Si5351 vs RP XOSC, each counted by the others)
- [x] E5 (done 2026-12-02, D83: 100 MB verified, 150 ms worst latency, CMD6 48 MHz OK at PLL x16) **SD for capture storage**: sustained write over 100+ MB, CMD6 high-speed → 48 MHz, write latency histogram
- [x] E6 (done 2026-12-02, D83: 48/96/120 MHz OK; V5F not started yet) Clock headroom: raise HCLK/V3F above 48 MHz (PLL 192 MHz) and re-run selftest + ADC; start the V5F core
- [x] E9 (done 2026-12-02, D85: enumerates, IN 525 kB/s, OUT ≤ 390 kB/s, 0 errors) **CH32 USBFS on J2**: CDC ACM
      device (ch32fun fsusb ported), bulk throughput. Follow-up: rerun with J2 on a direct PC port (no hub) to see if
      the ≈ 8 packets/ms IN limit is the hub's transaction translator; double-buffered EP3 if the device turns out to be the limit.
      (2026-12-02, E14: it was the device: the ISR ran from flash; from RAM IN = 13.7 packets/ms, OUT 775 kB/s.)
- [x] E10 (done 2026-12-02, D86) SD 48 MHz high-speed at HCLK 48/96/120 MHz: rising-edge sampling + RST_LGC before reads
- [x] E11 (done 2026-12-02, D87) ADC1 at 5 MS/s from the USBHS PLL (80 MHz); DC noise sd 3–9 LSB with that clock source
- [x] E12 (done 2026-12-02, D89) Dual ADC fast interleaved: 11.43 MS/s evenly spaced (80 MHz, 1.5 cycles)
- [x] E13 (done 2026-12-02, D90/D91) V5F core started (384 MHz, mailbox); found + fixed the SD CMD6 stray transfer
- [x] E15 (done 2026-12-02, D92) USBFS with J2 on a direct port: OUT 1020 kB/s, IN ≈ 850 kB/s host-limited (device re-arm 1.25 µs)
- [x] E14 (done 2026-12-02, D90) V3F code from flash ≈ 15× slower than from RAM; USB ISR in RAM: IN 880 kB/s, OUT 775 kB/s
- [x] E16 (done 2026-12-02, D94) V3F polling loops from RAM: ADC polling 0.45 → 4.6 MS/s, DVP 75 MHz with 32-sample chunks; SD unchanged (card-bound)
- [x] E17 (done 2026-12-02, D95) V5F checks every DVP sample at 75 MS/s (64–72 % load); a V5F spinning on shared RAM locks the V3F out
- [x] E18 (done 2026-12-02, D96) SD first read after init: glitch depends on code speed (flash / 48 MHz); throw-away read kept
- [x] E19 (done 2026-12-02, D97) V3F at 156 MHz (PLL ×26, FPRE /2, V5F 312 MHz): all checks pass; default stays ×32
- [x] E20 (done 2026-12-02, D98) SRAM split by 128 KB block: 32-sample DVP chunks at 75 MS/s (96 MHz), V5F-checked 32-sample chunks (156 MHz)
- [x] E21 (done 2026-12-03, D99) clock builds in DS/RM limits, flash SCK sweep, ×24 = 144 MHz
- [x] E22 (done 2026-12-03, D100) DVP ring over two SRAM blocks: V5F load −6 points at most
- [x] E23 (done 2026-12-03, D102) V5F runs the DVP ring alone, V3F free
- [x] E24 (done 2026-12-03, D101) SD first-read glitch: DMA address after BLOCK_CFG
- [x] E25 (done 2026-12-03, D103) USB3 tried on the 12 MHz HSE: USBSS_PLL = 125 × 12/ref MHz, no enumeration → Y2 swap needed
- [x] E29 (done 2026-12-04, D113) QSPI link: CH32 → RP 48 MHz, RP → CH32 32 MHz (sync bypass), 0 errors in 1.1 MB soaks
- [x] E30 (done 2026-12-04) LOGIC bus: 4.8 M steps/s CH32 → RP, skew ≤ 6.7 ns per port, RP → CH32 limited by CH32 polling
- [x] E31 (done 2026-12-04, D114) I2C link 1 MHz; STOP before each read (repeated start loses the pointer byte)
- [x] E32 (done 2026-12-04) latency: IRQ 0.8–1.4 µs, sleep 1.25 µs, Stop 21.8 µs / 52.8 µs (LPDS)
- [x] E33 (done 2026-12-04) power: banner 65.5 ms after PWR_EN; 200 power cycles, 100 resets, 7 reflashes clean
- [x] E34 (done 2026-12-04, D115) CRC 42 MB/s, AES/SM4 up to 169 MB/s, RNG ~800 distinct words per 2048 reads (seed only)
- [x] E35 (done 2026-12-04, D116) LDO_VDDK performance mode; V5F 480 MHz clean in both LDO settings at ≤ 47 °C
- [x] E36 (done 2026-12-04) RP square wave → ADC: rates within 0.15 %, edge ~25 ns, dual mode matched at 1.5 cycles only
- [x] E37 (done 2026-12-04, D117) ×40 boot hang: flash SCK at its reset value (HCLK/1) inside ch32fun SystemInit; set before it
- [ ] E29–E36 follow-ups: (2) RP → CH32 LOGIC capture by timer-triggered DMA instead of polling; (3) RNG conditioning (hash) in firmware if a
      random source is needed; (4) E35 at temperature (performance mode is rated to 70 °C ambient only)
- [ ] E7 USB3 on J1 (needs a 20–80 MHz USBSS PLL reference: after the Y2 swap): "how bad are the rev A pairs" for rev B item 4.
      **Test ready (2026-12-03):** `fw/usb3/build.sh` (WCH CH372Device, V3F, stock GCC) + `fw/tools/bringup/usb3test.py`
      `check` (HSE must be 25 MHz) → `flash` → move the cable to J1 → `host` (speed, loopback, EP3 MB/s; flip the plug
      if USB2) → back to J3 → `restore`. Needs: Y2 = C9006 25 MHz, a USB3 port + USB3 C cable
- [ ] E8 SWIO/SDI reliability (rev B item 2): timing sweep with `swd t`, then a 1 kΩ bodge on board #2

## Firmware — from board #1 bring-up (2026-12-02)
- [x] SD high-speed (CMD6) at PLL ×32/×40 (done 2026-12-02, D86: rising-edge sampling after CMD6 + RST_LGC before each read; TUNE delays not needed)
- [x] Start the V5F core (done 2026-12-02, E13/D90: 384 MHz, shared-RAM mailbox, `v5f` console command)
- [x] V3F 156 MHz build (done 2026-12-02, E19/D97: `RP417_PLL_MUL=26 RP417_FPRE=2`)
- [x] ×40 build over the V5F limit (done 2026-12-03, E21/D99: `RP417_HPRE=2 RP417_FPRE=2`, V5F 240 / V3F 120 MHz; builds
      over DS limits no longer compile)
- [x] SD first-read glitch (done 2026-12-03, E24/D101): DMA address must be written after BLOCK_CFG (WCH order); throw-away
      read off by default
- [x] SD writes: `sd_write` still writes DMA_BEG1 before BLOCK_CFG (WCH writes it last). No write error seen (0 verify errors
      in every stream); switch only with an A/B test of a first write after init (done 2026-12-03, E26/D104: 0/192 first
      writes wrong in both orders, order kept, `RP417_SD_WORDER=1` option)
- [x] V5F re-arms the DVP itself (done 2026-12-03, E23/D102: 64-sample chunks at 75 MS/s, V3F fully free)
- [x] SRAM layout (done 2026-12-02, E20/D98): code, DVP buffer, ADC/SD buffers, mailbox in separate 128 KB blocks
- [x] DVP ring over two SRAM blocks (done 2026-12-03, E22/D100: ≤ 6 points less V5F load; option, not default)
- [x] Flash clock limits (done 2026-12-03, E21/D99: RM 46.4.1 HCLK ≤ 150 MHz for flash, /2 recommended ≤ 150 MHz;
      ×24 = 144 MHz is the fastest in-spec V3F build; ×26 = 156 MHz flagged out of RM flash range)
- [ ] V5F "performance mode" (DS V1.9: V5F 500 MHz with LDO_VDDK = 101): not tried; needs the LDO setting and a thermal check
- [x] E14 follow-ups (done 2026-12-02): remaining V3F polling loops in RAM (E16/D94); V5F as a live DVP checker (E17/D95)
- [x] USBFS on a direct PC port (done 2026-12-02, E15/D92: OUT 1020 kB/s; IN host-limited, EP3 ping-pong done).
      Optional: host-side libusb reader with large bulk transfers to approach 1.2 MB/s IN
- [x] ADC1 at 5 MS/s (done 2026-12-02, E11/D87: 4.996 MS/s, USBHS PLL / 6 = 80 MHz, 3.5-cycle sampling; DC noise sd 3–9 LSB with this clock source). Next: ~~dual-ADC fast interleaved~~ (done E12/D89: 11.43 MS/s); retest the noise with the USBHS PLL fed from a 25 MHz HSE after the Y2 swap (jitter of the PLLCLK/16 reference suspected)
- [ ] HSADC with a real signal once J6 is fitted (high-priority list): noise and SNR with the generator through 100 Ω; burst / ping-pong mode for continuous capture
- [ ] RP `sq` is a 50 % PWM up to ~75 MHz/2: use it as a quick ADC stimulus on PA4/PA5 in `features.py`
- [ ] Next feature tests: ~~CH32 USB2 high-speed on J1~~ (done E27/D105); USB3 on J1 (E7, after the Y2 swap)
- [x] USB2 HS one-way throughput (done 2026-12-03, E28/D107/D109: RAM 44 MB/s, DVP counter 20 MS/s = 40 MB/s for 30 s, 21.5 MS/s peak; pytest suite fw/tools/streamtest 37/37)
- [ ] fw/ch32: `dvp_buf` is 32-byte aligned only because it starts block 1; make every DMA buffer `aligned(32)` explicitly (D107), and check SD/ADC buffers
- [ ] USBHS into fw/ch32 (burst EP1 IN, as fw/usbhs/stream.c) when a product path needs DVP/ADC streaming to the PC; libusb async reader (several URBs in flight) to close the 41 → ~43 MB/s gap. Stays vendor bulk, no UVC/UAC2 (D108)
- [ ] DVP peripheral capture: counter pattern from an RP PIO program (D55) clocked by CLK1, CH32 DVP + DMA; reference `projects/firmware/ch32h417-tinyml-symbol-recognition` (OV5640 on DVP)
- [ ] fw/ch32: the CH32 runs the HSE crystal with no load-capacitance check: +28…+80 ppm vs Y1 is fine for tests, but measure both against a reference before quoting absolute frequencies
- [x] (2026-12-02, E18/D96: reproduced with slow code only; throw-away read kept, cause still open above) SD: find why the first DMA transfer after init skips bytes 0–3 and 0x1F0–0x1FF (throw-away read in sd_init hides it)
      (2026-12-02: probably the same leftover-data effect fixed by D86's RST_LGC pulse: retest by removing the throw-away read in sd_init)
      (2026-12-02, D91: the leftover data was most likely a stray transfer armed by sd_cmd6; sd_init does not use CMD6, so retest anyway)
- [ ] SD: CMD6 high-speed switch → 48 MHz (SYSPLL/4) in spec; re-check the SDCLK dividers after the 25 MHz crystal swap (SYSPLL changes)
      (E26: at 12 MHz HSE `sdhs` → clkdiv 0308 = 48 MHz, reads 11.7 MB/s, writes 12.7 MB/s, 0 errors; only the post-swap re-check is left)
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
- [ ] CH32 internal op-amps as an analog front end (minus-style two AC-coupled stages; OPA1/OPA3 pins clash with MCO, DVP_VSYNC, LED_CH_R) — D106
- [ ] UHSIF: revisit as a test target (RP2350 PIO master, or FPGA connector) — D21
