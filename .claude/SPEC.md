# rp417 — CH32H417 test board supervised by an RP2350

Status: **rev A schematic + draft layout in `hw/`** (last update 2026-11-13)

All decisions are logged in `.claude/DECISIONS.md` (Dxx IDs).
Block diagrams (mermaid), pin plans, BOM and area budget: `docs/design/block-diagram.html` (rev A, redrawn 2026-11-13
for D22–D42; open points listed there as P3).

## 0. Guiding constraint (D22)

**As simple as possible, minimal BOM.** Every part must earn its place: prefer firmware, CH32/RP2350
on-chip resources, fewer rails and fewer connectors over extra ICs. Pending proposals are re-evaluated
against this, and earlier decisions may be revisited where they cost many parts.

## 1. Intent

A dev board to push the CH32H417 to its limits (USB3 throughput, parallel capture,
ADC rates, SD/SDIO) with **automated tests**: the RP2350 acts as supervisor/test
fixture, both chips are connected to the host PC over USB, so a PC script can
power, reset, flash, stimulate and measure the CH32 without manual intervention.

The board must also work **without the RP2350** (CH32 standalone).

## 2. Requirements (as stated by the user)

| # | Requirement | Status |
|---|-------------|--------|
| R1 | RP2350 controls CH32 power and reset | agreed |
| R2 | RP2350 programs the CH32 | **decided: minichlink + RP2350 "funprog" programmer** — see §4 |
| R3 | CH32 USB3 (SuperSpeed) connector + a USB2 connection | agreed — see §5 (shared-USB-C idea dropped) |
| R4 | RP2350 ↔ CH32 links: UART, I2C, QSPI, plus GPIO "logic" lines | agreed — QSPI: CH32 is master-only (RM V1.8 ch. 37: flash interface, no slave mode) → RP PIO slave (D38) ✅ |
| R5 | CH32 SD card via SDIO/SDMMC | agreed |
| R6 | ADC10065 (10-bit, 65 MSPS) parallel output into the CH32 | agreed — purpose: **data throughput** tests; CH32-only, jumper-selected input (D30) |
| R7 | Signal generator piloted by the RP2350, feeding the ADC10065 | **changed (D31): AD9851 dropped, Si5351 filtered output** |
| R8 | A stimulus also feeds the CH32's own ADCs: 12-bit ADC (5 MSPS) **and** 10-bit HSADC (20 MSPS) | agreed — fed from the generator / external net (D35) |
| R9 | Back-feeding protection on both chips (power rails and I/O) | agreed — see §6 |
| R10 | Board usable without the RP2350's USB host link (RP2350 is **permanently on board**) | **decided** — see §7 |
| ~~R11~~ | ~~On-board WCH-LinkE~~ | **removed for now** (2026-11-12) |

## 3. Verified CH32H417 facts that drive the design

Source: `datasheets/CH32H417DS0_V1.9_en.md` (V1.9; was checked on V1.4 first), `datasheets/CH32H417RM_V1.8_en.md`, `datasheets/CH32H417_EVB_Reference_EN.md`,
`datasheets/CH32H417_UHSIF_RM_EN.md`.

- **Package: CH32H417MEU6 (QFN88, 10 × 10 mm, 0.4 mm pitch)** (D54, user-supplied; supersedes the QFN128 choice D12).
  BOOT/ISP: QFN128 + QFN88 yes, QFN68 (WEU) **no** (`CH32H417_EVB_Reference_EN.md` §ISP table). QFN88 UART ISP = **PA9/PA10**.
  QFN88 lacks PE2, PE7, PF13, PA6, PA8, PB6, PB7, VREFP, VBAT (DS V1.9 pin table).
- **Lot number:** DS V1.4 said lot-digit-5 = 0 parts lack GPHA/Ethernet/SerDes/CAN; **V1.9 no longer says so**.
  The EVB reference still says WCHISPTool download needs digit 5 ≠ 0 → check on receipt.
- **No BOOT0 pin.** Bootloader entry (56 KB system flash):
  - USB ISP on **USBFS PA11 (DM) / PA12 (DP)**: at power-on, DP high + DM low ⇒ BOOT mode.
    DP must not stay pulled up afterwards.
  - UART ISP on **PB6 (TX) / PB7 (RX)** on QFN128, **PA9 (TX) / PA10 (RX) on QFN88 (our part)**, "key-free": tool waits, power-cycle enters BOOT.
    Needs an option bit enabled (factory default: enabled).
  - Blank chip enters BOOT automatically.
  ⇒ **controlling CH32 power is itself the programming mechanism.**
- **Debug (SDI):** 1-wire SWIO (default) or 2-wire SWDIO/SWCLK.
  **PB9 = SWIO/SWDIO/USBHS_DM and PB8 = SWCLK/USBHS_DP** — the debug pins *are* the USB2
  high-speed pins. The WCH EVB routes them to both the USB connector and the SWD header.
- Three USB controllers: **USBSS** (5 Gbps, SSTX/SSRX A/B, polarity swap supported),
  **USBHS** (480 Mbps, PB8/PB9), **USBFS** (12 Mbps, PA11/PA12, also OTG).
- **DVP:** 8/10/12-bit, PCLK up to 150 MHz, VSYNC/HSYNC sync. ADC10065 at 65 MHz → fits.
  RM §29: 10/12-bit samples are zero-extended to 16 bit (65 MSPS ⇒ 130 MB/s); lines alternate
  between DMA BUF0/BUF1 (COL_NUM samples per line, ROW_NUM lines per frame); snapshot or
  continuous mode (RB_DVP_CM). **Gapless capture proven on board #1 (D81, E1): 150 M samples at 75 MS/s, 0 errors.**
- **UHSIF:** 8/16/24/32-bit, clock ≤125 MHz (derived from SYSCLK), 500 MB/s theoretical,
  pins UHSIF_PORT[47:0]. Alternative capture path.
- **ADC:** 2 × 12-bit, up to 5 MSPS, 16 ext channels. **HSADC:** 10-bit, 20 MSPS, 7 channels
  (HSADC_IN0..6). PC0..PC3 are both ADC_IN10..13 *and* HSADC_IN0..3 → one conditioned DDS
  signal can reach both converters (but PC0..PC3 are also UHSIF pins).
- **SRAM 896 KB:** 128 KB ITC + 256 KB DTCM (core V5) + 512 KB shared. Buffer budget for streaming.
- Timers are STM32-style (TIM1 ETR on PE7/PA12) → ADC clock can be counted by a timer.
- VDDA/VREF: ≥3.0 V recommended when using HSADC.

Claims from `.claude/userinputs/tocheck.md` — checked:
| Claim | Verdict |
|-------|---------|
| UHSIF 32-bit, 125 MHz, 500 MB/s | ✅ datasheet + UHSIF manual |
| DVP max 12-bit @ 150 MHz | ✅ |
| 896 KB SRAM | ✅ (split, see above) |
| USB3 measured ~450 MB/s | ⚠️ marketing/EVB figure, not in datasheet — to measure ourselves |
| WeAct LA 16 ch @ 200 MHz uses UHSIF | ❓ unverifiable (closed firmware); not needed for us |
| Timer ETR external clock / one-pulse mode | ✅ ETR pins exist; details need the Reference Manual |
| DVP continuous gapless capture | ✅ measured on board #1 (D81): RP counter 1–75 MHz, 10-bit JPEG mode, BUF0/BUF1 ping-pong, 2 s / 150 M samples at 75 MS/s with no gap or FIFO overflow |

## 4. Programming the CH32 (R2) — decided 2026-11-12

**Primary: minichlink on the host, RP2350 as the programmer.**
- ch32fun's `minichlink` already knows the CH32H417 (`chips.c`: model 0x4170, flash 960 KB @0x08000000,
  bootloader 56 KB @0x1FFF0000, options @0x1FFFF800, RAM 896 KB @0x200A0000).
- minichlink supports "funprog" programmers: a portable core (`minichlink/funprog/`:
  `funprog_rvswdio.h` + `funprog_logic.h`) that bit-bangs **both 1-wire SWIO and 2-wire RVSWD**.
  Existing ports: ESP32-S2, CH32V003, CH570. Host side: `pgm-esp32s2-ch32xx.c` (USB HID).
- RP2350 firmware = a funprog port (`funprog_config.h`, `funprog_port.h`, `bitbang_rvswdio.h`,
  possibly PIO-based) exposed as one interface of the RP2350's composite USB device, next to
  the test-control interface. ch32fun included as a git submodule.
- Wiring: SWIO/SWDIO = PB9, SWCLK = PB8 (shared with USBHS — via the USB switch, §5), plus NRST.
- ⚠️ To verify on hardware: funprog + H41x flash path (minichlink lists the chip, no H417 report seen yet).
- Implemented in `fw/rp` v0.1 (D71, §9a): `minichlink -c 0x12090001 -C funprog -w fw.bin flash -b`.

**Rev A in practice (D73, board #1 2026-12-02): UART ISP through CDC1 is the primary path** — `fw/tools/wchuart.py`
(flash + verify OK, re-entry on a programmed chip 3/3). Bootloader identifies as device_type 0x28, chip_id 0x71 (MEU6;
wchisp upstream lists only QEU6 = 0x70), BTVER 2.40. SDI over SWIO is intermittent on rev A (first session after a power
cycle only) and minichlink does not identify the H417 (HARTINFO reads 0x00212340); both open in `/TODO.md`, `.claude/TODO.md`.

**Fallback: bootloader ISP** (no debugger needed) — RP2350 power-cycles the CH32 and talks the WCH
UART ISP protocol on PA9/PA10 (QFN88, D54). USB ISP on J2 (PA11/PA12) works only on a blank chip in rev A:
nothing on the board can hold DP (PA12) high at power-on (no pull-up, no RP GPIO on `J2_DP`) — rev B adds the
USB BOOT button SW3 (`J2_DP` → R98 1 kΩ → SW3 → +3V3_CH), held during a CH32 power cycle (D119; schematic done, not built). (`wchisp` has no H41x device file yet; WCHISPTool does support it.)

## 5. USB

- **J1 – CH32 USB3** USB-C: SS pairs + USBHS D+/D− (PB8/PB9). **Single-orientation SS** (D27): no orientation mux; one plug
  orientation gives USB3, the flipped one USB2 only. CC1/CC2 = 5.1 kΩ Rd. (CH32 USBSS has one TX/RX pair with P/N swap only,
  RM V1.8 `RB_LINK_SS_PLR`.)
- **J2 – CH32 USBFS** USB-C (PA11/PA12): ISP port, second USB2 device — kept (D40).
- ESD (D45): USBLC6-2SC6 on J1/J2/J3 D±; RClamp0524PATCT (0.3 pF) on the J1 SS pairs.
- **J3 – RP2350** USB-C.
- **Decided 2026-11-12** (SDI programming shares PB8/PB9): a 480 Mbps-capable analog switch on PB8/PB9
  (RP-controlled, TS3USB221A — D26) to select USB-connector ↔ RP2350 SWD. Default (unpowered/RP absent) = USB. Doubles as a
  software "unplug" for USBHS tests.

## 6. Back-feeding protection (R9) — method D29 (supersedes D08 method)

- Power: every VBUS through ideal-diode ORing; nothing back-feeds a port.
  CH32 rail behind an RP-controlled load switch with quick output discharge (D25).
- I/O: **no bus switches / I2C buffer** (D29). The RP2350 is always powered (D13/D15), so the only back-feed direction is
  RP→CH32. RP firmware tri-states every line to the CH32 and disables the Si5351 outputs (ADC clock, PCLK, test signal)
  **before** switching the CH32 domain off. Series resistors on every RP↔CH32 and clock line limit clamp current if
  firmware fails. I2C pull-ups on the CH32 rail. NRST open-drain. PB8/PB9 isolated by the TS3USB221A.
- ADC10065 in the CH32 switched domain, connected only to the CH32 (D30).
- Monitoring: RP2350 ADC on the CH32 3V3 rail and VSYS (D28, no INA3221); the CH32 rail must read ~0 V when off.

## 6a. Power tree (D25)

- VSYS 5 V (ORed VBUS) → **one always-on 3V3 buck** → RP2354B, Si5351A, TS3USB221A.
- 3V3 → **CH32-domain load switch** (RP GPIO EN, default ON for standalone D15, quick output discharge) → CH32 VDD33/VDDIO
  (VIO18 tied to VDDIO, D23), microSD, ADC10065 (VDDA 2.7–3.6 V, `datasheets/ADC10065.md`).
- **No external 1V2**: CH32 internal LDO supplies VDDK/VDD12A from VDD33 (`CH32H417DS0_V1.9_en.md` §1.4.3; external
  supply optional, only to reduce heat). Estimate (DS V1.9 Tables 3-6-4/3-6-5): I<sub>DDK</sub> ≈ 112 mA (400/100 MHz, all
  peripherals) + I<sub>DD12A</sub> ≈ 85 mA (USB3) → ≈ 0.4 W in the LDO, ≈ 0.75 W for the chip. No θ<sub>JA</sub> given; at a typical
  25–35 °C/W for QFN128 + stitched pad → +20–25 °C, inside T<sub>J</sub> ≤ 105 °C. ⚠️ Estimate — measure on hardware.
- VDD33A/VREFP: CH32 3V3 via ferrite + caps, no LDO (D39).
- Rail order to respect: VDD33 ≥ VDD33A ≥ VDDIO ≥ VIO18 (DS V1.9 Table 3-2) — satisfied by a single 3V3 rail.

## 7. Standalone mode (R10)

The RP2350 is **permanently on board**; "without the RP2350" means *no host connected to the RP2350's USB*.
Decided 2026-11-12:
- Board power: VBUS of J1 (CH32 USB3), J2 (CH32 USBFS) and J3 (RP2350) only (no external input, D41),
  ORed through ideal diodes → any one cable powers the whole board. RP2350 always powered.
- RP2350 firmware boots into a safe standalone default: CH32 powered, NRST released, USB switch → USB
  connector, DDS off.
- The CH32 can command the RP2350 over UART/I2C (set DDS frequency/waveform, sample clock, power
  measurements), so standalone CH32 tests keep the stimulus side.

## 8. Analog / capture chain (R6–R8)

- **Clocks (D32):** Si5351A CLK0 → ADC10065 CLK; CLK1 (same PLL A, phase-tunable) → capture switch B1 → CH32 PCLK (PB12) + TIM8_ETR (PF2)
  for sample counting; CLK2 (PLL B) → generator. Outputs disabled by the RP before CH32 power-off (D29).
- **Generator (D31, D33):** Si5351 CLK2 → 50 Ω → 5th-order LC low-pass, f<sub>c</sub> ≈ 30 MHz, doubly terminated → ≈ 2 Vpp sine
  (ideal ≈ (4/π)·(3.3/2)·½ ≈ 2 Vpp; Si5351 driver impedance lowers it — estimate 1.5–2 Vpp, ⚠️ bench-verify). Clean sine ≈ 10–30 MHz; below f<sub>c</sub>/3 a shaped square (fine for throughput, D05).
- **Input select (D34):** 1×4 2.54 mm header `GEN | ADC_IN | EXT | GND`; jumper 1–2 = generator, 2–3 = external.
  EXT: 49.9 Ω termination, series R + clamp diodes. GEN + GND = scope probe point (replaces D20).
- **ADC10065 (D30, D42):** **DNP** — user hand-solders their own part. CH32-only, on the CH32 domain. ADC_IN → AC coupling + VCOM bias → VIN+, VIN− tied to VCOM,
  IRS on a 3-way solder jumper, default VDDA = 2.0 Vpp full scale (GND 1.5 / open 1.0 Vpp) (D44, `datasheets/ADC10065.md`). D0–D9 → 33 Ω → capture switch B1 → DVP (D55).
- **HSADC test header J6 (D64, D65):** 2×2 2.54 mm — 1 PC1 (HSADC_IN1) via 100 Ω · 2 GND · 3 PC3 (HSADC_IN3) via 100 Ω ·
  4 GEN_OUT. On QFN88 only HSADC_IN0–3 (PC0–PC3) exist; IN4–6 (PF8–PF10) are QFN128-only (DS V1.9 pin table).
  PC0 = stimulus (D35), PC2 = D7 red (D62).
- **CH32 ADC + HSADC (D35):** ADC_IN → series R + AC cap + VDD33A/2 bias → PC0 (ADC_IN10 + HSADC_IN0). No anti-alias
  filter: 10–30 MHz sines alias at 5/20 MSPS (deterministic, fine for throughput).
- **Counter pattern (D55, supersedes D36):** 2:1 capture switch, 3 × SN74CBTLV3257PWR on D0–D9 + PCLK, powered from
  the CH32 domain (Ioff isolation), S = RP GPIO42 `CAP_SEL`, pull-down → ADC10065 by default. One DVP pin set on QFN88:
  D0 PE0, D1 PE1, D2 PB13, D3 PE3, D4 PE4, D5 PF14, D6 PE5, D7 PE6, D8 PF4, D9 PF3, PCLK **PB12** (the only PCLK pin on
  QFN88), HSYNC PA4, VSYNC PA5 (DS V1.9 Table 2-2-23). RP PIO counter = GPIO20–29 (D0–D9) + side-set PCLK GPIO30 → full
  10-bit counter. Sample counter: TIM8_ETR on PF2 (D56).
- **Switch check at 65 MHz** (`datasheets/SN74CBTLV3257.md`, TI SCDS040N, V<sub>CC</sub> 3.3 V, PW package): r<sub>on</sub> 5 Ω typ /
  7 Ω max at V<sub>I</sub> = 0, 10 / 15 Ω at V<sub>I</sub> = 2.4 V; C<sub>io(off)</sub> A ≈ 10.5 pF, B 5.5 pF; t<sub>pd</sub> ≤ 0.25 ns (RC); tested to
  200 MHz; I<sub>off</sub> ≤ 15 µA (partial power-down ✅ for D29). ✅ OK for 65 MHz, but the switch adds ≈ 20 pF to each line:
  with 33 Ω series R the edges slow to ≈ 5–6 ns (10–90 %) → **D57: PCLK 0 Ω, data 22 Ω, switches next to their DVP pins** (≈ 3.5–4.5 ns).
- **Logic bus (D03, D56):** 8 general GPIO, RP GPIO12–19 ↔ CH32 PD12–PD15, PD10, PD11, PC6, PC7 (33 Ω series).
- **v2.0A (D124):** LOGIC6/7 move from PC6/PC7 to **PD6/PD7**, so the whole bus is on GPIOD (LOGIC0–3 PD12–15, LOGIC4/5 PD10/11).
  v1.0 boards keep PC6/PC7; the firmware needs a pin option per board revision (to do).
- **Sync (D37):** RP2350 drives HSYNC (PA4) and VSYNC (PA5) in both modes. DVP in JPEG mode: HSYNC may be static,
  buffer switching by DMA length = COL_NUM (RM V1.8 §29.2.2, §29.3.1) → no PCLK alignment needed.
  ✅ Verified (D81): the DVP needs a VSYNC inactive→active edge (frame start), then **stores from the next HSYNC rising
  edge** (HSYNC static alone gives no data), and streams gaplessly while both stay active.
- **UHSIF parked** (D21) — not routed on rev A. Notes for later: 8–32 bit, ≤125 MHz from SYSCLK, master/slave handshake
  bus, fixed default pin maps; suited to FPGA/SoC partners, not a raw ADC.

## 9. Board / manufacturing
- **Revisions (D121):** v1.0 = rev A (built); **v2.0A = "rev B"** (in design, hand-edited: do not rerun `hw/gen/build.py`).

- ⚠️ **Rev A crystal BOM error (2026-12-02):** `hw/production/bom.csv` put C50430 (12 MHz) on Y1/Y2/Y3; design fields say
  Y2 C9006 / Y1 C70582 (25 MHz). `bom.csv` is kept as built (D74); rev B fixes the design-to-BOM path; existing boards get
  Y2 (and Y1) replaced by hand (urgent item in `/TODO.md`). Firmware runs with 12 MHz meanwhile (D72).
- KiCad, JLCPCB fab + assembly, 6 layers (D18).
- **JLCPCB stackup (D123): `JLC06161H-3313`**, 1 oz outer / 0.5 oz inner, 1.5384 mm actual. L1–L2 and L5–L6 are 0.0994 mm of
  3313 prepreg; USB pairs 0.1537 mm wide / 0.2032 mm gap on F.Cu and B.Cu over In1/In4 GND = 90 Ω (JLC impedance calculator,
  2026-12-23). Layer table and order settings: `docs/production.md`.
- **Y2 supply (D125):** C9006 (X322525MOB4SI); fallback C5444544 (listed as 25 MHz, 12 pF, same package).
- Outline 63.5 × 88.9 mm (D19). **Area budget (2026-11-13): ≈ 1900 mm² of parts+keep-outs ≈ 34 % of one side** → fits;
  **parts on both sides where it helps** (D48): decoupling, series-R arrays, bias networks, ORing and load switch on the
  bottom; connectors, ICs, crystals, analog and ESD on top. Details + placement sketch: `docs/design/block-diagram.html` §9.
- (Superseded by D54: now QFN88 10 × 10 mm, 0.4 mm pitch, LCSC footprint `QFN-88_L10.0-W10.0-P0.40-BL-EP7.7`.) The QFN128 is 12.3 × 12.3 mm, **0.35 mm pitch** (DS V1.9 ch. 4 package table; confirmed by WCH's own EVB footprint
  `projects/sdk/ch32h417/EVT/PUB/SCHPCB/CH32H417QEU6-R0` "QFN128_12.3X12.3": single row of 32 pads per side, 0.16 × 0.8 mm,
  0.19 mm gap, + exposed pad). Fan-out leaves each pad outward, so ~0.1–0.127 mm traces suffice (no routing between pads);
  check JLC 6-layer pad/solder-mask-dam rules and the stencil for 0.19 mm gaps. Reuse WCH's footprint.
- **Sourcing snapshot 2026-11-13** (JLC parts API, §8 of the design page): **CH32H417QEU6 = 0 stock at JLC** (C49363240) →
  **user-sourced** (D43), **consigned to JLC for assembly** (D58). Thin stock: RP2354B (524), RP2350 SMPS inductor AOTA-B201610S3R3 (143). ADC10065 is DNP (D42; LCSC has 4 + 30).
  Almost every IC/connector is an Extended part. Part selection = design page §8 (D47); genuine Si5351A-B-GTR (D46).
- **BOM (D68):** every assembled part has an LCSC number (basic where possible); 2.54 mm headers J5–J7 are DNP;
  R2 = 22 kΩ (3V3 buck → 3.327 V), L3/L4 = 470 nH LQW18ANR47G00D (LPF corner ≈ 28.6 MHz). Regenerate `hw/production/` after D68.
- **Plane fan-out (D60):** dogbone via (0.4/0.2 mm, 0.25 mm stub) on every SMD pad of GND / +3V3 / +3V3_CH,
  generated before routing; via grid inside the U1/U2 exposed pads (unfilled vias in an EP can wick solder; check
  JLC's stencil/EP recommendation before fab). Pads over the wrong half of the In3 split (U9 out, C10, C75, R4, U4.10, C16) are routed.
- **SAO header J7 (D66):** 2×3 2.54 mm, SAO v1.69bis (1 VCC +3V3 · 2 GND · 3 SDA · 4 SCL · 5/6 NC), RP I2C0 on GPIO44/45,
  4.7 kΩ pull-ups to +3V3. VCC is the unfused always-on rail (TLV62569, 2 A shared with the board). RP2350 I2C pin mapping:
  to verify against the RP2350 datasheet (not yet in `datasheets/`).
- **Status LEDs (D62, D66):** D6 RGB on RP GPIO43/46/47 (anode +3V3, 1k/1k/330 Ω) at the bottom edge by BOOTSEL; D7 RGB on CH32
  PC2 (R) + PF0 (G) + PF1 (B, D63) (anode +3V3_CH, 1k/1k/330 Ω), placed by hand near (20, 38) mm. NH-B2020RGBA-HF, common anode, pinout per
  `datasheets/NH-B2020RGBA-HF.pdf` p.2. Blue at 3.3 V − 330 Ω: VF up to 3.2 V (DS) → may be dim on a high-VF part. ✅ Board #1 (user, 2026-12-03): both
  RGB LEDs work, all colours; firmware may use any colour for status (E7 USB3 test: D7 red = USBSS PLL no lock, blue = locked).
- **Routing (D61):** finished by hand in KiCad on `hw/rp417.kicad_pcb`; the generators no longer overwrite it.
- **DRC waiver (D59):** `hole_clearance` and `annular_width` errors whose items all sit inside the J1–J3 USB connector
  footprints (LCSC library geometry: GND shell/pin pads vs the footprint's own NPTH pegs; J1 shell pad 25 ring) are waived in
  `hw/gen/finish.py` (21 on the D57 placement). Re-check against the connector drawings before fab.

## 9a. Firmware (D71) — v0.1, selftest 11/11 PASS on board #1 (2026-12-02)

- ⚠️ **Rev A boards carry a 12 MHz crystal on Y2** (production BOM put C50430 on Y1/Y2/Y3; design = 25 MHz C9006 on Y2,
  C70582 on Y1). Measured on board #1: MCO = HSE 12.000 MHz. Firmware builds for 12 MHz by default (D72); Y1 (Si5351) is
  probably 12 MHz too — to verify (marking / scope). USBHS_PLL refs are 25/20/24/32 MHz and USBSS_PLL refs 20–80 MHz
  (RM V1.8 RCC_PLLCFGR2), so a 12 MHz HSE cannot feed them directly (SYS_PLL ÷ USBHSPLL_IN_DIV can, for USBHS).
  **CH32 internal op-amps (D106, parked):** MEU6 bonds OPA1 (P PB0/MCO, N PB1 n.c., out PA5/DVP_VSYNC) and OPA3
  (P PC2/LED_CH_R, N PC3/CH_AIN3, out PA0 n.c. or PA4/HSYNC); HS mode GBW 28 MHz, 25 V/µs, load ≥ 4 kΩ, PGA ×8/16/32/64
  (DS V1.9 / RM V1.8 OPA). Not used on rev A/B.
  ✅ Measured (E25, D103): USBSS_PLL = 125 MHz × f<sub>HSE</sub>/f<sub>REFSEL</sub> (12 MHz → 18.7–74.8 MHz over the 8 settings, via
  MCO = USBSS_PLL/2); USBSS_PLLRDY sets anyway; nothing enumerates. USB3 on rev A boards needs Y2 = 25 MHz.
- `fw/ch32` (ch32fun, V3F only): HSE `RP417_HSE_HZ` (12 MHz rev A as assembled, D72) → SYSCLK = HSE/4 × 16 (48 MHz; 100 MHz with 25 MHz), USART1 PA9/PA10 115200 command protocol (`fw/PROTOCOL.md`),
  green heartbeat on D7, MCO = HSE on PB0, LOGIC0..7 / HSYNC / VSYNC / MARK / SD_CD access. All RP-facing pins are inputs
  after reset (D29). ch32fun's UART printf is not used: on H41x it also drives PA12 (= J2_DP) as USART6 TX.
- **microSD (D75, board #1 2026-12-02):** `fw/ch32/sd.c` drives the SDMMC block (CH569 EMMC-compatible registers, RM V1.8
  ch. 33) on PC8..PC11 = D0..D3, PC12 = CLK, PD2 = CMD. SDMMC is these pins' default function: the DS V1.9 pin table gives
  it no AF number. Note 5: unused data lines cannot be outputs in 1/4-wire mode. The SWPMI transceiver must be bypassed
  (`SWPMI->OR` bit 0, as in WCH's SDMMC_SD example). SDCLK = SYSPLL_SEL/DIV (high-speed mode) or /DIV/64 (low-speed mode);
  rev A SYSPLL = 192 MHz (PLLCFGR 0x80000030: HSE × 16). Measured: SDHC 29.8 GB card, 4-bit, 24 MHz, 7.4 MB/s read
  (16-block CMD18), 1.5 MB/s single-block; 48 MHz read clean at 11 MB/s, but it is out of spec without CMD6. Writes (D77):
  8.1 MB/s with 64-block CMD25 at 24 MHz, verified + restored.
  **SD_CD (PD0): 0 = card in, 1 = no card** (47 k pull-up; the TF-01A switch closes to GND on insertion). Both states
  measured on board #1, 2026-12-02; there is no socket datasheet in `datasheets/`. `sdinit` checks it first.
- **Feature tests, board #1 (2026-12-02, `fw/tools/bringup/features.py`):** Si5351 CLK1 → capture switch B1 → CH32 PB12/PF2
  counted by TIM8_ETR: 1–100 MHz correct (+28…+80 ppm vs the CH32 HSE), so the PCLK path carries 100 MHz. RP counter bus
  GPIO20–30 → switch B2 → CH32 D0–D9 + PCLK: 26 walking-1/0 patterns bit-exact (CAP_SEL works both ways). CH32 ADC1 ch10
  (PC0 = CH_AIN0, 10 k/10 k bias) = 1.652 V. Y1 is 12 MHz (batch BOM + measurement), Si5351 driver adapted (D76).
  With U10 not fitted, the B1 data lines read all 1.
- **CH32 ADC1 / HSADC speed (D79, board #1 2026-12-02, `fw/tests/2026-12-02-3-adc-hsadc-speed`):**
  - ADC1: T_conv = sample + 12.5 clocks (RM V1.8 §11). The ADC clock comes from HCLK / 2…8, so it is at most 24 MHz here
    (HCLK 48 MHz), which gives **1.714 MS/s** with DMA. That is below the DS 5 MS/s, which needs f_ADC = 80 MHz from the
    USBHS PLL. A full-scale step settles in 1 sample; 800 kHz squares keep full swing. Noise on the 5 kΩ PC0 bias:
    sd 1.2 LSB with the input buffer, 28.6 LSB without.
  - HSADC: T_conv = 5 clocks (RM §12), clock = PLL_CLK (192 MHz) / (CLKDIV + 1) → **19.1 MS/s at 96 MHz**. 192 MHz (out
    of spec, > 100 MHz) gives garbage. Noise sd 8–9 LSB on the 5 kΩ bias, so the HSADC needs a driven source (J6 via
    100 Ω is fine).
  - **DVP (E1, D81):** RP PIO counter (`cnt run <hz>`, pio0, 2 instr/PCLK) → capture switch → DVP 10-bit JPEG mode,
    COL_NUM = chunk, ping-pong BUF0/BUF1. Bit-exact 64 K-sample captures 1–75 MHz (chunks ≥ 1 K at 75 MHz; 256-sample
    chunks at 75 MHz are too short for the CPU re-pointing loop at HCLK 48 MHz). Sustained 2 s streams: 0 bad chunks at
    10/37.5/50/75 MS/s for 512/1024/4096-sample chunks. 75 MHz is the RP limit (clk_sys/2), not the CH32's.
  - **DAC → ADC loopback (E3, D82):** DAC1/DAC2 on PA4/PA5 (DS V1.9 Table 2-2-3) read by ADC_IN4/IN5, RP lines released
    with `hv off`. Unbuffered DAC: offset/gain < 0.1 %, INL ±1–3 LSB as 128-code means (DS: DAC INL ±4, DNL ±2 LSB);
    buffered DAC: ±10 LSB bow that changes between runs. Per-code DNL is not resolvable here (single-reading spikes of
    6–9 LSB). **ADC1 calibration is bimodal**: the same input reads ≈ 2040 or ≈ 2055 depending on the calibration run,
    stable within one calibration, with or without ADC_BUFEN during calibration.
  - **Crystals and die temperature (E4, D82):** HSE (Y2) −27.5 ppm vs RP XOSC (Y3), Si5351 (Y1) −4.6 ppm vs Y3; the RP→CH32
    and CH32→RP measurements agree to 0.4 ppm. RP `freq` needs ≥ 1 s gates (100 ms scatters ±25 ppm). Die temperature
    34 °C idle, VREFINT 1.197 V (DS Table 3-5: 1.17/1.21/1.24 V; temperature sensor ±12 °C, so use it for changes only).
  - **SD as capture storage (E5, D83):** 100 MB streams (cyclic over a saved/restored 128 KB window at LBA 0x400) verify
    with 0 errors. 24 MHz: 32 KB writes in 3.9 ms (8.3 MB/s); after CMD6 high speed at 48 MHz: 2.77 ms (11.8 MB/s),
    reads 10–11.7 MB/s. Worst write latency ≈ 150 ms (1–3 per 100 MB), the rest < 8 ms → buffer ≥ 150 ms of data.
    CMD6 switch: the status block always ends with TRANERR (CRC) but its content is valid (accepted in `sdhs`).
  - **Clock headroom (E6, D83):** `make RP417_PLL_MUL=32|40` → HCLK 96/120 MHz: selftest 11/11, timebase exact,
    ADC1 3.42/4.28 MS/s (ADC clock HCLK/2 = 48/60 MHz, DS 14–80 MHz), SD fine at 24 MHz and 48 MHz default-speed
    timing; high-speed after CMD6 failed at ×32/×40 until D86 (rising-edge sampling in high-speed mode + RST_LGC
    before every read): **now 48 MHz high-speed works at ×16/×32/×40**, die +1 °C at 120 MHz.
  - **Experiment pages (D88):** `docs/experiments/` (B1–B3, E1–E24), linked from README; enforced by a Stop hook.
  - **Dual ADC fast interleaved (E12, D89):** 11.43 MS/s evenly spaced (USBHS PLL / 6 = 80 MHz, 1.5-cycle sampling,
    rate = f_ADC / 7, RM V1.8 §11.2.7); same noise as E11.
  - **V5F core (E13, D90):** runs at SYSCLK = 384 MHz at ×32 (DS V1.9: ≤ 400 MHz), started from the V3F, shared-RAM
    mailbox; 106× the V3F on flash code. Only the V5F has an instruction cache (32 KB, RM V1.8 p. 6).
  - **V3F code location (E14, D90):** code from flash runs ≈ 15× slower than from shared RAM (no V3F I-cache; RM V1.8
    p. 6: shared SRAM = V3F zero-wait code area). Time-critical V3F code (USB ISR now) lives in RAM; FLASH enhanced
    read mode on at boot (RM §46.3). USBFS bulk IN 880 kB/s, OUT 775 kB/s through the dock hub.
  - **USBFS on a direct PC port (E15, D92):** bulk OUT 1020 kB/s, IN ≈ 850 kB/s host-limited (device re-arms EP3 in
    1.25 µs with ping-pong buffers; the host polls every ≈ 75 µs).
  - **V3F loops in RAM (E16, D94):** ADC1 polling, DVP re-arm, SD waits run from RAM (`RAMFN`, `RP417_RAMLOOPS=0` for
    flash): ADC1 polling follows the ADC up to 4 MS/s (≈ 4.6 MS/s CPU limit, was ≈ 0.45 MS/s from flash); DVP 75 MHz
    with 32-sample chunks (was ≥ 512); SD per-command time is the card's, not the CPU's.
  - **V5F as live data checker (E17, D95):** checks every DVP sample at 75 MS/s with 64–72 % load (44–52 % at the 156 MHz
    build: shared-RAM reads are paced by HCLK). ⚠️ The V5F must never spin on shared RAM (a pure load loop locks the V3F
    out); pauses of 100 nops by default. Shared SRAM contends per block (128 KB inferred from RM V1.8 §1, ⚠️ to verify): keep V5F-polled
    data out of the V3F RAM-code block (D97).
  - **SD init (E18, D96 → superseded by D101):** ~~the throw-away read stays~~. E24 (D101): cause found: the DMA
    address must be written after BLOCK_CFG (WCH EVT order); with it the first read after init is complete in every
    case and the throw-away read is off by default (`sdinit 1` re-enables it).
  - **SD writes (E26, D104):** the first write after init is complete in both register orders (0/192 each, `sdwfirst`):
    `sd_write` keeps DMA_BEG1 before BLOCK_CFG; `RP417_SD_WORDER=1` = WCH EVT order. CMD6 high speed (`sdhs`, 48 MHz):
    64-block reads 11.7 MB/s, writes 12.7 MB/s (24 MHz: 7.9 / 8.4), 0 errors.
  - **RP CDC1 bridge (E26, D104):** the UART keeps the host's CDC1 baud across a CH32 power-on; the RP selftest talks
    at 115200 (the CH32 boot baud) and gives the host baud back.
  - **156 MHz V3F option (E19, D97):** `RP417_PLL_MUL=26 RP417_FPRE=2` → V3F 156 MHz (DS V1.9 ≤ 160 MHz), V5F 312 MHz
    (both on the PLL); all checks pass. Default stays ×32 (V3F 96, V5F 384 MHz). ⚠️ E21: HCLK 156 MHz is above the RM V1.8
    46.4.1 flash limit (HCLK ≤ 150 MHz).
  - **Clock options within spec (E21, D99):** clock chain SYSCLK → HPRE → V5F → FPRE → V3F/HCLK (RM V1.8 §3). Builds
    over DS V1.9 (V5F ≤ 400, HCLK ≤ 160 MHz) do not compile. Flash SCK_CFG from HCLK per RM 46.4.1 (/1 ≤ 75, /2 ≤ 150 MHz).
    Fastest in-spec V3F: `RP417_PLL_MUL=24 RP417_FPRE=2` (144/288 MHz); ×40 = `RP417_HPRE=2 RP417_FPRE=2` (120/240 MHz).
  - **V5F runs the DVP (E23, D102):** `dvpv5frun`: the V5F re-arms and checks the DVP ring (64-sample chunks at 75 MS/s),
    the V3F stays fully free. Ring over two SRAM blocks (E22, D100): ≤ 6 points less V5F load, option only.
  - **SRAM layout (E20, D98):** shared SRAM split into its four 128 KB blocks (V3F code/data/stack | DVP buffer | ADC/SD
    buffers | V5F mailbox): DVP 75 MS/s streams with 32-sample chunks at 96 MHz, 32-sample chunks checked live by the V5F
    at 156 MHz. Default; `RP417_SRAM_SPLIT=0` = ch32fun layout.
  - **Experiment archives (D93):** every experiment page links a `fw/tests/` archive with sources and binaries.
  - **SD CMD6 (D91):** BLOCK_CFG BKNUM = 0 after the status read (a non-zero write starts a transfer, RM §33.2.5).
  - **Default clock = PLL ×32 (D87, user):** HCLK 96 MHz from firmware after 2026-12-02-8.
  - **ADC1 at 5 MS/s (E11, D87):** ADC clock = USBHS PLL / 6 = 80 MHz (RM 11: ≤ 80 MHz), 3.5-cycle sampling
    (ADC_SMP_SEL): 4.996 MS/s measured two ways, up to 5.71 MS/s at 1.5 cycles. DC noise with this clock source sd 3–9 LSB
    (≈ 9–10 effective bits) at every sample time, vs 0.5 LSB from HCLK/2 at 7.5 cycles (2.4 MS/s).
  - **USBHS clock (D84):** USBHS PLL from PLLCLK/8 = 24 MHz (REFSEL 24 MHz) gives UTMI 60 MHz from the 12 MHz HSE;
    verified by scaling (UTMI = 60 MHz × input/ref, measured on MCO). RCC USBHS_PLLRDY sets even for wrong settings.
  - **USB2 high speed on J1 (E27, D105):** WCH CH372Device (`fw/usbhs/build.sh`) enumerates at 480 Mb/s with the D84
    clock, bulk loopback 0 errors (2 × 12 MiB), 12–16 MB/s Python ping-pong (one-way ceiling not measured yet).
    Write RCC_PLLCFGR2 directly: the EVT `RCC_USBHSPLLReferConfig()` does not shift REFSEL into [3:2] (stays 25 MHz).
  - **DVP → USB2 HS stream (E28, D107, D109):** RP counter → DVP 10-bit → 384 KB ring → EP1 IN burst mode → PC:
    **20 MS/s (40 MB/s) sustained for 30 s**, 21.5 MS/s peak (2 s), every sample checked; USB alone 44 MB/s on the
    bench PC (the link/host is the limit). Test suite `fw/tools/streamtest` (pytest, 37 tests, "lossless or loud"). **DMA buffers and ring slots
    32-byte aligned** (DMA bus 256 bits, RM V1.8 31.6.3): a ring 16 bytes off lost its last 16 bytes on every pass.
    **Device class (D108): vendor bulk + libusb**, chosen for the highest lossless rate; UVC/UAC2 not used (isochronous
    is lossy and capped at 24.6 MB/s on USB2 HS; UVC over bulk adds firmware for no rate). Comparison in E28.
  - **USBFS on J2 (E9, D85):** enumerates as a CDC ACM device (ch32fun fsusb ported to H41x, USBFS 48 MHz = USBHS PLL
    / 10); bulk IN 525 kB/s, OUT 290–390 kB/s, 0 errors, same at HCLK 48 and 96 MHz (host/hub-bound, board behind a
    dock hub; the full-speed bulk ceiling is ≈ 1.2 MB/s).
  - **Inter-chip links and limits (E29–E36, D112–D116, 2026-12-04):** test commands in `fw/ch32/links.c` and
    `fw/rp/src/links.c` (D112).
    - **QSPI (D113):** CH32 QSPI2 master ↔ RP PIO. CH32 → RP 48 MHz SCK (24 MB/s), RP → CH32 19.2 MHz, 32 MHz with RP
      input synchronisers bypassed. Needs CR SIOXEN, an RCC reset per set-up, and nCS/SCK pulls when released.
      Rev B adds R99 10 kΩ `QSPI_CS` → +3V3_CH (D120).
    - **I2C (D114):** RP I2C1 → CH32 I2C2 slave 0x42 at 1 MHz exact (94 / 89 kB/s write/read). STOP before each read:
      the slave loses the pointer byte after a repeated start.
    - **LOGIC bus (E30):** CH32 → RP 4.8 M steps/s, skew ≤ 6.7 ns per port, PD → PC ~27 ns. RP → CH32 limited by CH32
      polling (7.4 MS/s). One line carries 48 MHz (TIM3_CH1 on PC6, AF2).
    - **Latency (E32):** PD10 edge → PB14 with RAM handlers at 96 MHz: IRQ 0.8–1.4 µs, poll 0.1–0.27 µs, WFI sleep
      1.25 µs ± 6 ns, Stop 21.8 µs, Stop + LPDS 52.8 µs (DS typ 4 / 35 µs).
    - **Power (E33):** +3V3_CH 3.0 V at 14.4 ms; firmware banner 65.5 ms after PWR_EN, 14.9 ms after NRST;
      200/200 power cycles, 100/100 resets, 7/7 reflashes.
    - **Crypto (E34, D115):** CRC (MPEG-2) 42 MB/s. AES-128/SM4 vectors pass; RAM mode up to 169 MB/s; single-block
      input byte-reversed. RNG: ~800 distinct words per 2048 reads, seed a DRBG only.
    - **ADC stimulus (E36):** RP square wave on PA5 confirms every ADC rate within 0.15 %. Dual mode is matched (±0.4 LSB)
      at 1.5 cycles only.
    - **Performance mode (E35, D116):** `RP417_VDDK=5` (SYS_CFGR0 LDO_VDDK, DS V1.9: V5F ≤ 500 MHz, commercial grade,
      Ta ≤ 70 °C). V5F 480 MHz ran clean in both LDO settings at room temperature (die ≤ 47 °C). Default unchanged.
    - **Flash clock before SystemInit (E37, D117):** main() sets FLASH ACTLR SCK_CFG before ch32fun's SystemInit, which
      otherwise switches to the PLL with the flash at HCLK/1 (reset value; 96–120 MHz vs RM ≤ 75 MHz). This was the ×40
      boot hang of E35; ×40 builds now keep their RAM loops.
  - Details: `fw/LEARNINGS.md`.
  - **Datasheet (D110):** `datasheet/rp417-datasheet.pdf`, every measured value generated from the bench campaign
    `docs/bench/2026-12-03-datasheet/` (board #1: HSE −27.3 ppm, V5F 384 MHz, ADC1 5.71 MS/s, dual 11.43 MS/s, HSADC 19.0 MS/s
    at 96 MHz, DVP 75 MS/s bit-exact, SD 13.5 MB/s write at 48 MHz, USB2 HS 44.0 MB/s / 20 MS/s for 30 s); annexes generated
    from the experiment index, LESSONS and `docs/ch32h417-bugs.md` (CH32H417 bug list H1–H29). `make -C datasheet`.
    A Stop hook (`.claude/hooks/datasheet-annexes.py`, D111) blocks when an annex source (experiment index, LESSONS,
    bug list) or a datasheet input changed and the PDF was not rebuilt and committed; the build is reproducible (fixed
    SOURCE_DATE_EPOCH), so a rebuild with no change leaves the PDF byte-identical.
- `fw/rp` (pico-sdk 2.1, RP2354B board header `fw/rp/boards/rp417.h`): boots into the D15 defaults, USB composite
  (CDC0 console, CDC1 CH32 UART bridge, HID funprog programmer), D29 power-off sequence with rail check on the ADC,
  Si5351 driver (CLK0/1 PLLA, CLK2 PLLB), PIO edge counter (GPIO base 16), `selftest`.
- ⚠️ Rev A has **no pull-up on SWIO_RP** (only U2.44 + U4.4): 1-wire SWIO normally wants ≈ 1 kΩ (pico-rvd README).
  Firmware falls back to 2-wire RVSWD (funprog tries SWIO then RVSWD) and precharges the line for 1-wire reads.
  Rev B adds R96 1 kΩ (`SWIO_RP`) and R97 10 kΩ (`SWCLK_RP`) to +3V3, test pads TP1/TP2 + GND pad TP3 (D118, D122; to verify on the bench).
- I2C0 is shared by MGMT (GPIO4/5, Si5351) and the SAO header (GPIO44/45, D66): same RP2350 controller
  (GPIO n mod 4 = 0/1 → I2C0), so the SAO needs PIO I2C or time-multiplexing. Not used in v0.1.

## 10. Open questions

See `.claude/TODO.md`.
