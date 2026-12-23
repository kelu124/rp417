# TODO — next hardware iteration (rev B = v2.0A, D121)

What rev A (v1.0) taught us and what rev B has to change. Bring-up findings come from the first protoboard
(board #1, RP chip ID `12A716003B085081`), powered from the RP USB (J3) only. Design-time findings come from
reviews before the boards arrived. Each item becomes a proposal (Pn-m) → decision (Dxx) in `.claude/DECISIONS.md`
when it is acted on. Firmware-only follow-ups live in `.claude/TODO.md`.

## 🔴 URGENT — existing rev A boards

- [ ] **Replace the crystals on the existing boards (#1 and #2)** — added 2026-12-02 at the user's request.
  - **Y2 (CH32 HSE): fit C9006**, 25 MHz 12 pF (X322525MOB4SI), in place of the 12 MHz C50430. USBHS/USB3 tests need it
    (USB PLL references 20–32 MHz, RM V1.8 RCC_PLLCFGR2).
  - **Y1 (Si5351): fit C70582**, 25 MHz 10 pF (X322525MMB4SI). **Confirmed 12 MHz** (2026-12-02): the batch 1 BOM
    (`hw/production/bom_batch1.xls`) has C50430 on Y1/Y2/Y3, and CLK1 asked 1 MHz gave 480 kHz with the 25 MHz constant.
    Si5351A is specified for 25/27 MHz crystals only. After the swap: `cmake -DRP417_SI_XTAL_HZ=25000000` (D76).
  - **Y3 (RP2354B) stays 12 MHz** (C50430 is correct there).
  - Same footprint `CRYSTAL-SMD_4P-L3.2-W2.5-BL` (3.2 × 2.5 mm, 4 pads): hot air or hotplate. Order the parts first.
  - Afterwards: `cd fw/ch32 && make build RP417_HSE_HZ=25000000 && ../tools/wchuart.py flash rp417_ch32.bin`, then
    `selftest` must show MCO ≈ 25.000 MHz. Until then, build with the default 12 MHz (D72).
  - Root cause and rev B fix: Must fix item 1.

## Bring-up status, board #1 (2026-12-02)

| Block | Result |
|---|---|
| RP2354B | RP2350 A4, QFN80, blank → BOOTSEL OK; fw v0.1 flashed + verified with picotool; enumerates as 1209:0001 "rp417 supervisor" (2× CDC + HID) |
| VSYS | 5.06–5.13 V (PASS) |
| CH32 load switch (TPS22918) | off 0.26 V / on 3.10–3.30 V (PASS) |
| Si5351 (I2C0, 0x60) | answers, status 0x71 (PASS) |
| CH32 SDI over 1-wire SWIO | **intermittent**, see item 2 (selftest probe right after a power cycle passes) |
| CH32 USB ISP on J2 (blank chip) | **works** on the blank chip: `1a86:55e0` 0.8 s after an RP `pwr cycle`. IDENTIFY → device_type 0x28 (CH32H41x), chip_id **0x71** (wchisp upstream lists only QEU6 = 0x70; 0x71 = MEU6, to verify). BTVER 2.40, UID `74-39-16-64-7F-9C-09-3A`, RDPR 0xA5, WRP 0xFF. Gone once programmed, as expected (item 3) |
| CH32 UART ISP via RP CDC1 (PA9/PA10) | **works, primary path on rev A (D73)**: `fw/tools/wchuart.py flash` → erase, program, verify OK (5 KB in ~12 s); re-entry on the programmed chip 3/3 |
| CH32 HSE | **12.000 MHz, design says 25 MHz**, see item 1. Firmware built for 12 MHz (D72) |
| `selftest` (fw v0.1 + D72) | **11/11 PASS**: VSYS, rail off/on, CH32 UART ping, MCO = HSE, LOGIC0..7 both ways, HSYNC/VSYNC, MARK, Si5351, SDI probe |
| RP USB soft reboot | OK on a direct PC port; hung twice behind a hub chain (item 6) |
| microSD (SDMMC, D75) | **works, read-only**: SDHC 29.8 GB card, 4-bit at 24 MHz, MBR + FAT read, 0 bytes differ on double reads (first + last blocks), 7.4 MB/s; 48 MHz clean at 11 MB/s (out of spec without CMD6). SD_CD = 0 card in / 1 no card (both measured). No hardware change needed so far |
| SD writes (D77) | **works**: save/pattern/verify/restore in the MBR–partition gap, 0 errors, 8.1 MB/s with 64-block writes |
| Si5351 CLK1 → capture switch → CH32 PCLK/TIM8_ETR | **works 1–100 MHz** (+28…+80 ppm); Y1 confirmed 12 MHz (asked 1 MHz → 480 kHz with the 25 MHz constant); driver now assumes 12 MHz (D76) |
| RP counter → capture switch B2 → CH32 DVP pins | **works**: 26 walking-1/0 patterns bit-exact on D0–D9 + PCLK |
| CH32 ADC1 | PC0 (CH_AIN0 bias) = 1.652 V ≈ 3.3/2 (PASS); PC1/PC3 float (J6 DNP) |
| CH32 ADC1 speed (D79) | **1.714 MS/s** with DMA at 24 MHz (HCLK/2, the limit with HCLK 48 MHz), every sample time at its theoretical rate, step settles in 1 sample, 800 kHz squares full swing (stimulus: RP PWM on VSYNC → PA5) |
| CH32 HSADC speed (D79) | **19.1 MS/s** at 96 MHz (PLL 192/2); 192 MHz garbage (out of spec); noise sd 8–9 LSB on the 5 kΩ bias → needs a driven source |
| DVP gapless capture (E1, D81) | **works**: RP PIO counter 1–75 MHz → DVP 10-bit JPEG mode, 64 K captures bit-exact, 2 s streams at 75 MS/s with 0 gaps |
| DAC → ADC loopback (E3, D82) | **works** on PA4/PA5: unbuffered DAC + ADC1 INL ±1–3 LSB (128-code means), buffered DAC bows ±10 LSB and drifts; ADC1 calibration is bimodal (±7 LSB) |
| Crystals / die temperature (E4, D82) | HSE (Y2) −27.5 ppm vs RP XOSC (Y3), Si5351 (Y1) −4.6 ppm vs Y3, triangle closes to 0.4 ppm; die 34 °C idle (DS typical constants, ±12 °C); VREFINT reads 1.197 V |
| SD as capture storage (E5, D83) | **works**: 100 MB verified streams; 8.3 MB/s writes at 24 MHz, 11.8 MB/s after CMD6 at 48 MHz; worst write latency ≈ 150 ms |
| CH32 clock headroom (E6, D83) | HCLK 48/96/120 MHz all pass selftest; ADC1 up to 4.28 MS/s; CMD6 high-speed SD fails at PLL ×32/×40 (open) |
| J1 (USB3), J2 (USB2 app) | not tested; ADC10065 (U10) not fitted on board #1 |

## Must fix

1. [ ] **Crystals Y1/Y2 assembled as 12 MHz: fix it in the design files** (found on board #1, 2026-12-02).
   - **User decision 2026-12-02 (D74):** `hw/production/bom.csv` is **not** patched today; it stays the record of what JLC
     built. The fix goes into the design files (`hw/gen/build.py` → schematic/PCB fields → BOM export) for rev B.
   - `hw/production/bom.csv` (and the JLC order made from it) has **C50430 = 12 MHz** on Y1, Y2 *and* Y3. JLC's batch 1
     BOM (`hw/production/bom_batch1.xls`, identical part numbers for all 207 references) merged the three into one line
     whose comment says "25MHz10pF" (Y1's value): a merged line shows only one of the values, so read part numbers, not comments. The design
     fields are right in the schematic and the PCB (Y1 C70582 25 MHz for the Si5351, Y2 C9006 25 MHz for the CH32 HSE,
     Y3 C50430 12 MHz for the RP), so the BOM export lost them. All three share the footprint
     `CRYSTAL-SMD_4P-L3.2-W2.5-BL`, so the export probably grouped them by footprint.
   - Measured: CH32 MCO = HSE **12.000 MHz** (HSI reads 25.10 MHz as a reference); the UART ran at 48/100 of its
     setting until the firmware was rebuilt for 12 MHz (D72). Y1 (Si5351) is very likely 12 MHz too, but not yet
     measured: check the marking or put a scope on CLK0.
   - Impact: USBHS_PLL accepts a 25/20/24/32 MHz reference and USBSS_PLL 20–80 MHz (RM V1.8 RCC_PLLCFGR2), so USB3
     needs a 25 MHz HSE. Si5351A is specified for 25/27 MHz crystals only.
   - **Rev B (design files):** make the three crystals impossible to merge in the export: own footprint/value naming per
     frequency, or LCSC/MPN carried in the field the exporter actually reads; find which exporter produced
     `bom.csv` (D68 regeneration) and why it took Y3's LCSC for all three. Then regenerate the BOM and diff it line by
     line against the schematic LCSC fields before ordering (a check in `hw/gen/gen_site.py` or a small script). **Rev A boards:** swap Y2 (and Y1) for C9006 / C70582 by hand
     (3.2 × 2.5 mm, 4 pads, same footprint), then build the CH32 firmware with `RP417_HSE_HZ=25000000`.
2. [ ] **SWIO_RP pull-up (CH32 PB9 SDI line): SDI link is unreliable on rev A, pull-up is the prime suspect.**
   - **Schematic done 2026-12-23 (D118):** R96 1 kΩ, R97 10 kΩ, TP1/TP2 (USB sheet). PCB: placed + routed 2026-12-23; SW3 reference fixed; left: SWIO/SWCLK references → TP1/TP2, R99 position, near U4.
   - Rev A has no passive at all on the SDI path: `SWIO_RP` = U2.44 ↔ U4.4, `CH_USBHS_DM` = U1.83 ↔ U4.7
     (same for SWCLK), so a bodge means a wire on a QFN pin.
   - After a CH32 power cycle the first SWIO session usually works (HARTINFO read 29,999/30,000 times identically).
     Later sessions fail at random (funprog init −55: DMCFGR readback never matches). Reset or power cycle revives
     it only sometimes (1 probe in 24 succeeded in one run).
   - Not fully explained by a floating line: back-to-back probes 0.7 s apart also failed while the mux stayed on the RP
     and the RP drove the line high. The funprog init sequence vs the H417 debug module is a second suspect
     (firmware, `.claude/TODO.md`).
   - **Fix (cheap, do it anyway):** 1 kΩ `SWIO_RP` → +3V3 on the RP side of U4 (pico-rvd README value), and a
     pull-up on `SWCLK_RP` so 2-wire RVSWD has a defined idle level. Safe for D29: USB_SEL = 1 only while the CH32
     is powered. Leave a test pad on both nets.
3. [ ] **USB ISP entry on J2 (PA11/PA12) unreachable on a programmed chip** (found 2026-11-23).
   - **Schematic done 2026-12-23 (D119, option A):** R98 1 kΩ + SW3 (USB sheet). PCB: placed + routed 2026-12-23; SW3 reference fixed; left: SWIO/SWCLK references → TP1/TP2, R99 position (R98 close to the DP trace), silkscreen "USB BOOT".
   - BOOT entry needs DP (PA12) high and DM low at power-on, and DP must not stay pulled up afterwards
     (`CH32H417_EVB_Reference_EN.md` §5 tips 1).
   - `J2_DP` has no pull-up and no RP GPIO, so only a blank chip enters BOOT. Item 2 makes this worse. On rev A, UART ISP
     through CDC1 replaces it (D73).
   - Bench (board #1, blank chip): J2 ISP enumerates 0.8 s after an RP `pwr cycle` and stays ~15 s; so on rev A,
     J2 ISP is a **one-shot** path: once the chip is programmed, only SDI or UART ISP (PA9/PA10 via CDC1) remain.
   - Proposals:
     - **A (recommended):** momentary "USB BOOT" push-button J2_DP → 1 kΩ → +3V3_CH next to SW2, held while the CH32
       domain is power-cycled. 1 kΩ against the host's 15 kΩ gives ≈ 3.1 V. Same parts as SW2/D51.
     - B: solder jumper + 1 kΩ (must be removed after flashing).
     - C: RP-controlled pull-up. There is no free RP GPIO (D66), and it must tri-state while the CH32 is off (D29).
4. [x] **USB3 SS pairs (J1) re-route as 90 Ω differential pairs.**
   - **Done 2026-12-23:** re-routed by the user (skew TX 0.3 mm, RX 0.6 mm); JLCPCB stackup `JLC06161H-3313` set in the board (D123).
   - The rev A pairs are still the autorouted draft: Default netclass 0.1/0.1, no stackup in the board file,
     TX_P split F.Cu/B.Cu vs TX_N on F.Cu, ~3 mm intra-pair skew, RX only 29 % coupled.
   - Fix: define the JLC 6-layer stackup in the board, add a diff-pair netclass, length-match each pair and keep it
     on one layer next to a plane.

## Should fix

5. [ ] **Clearer USB connector silkscreen.**
   - At bring-up the J1/J2 labels ("USB3" / "USB2") were read as the same text, and J3 has no label: only "RP BOOT"
     is nearby.
   - Fix: label each connector with its ref and role, larger and away from the shell pads: "J1 CH32 USB3",
     "J2 CH32 USB2 · ISP", "J3 RP CTRL / POWER". Also mark which connector powers the board for bring-up (J3).
6. [ ] **RP USB robustness behind hubs: to investigate before changing anything.**
   - Twice, after a soft reboot (`picotool load -x`, then the console `bootsel` command), the RP disappeared from the
     bus or hung in BOOTSEL (picotool timed out). Each time a physical replug fixed it.
   - It happened on a port behind two VIA 2109:2817 hubs. On a direct PC port the same `bootsel` → `picotool load -x`
     cycle worked first time (2026-12-02), so the hub chain is the likely cause.
   - Check on the bench: J3 D+/D− series resistors (27 Ω per RP2350 hardware design guide), USBLC6 placement, VBUS
     droop on J3, and whether the RP USB PHY resets cleanly when the CH32 domain stays powered across an RP reboot.
     Only add a rev B change if the board, not the hub, is at fault.

## Open, waiting for bring-up data (may add rev B items)

- [ ] 🔴 **High-priority bench tests once J5/J6 are fitted** (user, 2026-12-02): generator → CH32 ADC/HSADC (J6),
      generator amplitude/LC corner on CH_AIN0 (J5), then ADC10065 → DVP once U10 is fitted. List in `.claude/TODO.md`.
- [ ] **Board #2 bring-up**: same sequence (`picotool load`, `fw/tools/wchuart.py flash`, `selftest`); record its RP chip ID
      and CH32 UID; do the crystal swap (URGENT section) and try a SWIO 1 kΩ bodge to settle item 2.

- [ ] **QSPI link pull resistors (E29, 2026-12-04):** **Schematic done 2026-12-23 (D120): R99 10 kΩ `QSPI_CS` → +3V3_CH (links sheet). PCB: placed + routed 2026-12-23; SW3 reference fixed; left: SWIO/SWCLK references → TP1/TP2, R99 position.** a floating QSPI nCS (CH32 PE11 ↔ RP GPIO7) started the RP's
      next transfer early. The firmware now pulls nCS up and SCK down when released; a 10 kΩ pull-up on nCS in rev B
      would make that independent of firmware. Recommended (one 0402). Only other E29–E37 candidate: LOGIC6/7 to GPIOD
      (optional, open question for the user in `.claude/TODO.md`); nothing else asks for a rev B change.

- [ ] SWIO/RVSWD bit timings vs the H417, once item 2 is worked around (external 1 kΩ bodge on board #2?).
- [x] Y1 frequency (Si5351 crystal): 12 MHz, from the batch BOM and a measurement on CLK1 (2026-12-02, D76).
- [ ] LC filter (L3/L4 470 nH) corner and Si5351 amplitude into the ADC10065.
- [ ] CH32 temperature at full USB3 load (D25 estimate +20–25 °C). Idle baseline on board #1: 34 °C with DS typical V25/slope (E4).
- [ ] Y2 (CH32 HSE) runs −27.5 ppm vs Y3 and −23 ppm vs Y1 (E4): check its load capacitors against the C50430 load
      capacitance (to verify) before relying on the HSE for USB (±500 ppm USB2 HS budget is fine; tighter uses are not).
- [ ] Thermal reliefs (23 starved), EP via-grid stencil, QR silkscreen over vias/J3 pads: check on the assembled
      boards whether any caused a soldering defect.
