# CH32H417 learnings — experiments log

One entry per experiment on the CH32H417MEU6 (rp417 rev A). Each entry gives the date, the commit, the firmware archive
(`fw/tests/`), and what we learned about the chip. Newest first. Process lessons (how to work) are in `.claude/LESSONS.md`;
decisions are in `.claude/DECISIONS.md`. A Stop hook (`.claude/hooks/ch32-learnings.py`, D80) asks for an entry here
whenever CH32 firmware or bring-up scripts changed in a session and this file did not.

Format: `## YYYY-MM-DD — title` · **Commit** · **Archive** · **Setup** · **Learned** (facts, with numbers) · **Refs**.

---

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
