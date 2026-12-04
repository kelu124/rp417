# CH32H417 learnings — experiments log

One entry per experiment on the CH32H417MEU6 (rp417 rev A). Each entry gives the date, the commit, the firmware archive
(`fw/tests/`), and what we learned about the chip. Newest first. Process lessons (how to work) are in `.claude/LESSONS.md`;
decisions are in `.claude/DECISIONS.md`. A Stop hook (`.claude/hooks/ch32-learnings.py`, D80) asks for an entry here
whenever CH32 firmware or bring-up scripts changed in a session and this file did not.

Format: `## YYYY-MM-DD — title` · **Commit** · **Archive** · **Setup** · **Learned** (facts, with numbers) · **Refs**.

---

## 2026-12-04 — E37: ×40 boot hang = flash at HCLK/1 inside SystemInit (fixed, D117)
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-04-2-x40fix` (before/after binaries).
  Board #1, Y2 = 12 MHz.
- **FLASH ACTLR SCK_CFG resets to 0 = flash clocked at HCLK** (RM V1.8 46.4.1: reads ≤ 75 MHz at /1, ≤ 150 MHz at /2).
  ch32fun `SystemInit()` (H41x) sets only EHMOD, then switches SYSCLK to the PLL with FPRE /4: HCLK = 96 MHz (×32) or
  120 MHz (×40) with the flash still at /1 until the application changes SCK. Code fetched in that window is out of spec.
- At ×40 this hung some code layouts before the first print (no MCO): E35 source with `links.c` and RAM loops; HEAD, the
  E21 binary, the build without `links.c` and `RAMLOOPS=0` builds booted. `RP417_FLASH_SCK=2` did not help (written
  after the window). Setting SCK before `SystemInit()` (on HSI): ×40 + RAM loops + LDO_VDDK 5 boots 50/50 power cycles
  (banner 66.23–66.25 ms), V5F 480 MHz 2 min checksummed soak 0 errors (die 36.8 → 45.6 °C).
- ×32 also ran that window at 96 MHz /1 (out of spec, never seen to fail). Banner at ×32 now 65.93 ms (E33: 65.48 ms).
- **Refs:** RM V1.8 46.4.1, ch32fun.c `SystemInit` (H41x branch), E35, `docs/experiments/E37.md`.

## 2026-12-04 — E29–E36: inter-chip links, latency, power soak, crypto/CRC/RNG, ADC stimulus, performance mode
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-04-1-links`; raw results in
  `docs/bench/2026-12-04-links/`. Board #1, Y2 = 12 MHz, ×32 build (HCLK 96 MHz), new `fw/ch32/links.c` + `fw/rp/src/links.c`.
- **QSPI2 (PE10–15, AF7) as a link to the RP:** IO2/IO3 stay idle unless **CR bit 13 SIOXEN** is set, even with
  DMODE = quad. A transfer at SCK = HCLK/1 fails and leaves the block **BUSY forever**: reset it through RCC
  (HB1PRSTR QSPI2RST) before each set-up. Released pins must be pulled (nCS up, SCK down), or the RP sees a floating nCS
  as a start. CH32→RP 0 errors up to 48 MHz (24 MB/s); RP→CH32 0 errors up to 19.2 MHz, 32 MHz with the RP synchroniser
  bypassed; soak 1.1 MB each way, 0 errors.
- **I2C2 slave (PB10/PB11 AF4, FREQ 48):** at a repeated start the register byte written just before is sometimes lost
  (read starts at ptr 64; ~2 chunks per 64 KB); a STOP between write and read
  gives 0 errors in 2 × 640 KB. Final soak at 1 MHz: repeated start 1464 / 1656 bad bytes per 640 KB (ISR variants 0/1), STOP 0. Up to 3 MHz
  requested with STOP: 0 errors (230 / 203 kB/s); 4 MHz: reads fail.
- **GPIO:** a RAM loop steps 8 lines at 4.8 M steps/s; one GPIOD write switches 6 lines within ≤ 6.7 ns; PD+PC = two writes
  ~27 ns apart. Polling GPIO input from RAM: 7.4 MS/s. TIM3_CH1 on PC6 (AF2) gives a clean HCLK/2 = 48 MHz.
- **Latency PD10 edge → PB14 (RAM handlers):** EXTI IRQ 0.80–1.36 µs, poll 93–267 ns, WFI sleep 1.25 µs (sd 6 ns),
  Stop 21.76 µs (DS: 4 µs), Stop LPDS 52.8 µs (DS: 35 µs), jitter ≤ 7 ns; wake runs on HSI (SystemInit needed). Same from
  flash: IRQ 1.84–2.39 µs, poll 0.41–2.64 µs.
- **Power:** 3.0 V at 14.4 ms after PWR_EN; first UART byte 63.4 ms, banner 65.5 ms (bootloader window ~49 ms); after NRST
  banner 14.9 ms. 200/200 power cycles, 100/100 resets, 7/7 reflashes OK.
- **CRC:** = MPEG-2 software CRC, 42 MB/s. **ECDC:** AES-128/SM4 vectors pass; **single-block data input is written fully
  byte-reversed** (SGSD_127T96 = bswap(in[3]) … SGSD_31T0 = bswap(in[0])), outputs normal; RAM mode AES 102/169 MB/s
  (PLL/2, PLL/1), SM4 76/138 MB/s; single block ~10 µs. **RNG:** ~2.8 µs/word (14336 in 39.9 ms) but little entropy: ~800 distinct 32-bit words in 2048 reads, byte χ² ~51 000 on 14336 words (255 dof), same with either clock source: seed a DRBG only.
- **ADC with the RP square wave:** rate from the square wave = SysTick rate within ±0.15 % in all modes, full scale 0–4095,
  transition ~25 ns in every mode (1.5 cycles enough at 80 MHz); dual mode ADC2−ADC1 ±0.4 LSB at 1.5 cycles, ±9 LSB at 3.5.
- **LDO_VDDK (SYS_CFGR0 0x5003C000 bits 6:4):** reads 3 after reset; writing 5 before SystemInit works at ×32. ×40 builds of
  today's source do not boot (even the E21-validated ×40/HPRE 2/FPRE 2) unless built with RAMLOOPS=0, while HEAD and the
  archived E21 ×40 binary do: a firmware regression, open. With RAMLOOPS=0, **V5F 480 MHz ran a 4 min checksummed soak
  with 0 errors at LDO_VDDK 5 and at 3 (rated)**, die 36.9 → 46.9 °C either way (×32: 38.9 → 44.1 °C).
- **Refs:** RM V1.8 (QSPI, I2C, ECDC, PWR), DS V1.9 Table 3-2, `docs/bench/2026-12-04-links/`.

## 2026-12-03 — Datasheet campaign (D110): rerun of E1/E4/E5/E11–E13 on today's firmware, HSADC at PLL ×32
- **Commit:** see `.claude/commits.md`. **Archive:** none (main firmware `fw/ch32` and `fw/rp` unchanged since
  `fw/tests/2026-12-03-6-streamsuite`); raw files in `docs/bench/2026-12-03-datasheet/`. Board #1, Y2 = 12 MHz, ×32 build.
- **Earlier numbers hold:** HSE −27.3 ppm vs Y3 (E4: −27.5), triangle closure +0.32 ppm, die 34.7 °C; V5F 384 MHz, 106×
  the V3F on flash code, V3F flash/RAM 12.3× (EHMOD on); ADC1 5.71 MS/s best, dual 11.43 MS/s, 0 order reversals; DVP
  21/21 captures bit-exact 1–75 MS/s; SD 100 MB streams 0 wrong words, write 8.9 / 13.5 MB/s at 24 / 48 MHz, worst single
  write 162 ms.
- **HSADC with PLL_CLK = 384 MHz:** div 7/5/3 = 48/64/96 MHz → 9.55 / 12.75 / 18.99 MS/s (5.0 clocks per sample);
  **div 2 = 128 MHz (out of spec, > 100 MHz) → 25.4 MS/s with DC readings like the in-spec ones** (min 487 max 517 on the
  PC0 bias), unlike 192 MHz in B3 (garbage). Not characterised (no AC signal, J6 not fitted): do not rely on it.
- **`fw/tools/bringup/adcspeed.py` (E10) is stale:** it assumes HCLK 48 MHz and PLL 192 MHz and no longer finds its test
  edge (StopIteration); the campaign calls `hsrun` directly.
- **Refs:** `docs/bench/2026-12-03-datasheet/README.md`, `report.txt`, D110.

## 2026-12-03 — E28 suite: sustained vs peak stream rate
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-03-6-streamsuite` (both chips' firmware, pytest
  suite, results). Same setup as E28 below; `fw/tools/streamtest`, 37/37 pass.
- **Sustained ≠ peak:** with a 256 KB ring the DVP → USB stream ran 20.5 MS/s for 2 s but 20 MS/s overran after 7–20 s
  (PC pauses beyond the ring's ~6.5 ms); 19.5 MS/s held for 30 s. A 384 KB ring (48 × 8 KB slots, fits in the 448 KB
  V3F RAM) holds **20 MS/s = 40 MB/s for 30 s (600 M samples, 0 wrong)**, backlog peak 26/48; 2 s peak 21.5 MS/s.
- **USB alone reached 44.0 MB/s** (62 KB bursts) and 43.2 MB/s over 512 MiB in this run.
- **256-sample DMA rows work at 10 MS/s** (39 k DVP row interrupts per second polled by the 48 MHz V3F, plus USB):
  the per-row re-arm is not the limit at these rates.
- **A burst stays armed after the device stops** (overrun): the next host read gets it. Any protocol on this
  endpoint needs a drain or a run id.
- **Refs:** `fw/tools/streamtest/README.md`, `fw/usbhs/stream.c`, D109, `docs/experiments/E28.md`.

## 2026-12-03 — E28: DVP → USB2 high speed stream, 32-byte DMA alignment
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-03-5-dvpusb`. Board #1, Y2 = 12 MHz, EVT clocks
  (SYSCLK 192 MHz, V3F 48 MHz), RP PIO counter → DVP D0..D9 + PCLK, J1 on the bench hub. `fw/usbhs` `APP=stream`.
- **USBHS EP1 IN burst mode works** (UEP_TX_BURST + UEP_TX_BURST_MODE, T_LEN up to 65535, 512-byte packets, no ZLP,
  one interrupt per burst): 30.5 MB/s with 2 KB bursts, 41–42.7 MB/s with 32–62 KB bursts (host-bound).
- **DVP → USB at 20.5 MS/s 10-bit = 41.0 MB/s, every sample correct** (41 M samples in 2 s), V3F at 48 MHz polling
  DVP IFR and the EP1 state. Not CPU-bound: the device backlog only grows when the PC pauses between reads.
- **DMA buffers need 32-byte alignment:** with the ring at 0x20112ad0 (16 mod 32), every 8 KB slot ended halfway
  through a 32-byte word. The DVP wrote that tail only when the next chunk continued at the next address, so the ring's
  last 16 bytes stayed at their old value (zeros) on every pass. Reproduced by an A/B build 16 bytes off. Matches the
  256-bit DMA of RM V1.8 31.6.3. fw/ch32's `dvp_buf` is safe only because it starts a 128 KB block.
- **Refs:** `fw/usbhs/stream.c`, `fw/tools/bringup/dvpusb.py`, RM V1.8 25.2.1.17–18 and 31.6.3, OpenSourceLogic-CH32H417
  `ch32h417_usbhs_device.c` (burst set-up), D107, `docs/experiments/E28.md`.

## 2026-12-03 — E27 (E2): USB2 high speed on J1 with the 12 MHz HSE — WCH REFSEL library bug
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-03-4-usbhs`. Board #1, Y2 = 12 MHz, J1 (silk
  "USB3") on the bench hub (1-5.4.1), RP `usbsel usb`. WCH USBHS CH372Device (`fw/usbhs/build.sh`, stock GCC, V3F only).
- **Enumerates at 480 Mb/s (bcdUSB 2.00)** with the USBHS 480 MHz PLL fed from PLLCLK / 8 = 24 MHz (EVT SystemInit:
  PLLCLK = HSE × 16 = 192 MHz) and REFSEL = 24 MHz: PLLCFGR2 = 0x0008072b (src 3 = PLLCLK/n, REFSEL 2, IN_DIV 7 = /8),
  lock after 1170 polls. No crystal swap needed for USB2 high speed (D84 confirmed end to end).
- **Bulk data clean:** EP1 OUT → EP1 IN, EP3 → EP4 and EP5 → EP6 (inverted by the device), 12 MiB per run of random data,
  0 wrong, two runs. Ping-pong from Python (one write, one read): 12 MB/s both ways at 512 B, 14–16 MB/s at 2–4 KiB;
  the inverting endpoints 4 MB/s (the example inverts byte by byte on the V3F). A round-trip figure, not the link
  ceiling (HS bulk ≈ 40–50 MB/s): a streaming test needs firmware that sources/sinks without the echo.
- **EVT library bug:** `RCC_USBHSPLLReferConfig()` does `PLLCFGR2 |= RCC_USBHSPLLRefer_x` (0..3, unshifted), but
  USBHSPLL_REFSEL is bits [3:2] (mask 0x0C): the value lands in USBHSPLLSRC [1:0]. `Refer_24M` (2) leaves REFSEL = 0
  (25 MHz); read back 0x00080723. The PLL then makes 480 × 24/25 = 460.8 MHz, USBHS_PLLRDY sets anyway and the host
  sees nothing. Invisible on the EVT board (25 MHz HSE, Refer_25M = 0). Write the field directly (`ref << 2`).
- **Refs:** `fw/usbhs/build.sh` (patch 5), EVT `ch32h417_rcc.c` RCC_USBHSPLLReferConfig, RM V1.8 RCC_PLLCFGR2, D84,
  D105, `fw/tools/bringup/usbhstest.py`, `docs/experiments/E27.md`.

## 2026-12-03 — E26: SD first write, SD high speed, CDC1 baud
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-03-3-cdc1-sdwrite`. Board #1, default ×32 build
  (HCLK 96 MHz, SDCLK 24 MHz = PLL 384 / 16), SanDisk 29.8 GB SDHC, scratch window LBA 0x400–0x7ff.
- **The first SD write after init is complete in both register orders:** 0 of 192 per order (1, 8 and 64 blocks, LBA
  0x400/0x5a0, 32 rounds), with DMA_BEG1 before BLOCK_CFG and in the WCH `SD_WriteBlock` order (BLOCK_CFG = 0, TRAN_MODE,
  BLOCK_CFG, DMA address last). The E18/E24 first-transfer loss (bytes 0–3, 0x1f0–0x1ff) is a receive-path effect only.
- **CMD6 high speed at 48 MHz (clkdiv 0308):** 64-block reads 7854 → 11677 KiB/s (+49 %), writes 8395 → 12743 KiB/s
  (+52 %), verified sdstream 2723 → 3057 KB/s, 0 errors. 1-block reads stay at ~1.66 MB/s: command overhead dominates.
- **The CH32 firmware UART always boots at 115200**, so anything that power-cycles it must talk 115200 first, whatever
  baud the host left on the RP's CDC1 bridge.
- **Refs:** `fw/ch32/sd.c` (`RP417_SD_WORDER`), `fw/ch32/rp417_ch32.c` (`sdwfirst`), `fw/rp/src/console.c`, `docs/experiments/E26.md`.

## 2026-12-03 — E25: USB3 on a 12 MHz HSE — the USBSS_PLL is a fixed multiplier
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-03-2-usb3-12mhz`. Board #1, Y2 = 12 MHz, J1 on a
  USB3 hub port (VIA 2109:0817), RP on the PC. WCH CH372Device (`fw/usb3/build.sh`, stock GCC) + main fw `usbsspll`.
- **USBSS_PLL output = 125 MHz × f<sub>HSE</sub> / f<sub>REFSEL</sub>** for all 8 USBSSPLL_REFSEL values (RM V1.8 RCC_PLLCFGR2[6:4]):
  12 MHz HSE → 74.84 / 62.36 / 59.87 / 49.89 / 46.77 / 37.42 / 24.95 / 18.71 MHz for the 20/24/25/30/32/40/60/80 MHz
  settings, measured as MCO 1001 (= USBSS_PLL / 2, RCC_CFGR0) on PB0 by the RP (−0.2 % common RP-gate offset).
- **USBSS_PLLRDY sets at every setting** (~231 polls from fw/ch32, ~1100 in the WCH example): the flag tells loop lock,
  not frequency. No enumeration in any case (no SS, no USB2 fallback). With REFSEL 6/7 the WCH example went silent
  after the PLL init.
- MCO sources confirmed working: 1001 USBSS_PLL/2 (`mco ss2`). Not yet measured: 1010 ETH_PLL/8, 1011 SERDES_PLL/16.
- Unrelated: selftest SWD check failures after many UART-ISP flashes clear with a CH32 power cycle (3/3 pass, SWIO).

## 2026-12-03 — E21–E24: clock limits, DVP ring split, V5F-run DVP ring, SD first-read cause (D99–D102)
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-03-1-clocks-v5fdvp-sdorder` (final sources, 7 CH32 builds, `results.txt`).
- **Learned so far (E21):**
  - Clock chain (RM V1.8 §3 clock tree): SYSCLK → HPRE → V5F (CORE1) → FPRE → V3F/HCLK. x40 + HPRE /2 + FPRE /2:
    `v5f stat` measures 239.99 MHz (mcycle vs SysTick), V3F/HCLK 120 MHz: both inside DS V1.9 (V5F ≤ 400, bus ≤ 160).
  - RM V1.8 46.4.1 FLASH_ACTLR SCK_CFG: HCLK/1 recommended for HCLK ≤ 75 MHz, HCLK/2 ≤ 150 MHz, HCLK/4 "HCLK max
    150 MHz, not recommended" for reads. So the E19 156 MHz build reads flash outside the RM range.
  - Flash data reads (FNV over the 32 KB image, 32 times) match the host at every SCK that keeps the chip running.
    V3F flash-code loop (ms) vs SCK: HCLK 96 MHz: /4 415, /2 218, /1 120; 120 MHz: /4 332, /2 175, /1 hangs;
    144 MHz: /4 277, /2 146, /1 resets the chip; 156 MHz: /4 255, /2 134, /1 resets the chip. RAM loop unaffected.
  - x24 + FPRE /2 = V3F 144 MHz, V5F 288 MHz, flash /2 (in RM range): selftest 11/11, SD incl. CMD6, ADC1 5.13 MS/s,
    HSADC 96 MHz 19.1 MS/s, DVP 75 MHz clean, 35 °C.
  - Flash at 96 MHz (SCK /1 at HCLK 96, above the RM 75 MHz recommendation) is marginal: one boot ran every check
    except `fcnt` (read 102.7 MHz for the RP's 12.5 MHz), the next hung on `fcnt`, and a runtime switch to /1 hung.
    At /2 `fcnt` reads +27.8 ppm again. The data-read checksum passed at /1 every time it ran: only code fetch fails.
- **E22 (DVP ring over two SRAM blocks):** odd slots in block 2 or 3, even in block 1, so the V5F reads the block
  the DMA is not writing: V5F check load 65.1 → 59.5 % (96 MHz, 1024-sample chunks), 71.5 → 67.3 % (128),
  78.4 → 79 % (64); 44.7 → 43.0 % at 156 MHz. Contention with the DMA costs at most ~6 points: the load is the shared
  bus rate (HCLK-paced reads, E19), not the block.
- **E24 (SD first read):** busy-waits of 1–200 µs before CMD17 (DMA armed) or after its response change nothing:
  all-RAM build 0/10 wrong at every delay, flash build 10/10 wrong at every delay (also 0 µs). The DMA never writes
  bytes 0..3 (0xEE prefill stays, ±64-byte guards untouched): the first word is dropped, not misplaced. The slow step is
  elsewhere. Function bisect (one SD function in flash each, `RP417_SD_FLASHFN`): sd_gap, sd_cmd, sd_wait_data in
  flash → 0/10 wrong; sd_read in flash → 10/10. So the slow step is inside sd_read before BLOCK_CFG (RST_LGC pulse,
  INT_FG clear, DMA_BEG1, TRAN_MODE writes). Position sweep (all-RAM build): a busy-wait of 2, 20 or 200 µs at ANY
  point between sd_read's entry (after the DAT0 check, before RST_LGC) and the BLOCK_CFG write → 10/10 wrong; after
  BLOCK_CFG (before or after CMD17) → 0/10. Also 1 µs–100 ms before the buffer prefill → 10/10, and a few added
  instructions in the test command flipped the no-delay case from 0/10 to 10/10.
  **Cause: register order.** WCH EVT `SD_ReadSingleBlock` writes BLOCK_CFG (0 first, then the count) and only then
  DMA_BEG1. With DMA_BEG1 written after BLOCK_CFG: 0/120 wrong in every build (RAM/flash code, 48/96 MHz) and at every
  delay. Bisect: zeroing BLOCK_CFG first alone does not help (10/10); the DMA address after BLOCK_CFG alone does (0/10).
  So a BLOCK_CFG write (with a count) evidently re-latches the SDMMC DMA pointer and on the first transfer after init a
  DMA_BEG1 written before it is not honoured for the first word unless the write lands within ~1 µs: write DMA_BEG1 last.
- **E23 (V5F runs the DVP ring alone):** V5F re-arms (DVP->DMA_BUFx from hart 1 works) and checks inline: 0 bad
  samples down to 64-sample chunks at 75 MS/s at 96 and 156 MHz (busy 57–71 % / 50–63 %); 32 fails. But the V3F's RAM
  "free" figure first read 6.3 % everywhere: a measurement error (GCC merged the 16 identical reference calls of a
  pure RAM function into one; fixed with a volatile argument). Recomputed: 1803 calls × 1.124 ms = 2.03 s at 96 MHz,
  2929 × 0.699 ms = 2.05 s at 156 MHz: the V3F runs at full speed while the V5F owns the stream. A pause of 0–100 nops
  between the V5F's DVP->IFR polls changes neither the V3F nor the stream: back-to-back polling of a peripheral
  register does not lock the V3F out (unlike a shared-RAM word, E17).

## 2026-12-02 — E20: shared SRAM split by 128 KB block (D98)
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-02-13-sram-split`. Decision: D98.
- **Setup:** `fw/ch32/rp417_sram_split.ld` cuts the shared 512 KB into 0x20100000 / 0x20120000 / 0x20140000 / 0x20160000:
  V3F RAM code + data + stack | DVP buffer | ADC/SD buffers | V5F mailbox. A/B against ch32fun's one-region layout
  (`RP417_SRAM_SPLIT=0`), same source, HCLK 96 and 156 MHz. RP PIO counter at 75 MHz on the DVP.
- **Learned:**
  - **DMA writes into the block holding the V3F's RAM code slow that code down:** at 96 MHz, 32-sample DVP chunks
    (one ROW_DONE per 427 ns) fail completely when `dvp_buf` shares block 0 with the code, and stream cleanly when it
    has its own block. With the V5F also checking, 64-sample chunks: 162 bad samples → 0; at 156 MHz 32-sample chunks
    checked by the V5F: 108 k bad → 0.
  - Confirms block-level contention (E19), now with three bus masters (V3F fetch, DVP DMA, V5F reads). The V5F's check
    load does not change (64–71 % at 96 MHz, 51–71 % at 156 MHz): it still shares block 1 with the DMA.
  - NOLOAD sections outside `.bss` are not zeroed by ch32fun's startup: anything that needs zero at reset there (the
    mailbox `magic`) must be cleared in `main()`.
  - The V3F stack now tops block 0 (0x20120000); `.data` + `.bss` use 5.9 KB of it.
- **Refs:** RM V1.8 §1 (512 KB shared SRAM, allocate in 128 KB increments); ch32fun `generated_CH32H417_.ld`;
  `fw/tools/bringup/sramsplit.py`.

## 2026-12-02 — E16–E19: V3F loops in RAM, V5F DVP checker, SD first read, V3F at 156 MHz (D94–D97)
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-02-12-ramloops-v5f-156mhz` (10 CH32 variant
  binaries + sources, `results.txt`). Decisions: D94, D95, D96, D97.
- **Setup:** board #1, 12 MHz HSE. Build switches: `RP417_RAMLOOPS` (polling loops in RAM or flash), `RP417_SD_RSTLGC`,
  `RP417_PLL_MUL` + `RP417_FPRE` (V3F prescaler). RP PIO counter at 75 MHz on the DVP; SD card read-only except the
  saved/restored LBA 0x400 window.
- **Learned:**
  - **V3F polling from RAM (E16):** ADC1 polling follows the ADC at every rate up to 4.0 MS/s, CPU limit ≈ 4.6 MS/s at
    HCLK 96 MHz (flash: 0.40–0.49 MS/s, CPU-bound everywhere); at 156 MHz it keeps up with 5.71 MS/s (80 MHz, 1.5
    cycles). DVP re-arm at 75 MHz: 32-sample chunks clean in a capture, 64-sample chunks for a 2 s stream (one ROW_DONE
    per 853 ns); from flash 256 failed. SD 1-block reads +5 % only, writes unchanged: ≈ 300 µs per read and
    ≈ 850 µs per write are the card's.
  - **V5F reads of shared RAM are paced by HCLK (E17/E19):** checking a 75 MS/s stream costs the V5F 64 % at
    96/384 MHz but 44 % at 156/312 MHz, ≈ 1.7 HCLK cycles per 32-bit word either way; a shared-RAM sum loop is also
    faster at 312 MHz (1485 µs) than at 384 MHz (1834 µs). No V5F D-cache (RM V1.8 §1, I-cache only, CSR 0xBC2), so
    DMA data is coherent for it.
  - **A V5F loop of back-to-back loads on one shared-RAM word locks the V3F out** (no console until reset), at both
    clocks and wherever the word sits; one `nop` between loads avoids it. Not in the RM.
  - **Shared SRAM contends per 128 KB block** (RM V1.8 §1: shared 512 KB allocated in 128 KB pieces): a V5F polling a
    mailbox in the block holding the V3F's RAM code (0x2010xxxx) slowed that code 2.1× (96 MHz) / 1.66× (156 MHz); with
    the mailbox in another block (0x20143740) the V3F time is identical at every polling rate. Only these two placements
    were tested: the 128 KB granularity is inferred from the RM, not measured. With the V5F checking at
    96 MHz, 64-sample DVP chunks still lose a few samples (212 in 150 M): the DVP buffer shares the code's block.
  - **SD first read after init (E18):** without the throw-away read, the first transfer misses bytes 0–3 (first DMA
    word) on every read with code from flash (48 or 96 MHz, with or without RST_LGC), on 4–6 of 10 from RAM at 48 MHz,
    never from RAM at 96 MHz. Timing-dependent; cause unknown.
  - **V3F at 156 MHz (E19):** FPRE /2 with PLL ×26 = 312 MHz; flash interface clock HCLK/4 (`FLASH_ACTLR_LATENCY_HCLK_DIV4`)
    as WCH/WeAct's 143.75 MHz V3F setup. Selftest 11/11, SysTick timebase exact, SD incl. CMD6, ADC1 at HCLK/2 = 78 MHz
    (5.55 MS/s), HSADC 78 MHz (15.5 MS/s; 312/3 = 104 MHz would exceed 96), DVP 75 MHz, die 36 °C. V3F RAM code ×1.62,
    **flash code slower** (255 vs 218 ms: flash clock 39 vs 48 MHz). Both cores run from the PLL (V5F via HPRE /1), so
    the V5F drops to 312 MHz. The E6 ×40 build ran SYSCLK at 480 MHz, over the DS 400 MHz V5F limit.
  - ch32fun `DELAY_US_TIME` = HCLK/8/10⁶ truncates (19 for 19.5 at 156 MHz): convert ticks with DELAY_MS_TIME.
- **Refs:** DS V1.9 (V3F ≤ 160 MHz, V5F ≤ 400 MHz, f_ADC ≤ 80 MHz); RM V1.8 §1 (SRAM blocks, I-cache), §3 RCC_CFGR0
  FPRE [17:16], RCC_PLLCFGR2 USBHSPLL_IN_DIV (/1–/32), §4.2.3.9 CACHE_STRTG_CTLR; WeAct LogicAnalyzerV2
  `system_ch32h417.c` (FPRE /2, flash HCLK/4); scripts `ramloops.py`, `dvpv5f.py`, `sdfirst.py`, `v5fload.py`.

## 2026-12-02 — E15: USBFS on a direct PC port, device-side IN timing (D92)
- **Commit:** see `.claude/commits.md` (E15). **Archive:** `fw/tests/2026-12-02-11-usbfs-direct`. Decision: D92.
- **Setup:** user moved J2 to a direct PC port (bus 1-1; the RP is now behind the dock hubs at 1-5.4.1). `usbfs.py 5`,
  twice per firmware. New `usbfs stat timing`: SysTick at each EP3 IN completion (handler entry) and at the re-arm →
  "wait" = re-arm → next completion (includes the packet's wire time), "dev" = entry → re-arm, histogram of waits.
  EP3 IN made ping-pong (two 64-byte buffers, UEP_DMA swapped, re-arm before the refill).
- **Learned:**
  - **OUT was hub-limited:** 770–775 kB/s behind the dock hub → **1011–1022 kB/s** direct (≈ 16 packets/ms), 0 errors.
  - **IN is host-limited:** 830–881 kB/s on either path. Device side: re-arm 2.47 µs after the completion with the
    single buffer, **1.25 µs with ping-pong, and the throughput did not change**: the next completion arrives 74–76 µs
    after the re-arm on average, never < 32 µs, max 176 µs. A 64-byte full-speed IN transaction is ≈ 52 µs on the wire,
    so the host (Linux xHCI + cdc_acm 64-byte reads) leaves ≈ 23 µs between packets → ≈ 13 packets/ms.
    Reaching the ≈ 1.2 MB/s full-speed ceiling would need a host-side change (bigger URBs / libusb bulk reads), not firmware.
  - **Code in `section(".data")` can fail to assemble** ("ignoring changed section attributes for .data", then "value
    of 260 too large for field of 1 byte") once a TU has both RAM functions and `.data` variables: the section gets
    data attributes. Use **`section(".data.ramcode")`** (the linker's `*(.data.*)` still copies it to RAM; GCC marks
    it executable). ch32fun's `.highcode` RAM-code section exists only for other families (TARGET_MCU_LD 8–10).
- **Refs:** USB 2.0 §5.8 (bulk full speed: ≤ 19 × 64 B per frame), ch32fun `fsusb.c` (IN completion path), `ch32fun.ld`.

## 2026-12-02 — E14: the V3F runs code ≈ 15× faster from RAM than from flash (D90)
- **Commit:** see `.claude/commits.md` (D89–D91 entries). **Archive:** `fw/tests/2026-12-02-10-adcdual-v5f-flash`.
  Decision: D90.
- **Setup:** one ALU loop (xorshift32 + sum, 10 instructions ≈ 30 bytes, no memory access, `v5f_bench_alu` in
  `fw/ch32/v5f.c`) compiled twice: in `.text` (flash) and in `.data` (copied to shared RAM at reset). 131072 iterations,
  timed with SysTick by `v5f bench alu|ram 20000`. Memory loop `v5f bench mem` (code in flash, 32-bit loads from RAM).
  FLASH_ACTLR SCK = HCLK/2 at 96 MHz (WCH EVT setting), `flashcfg ehmod 0|1` toggles enhanced read mode.
  Script `fw/tools/bringup/v5fbench.py`.
- **Learned:**

  | V3F loop, 131072 iterations | HCLK 96 MHz (×32) | per iteration | HCLK 48 MHz (×16, SCK = HCLK) |
  |---|---|---|---|
  | flash, EHMOD 0 (as before today) | 262.1 ms | 2.00 µs = 192 cycles | 284.0 ms (104 cycles) |
  | flash, EHMOD 1 (enhanced read) | 218.5 ms | 1.67 µs = 160 cycles | 240.3 ms |
  | RAM (`.data`) | **17.75 ms** | 135 ns = **13 cycles** | 35.50 ms (13 cycles) |
  | memory sum, code in flash, EHMOD 0 / 1 | 131.1 / 109.2 ms | 1.0 / 0.83 µs per word | 142.0 / 120.2 ms |

  - **RAM is 14.8× faster than flash at 96 MHz (12.3× with EHMOD), 8.0× at 48 MHz.** From RAM the loop runs at
    ≈ 1.3 cycles per instruction, i.e. the core itself is fine; from flash every iteration of a 30-byte loop costs
    ≈ 2 µs. **This matches the architecture in the RM:** only core 1 (the V5F) has an instruction cache (32 KB, RM V1.8
    §1 memory, p. 6); the V3F has an instruction prefetch buffer only (CSR 0xBC0 CPU_RUN_CTLR `pipe_acc`, §4.2.2.1),
    and the RM names the 512 KB shared SRAM as the V3F's "zero-wait code" area. Without a cache every taken branch
    refetches from flash. Why one refetch costs as much as ≈ 2 µs is **not explained (to verify with WCH)**.
  - **Flash-resident code barely speeds up with HCLK:** 48 → 96 MHz gives −8 % time (284 → 262 ms), RAM code gives
    exactly −50 %. A fixed flash access time per fetch, not the core clock, sets the speed.
    **Consequence: the test "same throughput at 48 and 96 MHz ⇒ not CPU-bound" (used for E9) is invalid on this chip**
    for code in flash. Vary the code location (flash vs RAM), not only the clock.
  - **FLASH enhanced read mode** (RM V1.8 §46.3: ACTLR EHMOD bit 7, needs the FPEC keys 0x45670123/0xCDEF89AB,
    ENHANCE_STATUS bit 6 confirms): −17 % on flash code, no effect on RAM code. It must be left before any flash
    erase/program and before Stop mode (RM); a reset exits it, so UART ISP (bootloader after `pwr cycle`) is unaffected.
    Now enabled at boot (D90).
  - **CSR 0xBC0 = CPU_RUN_CTLR** (RM §4.2.2.1: FPU instruction clock dividers in bits 31:20, `pipe_acc` prefetch in bits
    1:0): ch32fun writes 0x12370303 (reads 0x12370003), WCH startup 0x123703E1 (reads 0x123700E1); prefetch is on in both,
    and there was no measurable difference on either loop. Bits 9:8 do not stick. Prefetch cannot replace a cache.
  - **The E9 USB limit was this effect, not the hub.** Same cable, same dock hub (1-5.4.1), USBFS IRQ handler + CDC
    handlers moved to RAM (`FUSB_FROM_RAM`, ch32fun option, `.data` section on H41x): bulk IN 525 → **874–887 kB/s**
    (8.2 → 13.7 packets/ms), OUT 290–390 → **770–775 kB/s**, 0 errors. Full speed allows ≈ 1.2 MB/s (19 × 64 B per frame),
    so the remaining gap is still open (hub TT or device).
  - **Earlier "CPU-limited" numbers that are probably understated** (all ran from flash with EHMOD 0): ADC1 polling
    343–360 kS/s (D79 session); E9 USB (corrected above); DVP chunk re-arm by polling (256-sample chunks failed at 75 MHz,
    E1); SD per-command overhead (16 × 1-block reads/writes, D75/D77); every HCLK-scaling comparison of E6. DMA-only paths
    (ADC DMA rates, DVP streaming with ≥ 512-sample chunks, SD multi-block data) are not affected. Move each loop to RAM
    and re-measure before quoting a CPU limit.
  - **Rule (D90):** time-critical V3F code (ISRs, polling loops, re-arm paths) goes in RAM with
    `__attribute__((section(".data"), noinline))`; the shared RAM has room (`.bss` ends at 0x20142AB4 of 0x20180000).
- **Refs:** RM V1.8 §1 (SRAM areas, V5F 32 KB I-cache, I-Code prefetch), §4.2.2.1 (CPU_RUN_CTLR), §46.3–46.4.1 (FLASH
  enhanced read mode, ACTLR), WCH `ch32h417_flash.c` `FLASH_Enhance_Mode`,
  WCH `startup_ch32h417_v3f.S` (CSR 0xBC0), ch32fun `fsusb.h` `FUSB_FROM_RAM`.

## 2026-12-02 — E13: V5F core started; SD CMD6 overwrote 448 bytes of RAM (D90, D91)
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-02-10-adcdual-v5f-flash`. Decisions: D90, D91.
- **Setup:** ch32fun `StartV5F(fn)` (writes NVIC WAKEIP[1] = reset handler, SCTLR bit 5); ch32fun's reset code sends
  hart 1 to `_v5f_stack` (DTCM top) and to `fn`. `fw/ch32/v5f.c`: mailbox struct in shared RAM, V5F polls it; console
  `v5f start | stat | bench <alu|itcm|ram|mem> [n] | idle <nops>`. No printf on the V5F: ch32fun's `putchar` sends
  hart 1 to USART6 = PA12 = J2 D+.
- **Learned:**
  - **V5F runs at SYSCLK = PLL = 384 MHz** at ×32 (mcycle +38,400,640 in a 100.001 ms SysTick gate; DS: V5F ≤ 400 MHz),
    hart ID 1, SP 0x200FFFE0, up and writing the mailbox **52–62 µs** after `StartV5F`.
  - **V5F speed:** the ALU loop takes 6.0 cycles/iteration from flash and the same from ITCM (2.06 ms for 131072):
    **106× the V3F from flash** (EHMOD on), 8.6× the V3F from RAM. From *shared* RAM (`.data`) the V5F is slower:
    28 cycles/iteration. Memory loop over shared RAM: 5.4 cycles per word. So: V5F code in flash or ITCM, V3F
    time-critical code in shared RAM.
  - **The two cores do not slow each other** in these tests: V3F times identical with the V5F stopped, polling the
    mailbox flat out, or paced (0x100 / 0x10000 nops).
  - **SD CMD6 bug found by the V5F mailbox (D91):** after `sdhs` the mailbox read 0xFFFFFFFF and the V5F stopped.
    `sd_cmd6` restored `BLOCK_CFG = (512 << 16) | 1` after the 64-byte status read; RM §33.2.5: *"each time non-zero data
    is written to BKNUM, a data transfer is initiated"*. That armed a 512-byte receive into the status buffer; the next
    CMD6 status went into it: 64 bytes status + 8 bytes (the four lines' CRC16) + 0xFF up to 512 bytes, i.e. **448 bytes
    of `.bss` after the 64-byte buffer were overwritten at every `sdhs`** since D86, and the switch always ended with
    TRANERR (CRC), which `sdhs` had been told to accept. Fix: write BKNUM = 0. Now CMD6 switch returns 0 with no error
    flag, nothing past 64 bytes changes, and the V5F survives.
  - **This stray transfer was most likely also the D86 "leftover data" read glitch:** with the fix and the RST_LGC
    pulse removed, 14 mixed-length reads (1/2/3/7/32/64 blocks) were all clean. RST_LGC is kept as a cheap guard.
- **Refs:** ch32fun `ch32fun.c` (`StartV5F`, `start_v5f`, hart dispatch in the reset handler), `ch32fun.ld` (ITCM
  0x200A0000 128K, DTCM 0x200C0000 256K, V5F only), DS V1.9 (V5F ≤ 400 MHz), RM V1.8 §33.2.5 (BKNUM starts a transfer).

## 2026-12-02 — E12: dual ADC fast interleaved, 11.43 MS/s (D89)
- **Commit:** see `.claude/commits.md`. **Archive:** `fw/tests/2026-12-02-10-adcdual-v5f-flash`. Decision: D89.
- **Setup:** `adcdual <ch> <pre> <smp> [n] [flags]`: ADC1 CTLR1 DUALMOD = 0111 (fast interleaved, RM V1.8 §11.2.7), CONT
  and EXTTRIG on both ADCs, SWSTART on ADC1; ADC1 DMA moves 32-bit words (ADC2 in bits 31:16 = the earlier sample, ADC1
  in 15:0), halfwords swapped after capture so the stream is in time order. ADC clock = USBHS PLL / code (D87).
  `fw/tools/bringup/adcdual.py`; RP 100 kHz square on PA5, buffered DAC1 → PA4 for DC.
- **Learned:**
  - **Rate = f_ADC / 7 when T_conv = smp + 12.5 = 14 cycles:** ADC2 converts on the trigger, ADC1 7 ADC clocks later. 80 MHz,
    1.5 cycles: **11.428 MS/s** (RP square: 114.28 samples/period; SysTick 11.415 MS/s), evenly spaced. 68.6 MHz → 9.795,
    60 MHz → 8.571, HCLK/2 48 MHz → 6.857 MS/s, all within 0.01 % of theory.
  - **Longer sample times give uneven spacing:** 2.5 cycles → 10.667 MS/s with alternating 7/8-clock gaps, 3.5 → 10.000
    MS/s with 7/9 gaps (the pair period is smp + 12.5 cycles, the offset stays 7). For uniform 10 MS/s-class
    sampling use 1.5 cycles (80 or 68.6 MHz).
  - **Order is right:** 143 rising edges at 11.43 MS/s, 0 with a reversal, ADC buffers on or off.
  - **Noise/offsets:** per-ADC DC offsets vs a slow reference within ±12 LSB, sd 3.5–9.6 LSB (the USBHS-PLL clock
    noise of E11); merged stream sd 4.1–9.1 LSB; the ADC1/ADC2 mismatch tone at fs/2 is 0–2.9 LSB, i.e. below the noise.
- **Refs:** RM V1.8 §11.2.7 (fast interleaved mode, sample time < 7 cycles), §11 DMA in dual mode.

## 2026-12-02 — E11: ADC1 at 5 MS/s from the USBHS PLL (D87)
- **Commit:** see `.claude/commits.md` (E11 entries). **Archive:** `fw/tests/2026-12-02-9-adc-5msps`. Decision: D87.
- **Setup:** default build PLL ×32 (HCLK 96 MHz). `adcrun <ch> <code> <smp> <n> 0 <flags>` with flag 8: USBHS PLL on
  (PLLCLK/16 = 24 MHz ref, D84), calibration at /36, then CFGR0[15:11] = code; DMA, ADC_SMP_SEL for 2.5–5.5 cycles.
  `fw/tools/bringup/adc5m.py`; DC source = DAC1 → PA4 with the RP pins released (`hv off`).
- **Learned:**
  - **ADC clock from the USBHS PLL:** CFGR0 bit 31 ADCSRC = 1; bits 15:11 (PPRE2 + ADCPRE fields) = code, f = 480 MHz /
    (code + 5). Writing these bits did not disturb USART1 or anything else running.
  - **Rates match T_conv = smp + 12.5 cycles exactly** (−0.03…−0.09 %, the SysTick start overhead): 80 MHz → 5.71 / 5.33 /
    5.00 / 4.71 MS/s at 1.5 / 2.5 / 3.5 / 4.5 cycles; RP 100 kHz square on PA5 gives 49.99 samples/period = 4.999 MS/s.
  - **Noise comes with the USBHS-PLL clock source, not with speed:** DC sd 3–9 LSB at 60/68.6/80 MHz and 2.5–13.5 cycles
    (worst near code 300); HCLK/2 = 48 MHz gives 0.5 LSB at 7.5 cycles (2.4 MS/s) but 2–12 LSB at 1.5 cycles. Mean offsets
    vs the slow reference within ±5 LSB with the ADC buffer on.
  - **ADC input buffer off + unbuffered DAC source at 5 MS/s = wrong values** (+365 / +50 / −173 LSB at codes 300 / 2048 /
    3800): 3.5 cycles (44 ns) cannot charge the sample cap from a high-impedance source. Keep the ADC buffer on or drive
    the pin from a low impedance.
- **Refs:** RM V1.8 §11 (ADC clock ≤ 80 MHz, SAMPTR / ADC_SMP_SEL tables, AUX register), WCH EVT `ADC/ADC_DMA`
  (`RCC_ADCCLKConfig(USBHSPLL)`, `RCC_ADCUSBHSPLLCLKAsSourceConfig(RCC_USBHS_Div6)`), `ch32h417_rcc.h` RCC_USBHS_DivN.

## 2026-12-02 — SD high-speed at HCLK 96/120 MHz: sample edge and leftover read data (D86)
- **Commit:** see `.claude/commits.md` (D86 entries). **Archive:** `fw/tests/2026-12-02-8-sd-hs-fix`. Decision: D86.
- **Setup:** `sdtune` (TUNE registers), `sdcheck` now also counts differing bytes still equal to the prefill;
  `fw/tools/bringup/sdtune.py` (sweep), `sdhs_verify.py` (first reads + 10 MB streams), builds ×16/×32/×40.
- **Learned:**
  - **`NEGSMP` (falling-edge sampling) is wrong for high-speed mode:** at PLL ×32 (SD 48 MHz = 384/8) it gives CRC
    errors (INT_FG 0x0002/0x0001); at ×16 (192/4) it happens to pass. Rising-edge sampling or `PHASEINV` pass at every
    clock. TUNE_DATI (0–15 × 0.1 ns) changes nothing at this frequency.
  - **The SDMMC keeps data across reads:** in high-speed mode the first read of a *different length* after a CMD18
    either returns wrong data in its 3rd block from byte ≈ 240 (×16) / ≈ 364 (×32) / ≈ 216 (×40), with no error flag, or
    fails with INT_FG 0x8080 (single block after multi). A second read of the same length is clean. **Pulsing
    `CONTROL.RST_LGC` before every read removes it** (72/72 mixed-length reads clean at three clocks). Likely cause:
    the block the card streams before CMD12 lands in the controller.
  - ⚠️ The first sweep run (archive `results.txt` section 1) marks two ×16 rows PASS (NEGSMP 1, PHINV 0, DATI 8/f), but
    those rows show 470 bad bytes: a substring-match bug in the script. Nothing passed in that run; section 2 is valid.
  - Throw-away reads only hide it until the next length change; warm-up reads in `sdhs` were tried and dropped.
  - 48 MHz high-speed after D86: reads 11.5–12.0 MB/s, 10 MB cyclic write streams verified at 48/96/120 MHz HCLK.
  - SD clock 96 MHz (PLL ×32, divider 4, 2× the spec maximum) still read 16.4 MB/s and passed a 10 MB verified stream on
    this card: margin exists, not to be relied on.
  - E5 caveat: its 48 MHz runs saved the test window with a read whose length differed from the previous one, so the
    "restored" window (LBA 0x400…, unused gap before the FAT32 partition) may hold a few hundred altered bytes. The
    partition itself was never written.
- **Refs:** RM 33.3.4 (CONTROL: NEGSMP bit 5, RST_LGC bit 4, ALL_CLR bit 2), 33.3.14–16 (TUNE_*); SD Physical Layer
  spec, high-speed timing (output on the rising edge, tODLY ≤ 14 ns).

## 2026-12-02 — E9: USBFS device on J2 (ch32fun fsusb on the H41x)
- **Commit:** see `.claude/commits.md` (E9 entries). **Archive:** `fw/tests/2026-12-02-7-usbfs`. Decision: D85.
- **Setup:** `fw/ch32/fsusb.c` (ch32fun 2ce2cf5 + H41x port), `usbfs_test.c` CDC ACM (EP2 OUT, EP3 IN, 64-byte packets),
  console `usbfs on|off|stat`, host `fw/tools/bringup/usbfs.py`. J2 on a dock (bus 1-5.4.1, two USB2 hubs).
- **Learned:**
  - **The H41x USBFS SIE is the CH32L103 one** (USBFSD_TypeDef with 32-bit UEPn_DMA, UEPn TX_LEN/TX_CTRL/RX_CTRL in 4-byte
    strides, UEP5_6_MOD/UEP7_MOD): ch32fun's L103 path works unchanged once the clock is set. ch32h41xhw.h lacks the
    generic DEF_UEP*/DEF_USBD_UEP0_SIZE constants (added in fsusb.h).
  - **USBFS clock:** RCC CFGR2 USBFSSRC (bit 20) = USBHS PLL, USBFSDIV (bits 19:16) = 7 → /10 = 48 MHz; HBPCENR bit 17
    (USBOTGEN). No UTMI clock needed for USBFS. The USBHS PLL from PLLCLK/8 (D84) is accurate enough: first-try enumeration.
  - Enumeration ≈ 1.0–1.1 s after `usbfs on`; `BASE_CTRL = RESET_SIE|CLR_ALL` drops the pull-up and the host sees the
    disconnect in ≈ 0.25 s. Re-running USBFSSetup on a live device makes it re-enumerate (the old tty disappears: EIO).
  - **Bulk throughput:** IN 525–530 kB/s (≈ 8.2 packets/ms), OUT 290–390 kB/s (host writes of 64 B…64 KB), 0 word gaps
    and 0 continuity errors over 2.7 MB + 1.8 MB. **Identical at HCLK 48 and 96 MHz**, so not CPU-bound; ≈ 1 packet per
    125 µs microframe suggests the dock hub's transaction translator (not checked on a direct port yet).
- **Refs:** ch32fun `extralibs/fsusb.c`, `examples_usb/USBFS/usbfs_cdc_tty`; WCH EVT `USBFS/DEVICE/CH372Device`
  (`USBFS_RCC_Init`: USBHS PLL / 10, `RCC_HBPeriph_OTG_FS`); `ch32h417_rcc.h` (RCC_USBFS_Div10 = 7).

## 2026-12-02 — E2 prerequisite: USBHS PLL from the 12 MHz HSE
- **Commit:** see `.claude/commits.md` (E2 PLL entry). **Archive:** none yet (no USB firmware; `usbpll` is in the next
  archive). Decision: D84. **Results:** `fw/tests/2026-12-02-6-sd-stream-clocks/e2_pll.txt`.
- **Setup:** `usbpll <src> <div> <ref>` writes RCC PLLCFGR2 (USBHSPLLSRC bits 1:0, REFSEL 3:2, IN_DIV 12:8 = div − 1),
  sets USBHS_PLLON, then UTMION; MCO source 0x08 = UTMI, counted by the RP (`freq 34 1000`).
- **Learned:**
  - **The USBHS PLL multiplies by 480 MHz / REFSEL, whatever the input:** UTMI = 60 MHz × f_in / f_ref. Measured
    29.999 MHz for 12 MHz in with REFSEL 24 MHz and 28.799 MHz with REFSEL 25 MHz, both at the HSE's −27 ppm.
  - **PLLCLK / 8 = 24 MHz with REFSEL 24 MHz therefore gives the correct 60 MHz UTMI** on rev A without the 25 MHz
    crystal (the RP PIO counter can't count 60 MHz: it reads an alias near 30 MHz).
  - **RCC USBHS_PLLRDY is not a validity check:** it sets 171 µs after PLLON for every setting tried, including inputs at
    half the reference frequency.
  - HSI as source: UTMI ×1.004 (HSI 25.10 MHz) = 4000 ppm, far outside USB's ±500 ppm.
- **Refs:** WCH EVT `USBHS/DEVICE/CH372Device` (`USBHS_RCC_Init`: HSE, 25 MHz ref, /1); WCH lib `ch32h417_rcc.c/.h`
  (RCC_MCO_UTMI = 0x08, RCC_USBHSPLL_*).

## 2026-12-02 — E5: SD as capture storage, CMD6 high speed; E6: clock headroom 48/96/120 MHz
- **Commit:** 72fe197. **Archive:** `fw/tests/2026-12-02-6-sd-stream-clocks` (three CH32 binaries). Decision: D83.
- **Setup:** `sdstream` writes 64- or 32-block chunks cyclically over a 256-block window (saved in RAM, restored after),
  timing each `sd_write`; card = the 29.8 GB SDHC of board #1. E6: firmware rebuilt with `RP417_PLL_MUL` 16/32/40.
- **Learned:**
  - **Write latency is bimodal:** 32 KB writes take 3.6–4 ms at 24 MHz (2.5–2.8 ms at 48 MHz), and 1–3 times per
    100 MB the card stalls ≈ 150 ms (a few 33–131 ms stalls at 24 MHz). A capture pipeline needs ≥ 150 ms of RAM buffer
    at its data rate (e.g. 1.2 MB at 8 MB/s), beyond the CH32's 1 MB SRAM at full SD speed.
  - **CMD6 switch status ends with TRANERR (CRC error)** although the 64 status bytes are valid (function 1 selected):
    the card changes its output timing while sending the block. Accept it when the status says so.
  - **After CMD6 high speed, SDCLK 48 MHz works at PLL ×16 (div 4) but not at PLL ×32/×40 (div 8/10)**: response CRC
    errors, then timeouts until re-init. 48 MHz in default-speed timing (no CMD6, out of the SD spec) works at every PLL,
    with or without CLK_DIV PHASEINV except 48 MHz + PHASEINV at ×32. Same SDCLK, different result → the controller's
    sampling depends on the SYSPLL/divider, not only on SDCLK. Tuning registers (TUNE_DATI/CLK_CMD) not tried yet.
  - **The V3F runs at 96 and 120 MHz from the 12 MHz HSE** (PLL ×32 = 384 MHz, ×40 = 480 MHz, HCLK = PLL / 4) with
    flash latency HCLK/2: selftest 11/11, UART fine, SysTick timebase exact (`fcnt` of the RP clock identical to 0.4 ppm).
  - **ADC1 follows HCLK:** ADC clock HCLK/2 = 48/60 MHz gives 3.42/4.28 MS/s (DS: f_ADC 14–80 MHz, 5 MS/s at 80 MHz).
    At 60 MHz the noise on the PC0 bias grows to 14 LSB p-p (6 at 24 MHz).
  - Faster HCLK shortens the DVP polling loop: 256-sample chunks at 75 MHz gave 58 / 19 / 2 bad steps at 48/96/120 MHz.
  - Die temperature +1 °C from 48 to 120 MHz HCLK (V5F not running).
- **Refs:** SD Physical Layer spec §4.3.10 (CMD6); RM V1.8 ch. 33 (CLK_DIV, PHASEINV, tuning), RCC; WCH EVT
  `system_ch32h417.c` (480 MHz option, flash latency); `fw/tools/bringup/sdstream.py`, `clockspeed.py`.

## 2026-12-02 — E3: DAC → ADC loopback, ADC1 calibration; E4: crystals, temperature sensor, VREFINT
- **Commit:** 0e9e9ba. **Archive:** `fw/tests/2026-12-02-5-dac-adc-clocks`. Decision: D82.
- **Setup:** DAC1 → PA4 / DAC2 → PA5 (DS V1.9 Table 2-2-3), read by ADC_IN4/IN5 (ADC1, 6 MHz, ADC_BUFEN on, 55.5 or
  239.5-cycle sampling, 16 readings per code). RP HSYNC/VSYNC (33 Ω on the same nets) released with `hv off` (input
  buffer off) or `hv z`. E4: MCO = HSE counted by the RP; RP PIO PCLK and Si5351 CLK1 counted by TIM8_ETR.
- **Learned:**
  - **DAC registers as in ch32fun:** CTLR EN1 bit 0, BOFF1 bit 1 (channel 2 at +16), R12BDHR1/2; no trigger needed:
    DOR follows DHR at once. Clock: RCC HB1PCENR bit 29. Pin in analog mode.
  - **Unbuffered DAC + ADC1 chain:** gain within 0.04 %, INL ±1–3 LSB as 128-code means, with the same small steps
    near codes 1024/2048/3072 on both channels. **Buffered DAC:** gain +0.4 %, a ±10 LSB bow whose shape changes from
    run to run (not settling: 512 µs per code is no better). DS V1.9 gives DAC INL ±4 / DNL ±2 LSB.
  - Output range: code 0 reads 3–7 LSB, code 4095 reads 4090–4094 (DS: buffer on 0–8 mV … 3.29 V).
  - **ADC1 calibration is bimodal:** with a fixed input (DAC 0x800 unbuffered), each reset + calibration gives a reading
    of either ≈ 2040 or ≈ 2055 (spread 15–17 LSB over 10 runs), identical within one calibration (10 × 2056). Enabling
    ADC_BUFEN before the calibration does not change this. Calibrate once, then reference to VREFINT or a DAC code.
  - Single ADC readings show occasional 6–9 LSB spikes (more above code 3000), so per-code DNL needs more averaging than
    16 readings. Sums must fit the uint16 buffer (16 × 4095).
  - RP2350 pad input buffer on or off (E9) made no visible difference on the buffered DAC; with the unbuffered DAC the
    top 128 codes moved by about 4 LSB, within run-to-run spread. Keep `hv off` for analog use anyway.
  - **Temperature sensor (ADC_IN16) and VREFINT (ADC_IN17)** need TSVREFE (CTLR2 bit 23) and ≥ 17.1 µs sampling: Vsense
    1.360 V → 34 °C with the DS typical V25 1.40 V and −4.3 mV/°C (±12 °C absolute). VREFINT 1.197 V at AVDD = 3.30 V
    (RP monitor), DS 1.17/1.21/1.24 V; so VREFINT can't refine AVDD beyond ±2.5 %.
  - **Crystals, board #1:** CH32 HSE (Y2) −27.5 ppm vs RP XOSC (Y3); Si5351 (Y1) −4.6 ppm vs Y3, +22.8 ppm vs HSE. The
    CH32 counting the RP clock and the RP counting the CH32 clock agree to 0.4 ppm, so TIM8_ETR (/8 prescaler, 2 s) and
    the RP PIO counter (≥ 1 s) are both trustworthy at the sub-ppm level.
- **Refs:** RM V1.8 §11.2.6, DAC chapter; DS V1.9 Table 3-5, DAC and temperature-sensor tables; WCH EVT
  `DAC/DAC_Normal_OUT`; `fw/tools/bringup/dacadc.py`, `clocks_ts.py`.

## 2026-12-02 — E1: gapless DVP capture up to 75 MS/s
- **Commit:** 05e0380. **Archive:** `fw/tests/2026-12-02-4-dvp-gapless`. Decision: D81.
- **Setup:** RP PIO counter (pio0, `mov pins, ~x side 0` / `jmp x-- side 1`, PCLK = 150 MHz / 2 / div) on GPIO20–29 +
  PCLK GPIO30 → CBTLV3257 switch → CH32 DVP pins (DS V1.9 Table 2-2-23, AF11/13/15). HSYNC/VSYNC = RP GPIO31/32 static
  levels (`hv`). DVP 10-bit, JPEG mode, COL_NUM = chunk, DMA BUF0/BUF1. HCLK 48 MHz, CPU polls IFR.
- **Learned:**
  - **The DVP needs a VSYNC inactive→active edge after enable, then stores from the next HSYNC rising edge**, even in
    JPEG mode. VSYNC alone: STR_FRM (IFR 0x01) and an empty FIFO forever. HSYNC already high at the frame start: no data
    either. Polarity bits (CR0 0x02/0x04) only invert which level counts as active.
  - With VSYNC low (V_POLAR = 0) and HSYNC high held static afterwards, the stream never stops: ROW_DONE every COL_NUM
    samples, buffers alternate BUF0/BUF1 starting at BUF0.
  - **A buffer address can be rewritten while the other buffer fills** (WCH example does the same): re-pointing the
    just-finished buffer to chunk k + 2 gives one linear, gap-free capture.
  - **Throughput:** bit-exact 64 K captures 1–75 MHz; 2 s streams (150 M samples at 75 MS/s = 150 MB/s into RAM)
    with 0 bad chunks and no FIFO overflow (IFR 0x08 never set). 75 MHz is the RP's PIO limit, not the DVP's (RM: PCLK ≤ 96 MHz
    for sensors, DS: DVP 150 MHz).
  - **The CPU poll loop is the limit for short chunks:** 256-sample chunks at 75 MHz (3.4 µs) lost data at 23 chunk
    boundaries; ≥ 512 samples are safe at 48 MHz HCLK.
  - 10-bit samples are zero-extended to 16 bit as the RM says (no value > 0x3FF in 150 M samples).
  - STATUS after stop often shows 0x11 (FIFO_RDY + count 1): a sample left in the FIFO, harmless.
- **Refs:** RM V1.8 ch. 29; WCH EVT `DVP/DVP_UART`; `fw/ch32/dvp.c`, `fw/tools/bringup/dvpcap.py`.

## 2026-12-02 — ADC1 and HSADC speed, step response, noise
- **Commit:** 118ba79. **Archive:** `fw/tests/2026-12-02-3-adc-hsadc-speed`. Decision: D79.
- **Setup:** RP PWM square wave on VSYNC (RP GPIO32 → 33 Ω → CH32 PA5 = ADC_IN5). CH32 ADC1 continuous with DMA; HSADC with DMA.
  HCLK is 48 MHz, PLL_CLK is 192 MHz (12 MHz HSE × 16).
- **Learned:**
  - **ADC1 conversion time = sample time + 12.5 ADC clocks**, exactly as in RM V1.8 §11. All codes measured at their
    theoretical rate (1.5 → 14 clocks … 239.5 → 252 clocks).
  - **ADC clock from HCLK is HCLK / 2, 4, 6 or 8, so at most 24 MHz here** → 1.714 MS/s. The datasheet allows 14–80 MHz and
    5 MS/s. 80 MHz needs the USBHS PLL source (WCH example: USBHS_PLL / 6), not reachable with the 12 MHz HSE as configured.
    HCLK/4 and HCLK/8 (12 and 6 MHz) are below the 14 MHz minimum but still convert.
  - **ADC1 needs DMA above about 360 kS/s:** a CPU polling loop at 48 MHz tops out there.
  - **The DMAMUX field for DMA1 channel 1 is field 0** (WCH lib `DMA_MuxChannel1` = 0). ADC1 is request 120 (0x78),
    written as 0x77 (request − 1).
  - **Step response:** with a stiff source (RP pin + 33 Ω), a full-scale step settles within one sample even at
    1.5 cycles (62.5 ns). A square wave up to 800 kHz is tracked at full swing at 1.714 MS/s.
  - **Input buffer (CTLR1 ADC_BUFEN) matters with a high-impedance source.** On PC0 (10 k/10 k bias, about 5 kΩ) noise is
    sd 1.2 LSB with the buffer and 28.6 LSB (+11 LSB offset) without it at 1.5 cycles. WCH's DMA example turns the buffer
    off for speed, so do that only with a driven input.
  - **HSADC: T_conv = 5 clocks (1 sample + 4), clock = PLL_CLK / (CLKDIV + 1).** Measured 3.83 / 9.57 / 19.1 MS/s at
    19.2 / 48 / 96 MHz. At 192 MHz (above the 100 MHz limit) it runs at 38 MS/s but the data is garbage.
  - **HSADC needs a low-impedance source:** sd 8–9 LSB (10-bit) on the 5 kΩ PC0 bias at every clock (no input buffer,
    1-cycle sample).
  - **The HSADC can read a pin that is a digital output:** PC2 (D7 red LED) reads 1015–1023 when driven high and 0 when
    driven low. Useful as a self-test stimulus.
  - The HSADC DMA writes straight to memory (ADDR0, DMA_LEN samples − 1); no DMAMUX is involved.
- **Refs:** RM V1.8 ch. 11 (ADC), ch. 12 (HSADC), DMAMUX request table; DS V1.9 ADC/HSADC characteristics; WCH EVT
  `ADC/ADC_DMA`, `HSADC/HSADC`; `fw/tests/2026-12-02-3-adc-hsadc-speed/results.txt`.

## 2026-12-02 — Si5351 → capture path, counter → DVP pins, TIM8_ETR, ADC1 first read
- **Commit:** 82ecf6f. **Archive:** `fw/tests/2026-12-02-2-sd-features`. Decision: D76.
- **Learned:**
  - TIM8 external clock mode 2 on PF2 (TIM8_ETR = AF3) with the /8 ETR prescaler counts a 100 MHz PCLK at 48 MHz SYSCLK.
  - All 11 capture-bus pins (PE0 PE1 PB13 PE3 PE4 PF14 PE5 PE6 PF4 PF3 PB12) work as GPIO inputs through the CBTLV3257 switches.
  - SDMMC, TIM8 and the capture pins all work at their default function or a single AF without remapping.
  - ADC1 single conversions with the WCH init sequence (reset calibration, calibration with ≥ 1 µs sampling) read the
    PC0 bias at 1.652 V (3.3/2).
- **Refs:** `/TODO.md` bring-up table, `fw/tools/bringup/features.py`.

## 2026-12-02 — microSD on the SDMMC controller
- **Commits:** cadbb4f (read path), 82ecf6f (writes), 5ed38cf (card detect). **Archive:** `fw/tests/2026-12-02-2-sd-features`. Decisions: D75, D77.
- **Learned:**
  - The SDMMC block is the CH569 EMMC controller (same registers). SDMMC is the default function of PC8–PC12/PD2, so
    AF push-pull is enough. The SWPMI transceiver must be bypassed (`SWPMI->OR` bit 0).
  - SDCLK = SYSPLL / DIV in high-speed mode, or / DIV / 64 in low-speed mode. SYSPLL = PLL_CLK = 192 MHz here.
  - **The controller does not space commands:** at the about 100 kHz init clock, back-to-back commands gave index errors
    on CMD3/CMD7. Wait for CMD high plus ≥ 16 clocks before each command.
  - **The first DMA transfer after init leaves bytes 0–3 and 0x1F0–0x1FF unwritten**; later transfers are complete.
    Workaround: a throw-away read. Cause unknown.
  - Single-block read: CMD17 (a 1-block CMD18 never raises TRANDONE, rp569). Single-block write: TRAN_MODE bit 6 set
    for one block only.
  - Speeds at 24 MHz: read 7.4 MB/s, write 8.1 MB/s with 64-block chunks. 48 MHz reads are clean but need CMD6 to be in spec.
  - SD_CD (PD0, 47 k pull-up): 0 = card in, 1 = no card.
- **Refs:** `fw/ch32/sd.c`, `.claude/SPEC.md` §9a, kelu124/rp569 `SD.c`.

## 2026-12-02 — Programming, clocks, identity
- **Commits:** d093923, 628a21a. **Archive:** `fw/tests/2026-12-02-1-bringup-selftest`. Decisions: D72, D73.
- **Learned:**
  - ISP identity of the QFN88 CH32H417MEU6: device_type 0x28, chip_id **0x71** (wchisp knows only QEU6 = 0x70),
    BTVER 2.40.
  - The bootloader listens on **UART PA9/PA10 at 115200 after every power-up, blank or programmed**; a power cycle is the
    BOOT entry (no BOOT0 pin). USB ISP on PA11/PA12 only works on a blank chip on rev A (D+ needs a pull-up).
  - The UART ISP protocol is the wchisp one (`57 AB` frames; XOR key = 8 × sum of the UID, last byte + chip_id).
    The ISP_KEY checksum and a negative verify on a blank chip validate a new flasher.
  - ch32fun H41x clock: SYSCLK = HSE / 4 × 16 (48 MHz with a 12 MHz HSE). The PLL runs at HSE × 16 = 192 MHz
    (PLLCFGR 0x80000030) and feeds SYSPLL/SDMMC/HSADC.
  - MCO sources measured: HSI 25.10 MHz, HSE, PLL/2. A UART answering at a fixed ratio of its baud means a wrong HSE assumption.
  - SDI over 1-wire SWIO is unreliable on rev A (no pull-up): only the first session after a power cycle works.
    minichlink reports "Unknown chip type" (HARTINFO 0x00212340).
- **Refs:** `fw/tools/wchuart.py`, `.claude/LESSONS.md`, `/TODO.md`.
