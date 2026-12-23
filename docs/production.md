# Production (JLCPCB)

How to order the board (current files: v2.0A), fabricated and assembled by JLCPCB. Background: [bill of materials](bom.md),
[layout and routing](layout.md).

> ⚠️ **Known BOM error in v1.0 (found 2026-12-02):** `bom.csv` lists **C50430 (12 MHz)** on Y1, Y2 *and* Y3. Only Y3
> (RP2354B) should be 12 MHz: Y2 (CH32 HSE) must be **C9006** 25 MHz 12 pF and Y1 (Si5351) **C70582** 25 MHz 10 pF,
> as in the schematic. The v2.0A `bom.csv` is corrected. v1.0 boards already built run with the 12 MHz part (D72).

## Files

| File | Where it goes |
|---|---|
| [rp417.zip](https://github.com/kelu124/rp417/raw/main/hw/production/rp417.zip) | PCB order → *Add gerber file* (6 copper layers, mask, paste, silkscreen, edge, PTH + NPTH drill) |
| [bom.csv](https://github.com/kelu124/rp417/blob/main/hw/production/bom.csv) | PCB Assembly → BOM |
| [positions.csv](https://github.com/kelu124/rp417/blob/main/hw/production/positions.csv) | PCB Assembly → CPL (pick and place) |
| [netlist.ipc](https://github.com/kelu124/rp417/blob/main/hw/production/netlist.ipc) | optional IPC-D-356 netlist for electrical test |

Order only from these files: `hw/gerber_to_order/` (2026-12-22, before the v2.0A changes) and `rp417_v1.zip` (v1 project
archive) are kept for reference.

All of them come from the routed board `hw/rp417.kicad_pcb` (exported from KiCad). Regenerate them after any board
change, together with the [images](images/) (`hw/gen/gen_site.py`).

## PCB order settings

| Setting | Value |
|---|---|
| Layers | 6 |
| Dimensions | 53.98 × 85.6 mm |
| PCB thickness | 1.6 mm (actual 1.5384 mm, accept the reminder) |
| Outer / inner copper | 1 oz / 0.5 oz |
| Specify stackup | **Yes** |
| Layer stackup | **JLC06161H-3313** (no letter suffix) |
| Min track / clearance used | 0.1 / 0.1 mm |
| Min via | 0.4 mm pad / 0.2 mm drill |
| Assembly | both sides |

Check the 6-layer capabilities (via size, track/space, solder-mask dams between the 0.4 mm-pitch QFN pads) and
use the stackup below.

## JLCPCB stackup: JLC06161H-3313 (D123)

The USB3 SuperSpeed and USB2 pairs are 90 Ω differential **only** on this stackup. Do not leave "No requirement".

| Layer | Board layer | Material | Thickness (mm) |
|---|---|---|---|
| L1 | F.Cu | copper 1 oz | 0.0350 |
| | | prepreg 3313 RC57% | 0.0994 |
| L2 | In1 GND | copper 0.5 oz | 0.0152 |
| | | core | 0.5500 |
| L3 | In2 signal | copper 0.5 oz | 0.0152 |
| | | prepreg 2116 RC54% | 0.1088 |
| L4 | In3 power | copper 0.5 oz | 0.0152 |
| | | core | 0.5500 |
| L5 | In4 GND | copper 0.5 oz | 0.0152 |
| | | prepreg 3313 RC57% | 0.0994 |
| L6 | B.Cu | copper 1 oz | 0.0350 |

Total 1.5384 mm ±10 %. The thicknesses were read on the calculator's 3313A tab, which JLCPCB marks as a duplicate; its
total equals the one the order page gives for 3313. KiCad uses εr 4.1 (3313) and 4.16 (2116) from JLCPCB's pages, and its
default 4.5 for the cores (not a JLCPCB figure; it does not affect the USB pairs).

[JLCPCB impedance calculator](https://jlcpcb.com/pcb-impedance-calculator) check (2026-12-23), 90 Ω, 8 mil spacing:

| Type | Layer / reference | Width for 90 Ω | Board |
|---|---|---|---|
| Differential pair (non coplanar) | L1 / L2 | 6.05 mil | 6.05 mil (0.1537 mm) |
| Coplanar differential pair, 8 mil to copper | L6 / L5 | 5.88 mil | 6.05 mil |

- **Avoid 3313A** ("duplicate, do not select, to be discontinued") and **3313B / 3313C** ("special").
- 1080, 2116 and 7628 change the outer prepreg, so the pairs would have to be re-routed with another width.
- In JLCPCB's preview, check the order F_Cu, In1_GND, In2_Sig, In3_PWR, In4_GND, B_Cu.

## Assembly

- **Both sides** are populated (most decoupling and series resistors are on the bottom).
- **Consigned part:** U1 **CH32H417MEU6** is not stocked by JLCPCB; it is supplied by the user and sent to JLCPCB
  (D43, D58).
- **Not assembled (DNP):** U10 **ADC10065** (hand-soldered by the user, D42) and the 2.54 mm headers **J5, J6, J7**
  (D68). They are absent from the BOM and CPL.
- **Thin stock** at the last check: RP2354B and the RP2350 SMPS inductor (AOTA-B201610S3R3). Reserve them early.
- **Check every part's rotation** in JLCPCB's placement preview: the CPL uses KiCad's rotation convention, which
  differs from JLCPCB's for some packages (QFNs, SOT-23-6, USB-C).

## Crystals: do not mix them up

| Ref | Use | LCSC | Part | Frequency / load |
|---|---|---|---|---|
| Y1 | Si5351 | C70582 | X322525M**M**B4SI | 25 MHz / 10 pF |
| Y2 | CH32 HSE | C9006 | X322525M**O**B4SI | 25 MHz / 12 pF |
| Y3 | RP2354B | C50430 | see `bom.csv` | 12 MHz / 10 pF |

If JLCPCB cannot supply C9006, use **C5444544** (YXC XL2EL89COI-111YLC-25M, 25 MHz / 12 pF; D125) and check on its
drawing that the crystal is on pads 1 and 3. Do not use C13740 or C5280577 (20 pF) or C70593 (18 pF).

## Before ordering

- Review the 23 starved thermal reliefs (GND pads with fewer than two spokes into the pour).
- Check the QR codes where they cross vias and J3's pads (the fab clips silkscreen over exposed copper).
- Compare the LCSC USB-C and microSD footprints with the manufacturer drawings (D59 waives 21 DRC errors inside them).
- Check JLCPCB's stencil recommendation for the via grids in the U1/U2 exposed pads (open vias can wick solder).
- Check stock and prices of every BOM line on the day of the order.
