# rp417 firmware v0.1 (bring-up)

Two programs. **Board #1 bring-up (2026-12-02): `selftest` 11/11 PASS** — see `/TODO.md` for the findings.

| Dir | Target | Base | Output |
|---|---|---|---|
| `rp/` | RP2354B supervisor | pico-sdk 2.1 + TinyUSB | `rp/build/rp417_rp.uf2` |
| `ch32/` | CH32H417MEU6 (V3F core only) | [ch32fun](https://github.com/cnlohr/ch32fun) | `ch32/rp417_ch32.bin` |

Both reuse the reference clone of ch32fun in `projects/tools/ch32fun` (run `projects/clone.sh` first):
the CH32 firmware builds on it, the RP firmware compiles its `minichlink/funprog` programmer core.

## Build

```sh
# RP2354B
cd fw/rp && mkdir -p build && cd build
cmake .. -DPICO_SDK_PATH=$HOME/projets/pico-sdk && make          # -> rp417_rp.uf2

# CH32H417 (riscv64-unknown-elf-gcc or the xPack riscv-none-elf-gcc)
cd fw/ch32 && make build                                         # -> rp417_ch32.bin
```

## First power-up

1. Hold **BOOTSEL** (SW1), plug J3, copy `rp417_rp.uf2` to the RP2350 drive. Later updates: console
   `bootsel`, or open the console port at 1200 baud.
2. The RP enumerates as **1209:0001 "rp417 supervisor"** (pid.codes *test* PID, to replace before sharing) with:
   - **CDC0 console**: `help`, `status`, `vmon`, `pwr on|off|cycle`, `rst`, `usbsel`, `capsel`, `si`, `freq`, `ch`, `swd`, `selftest`, `bootsel`
   - **CDC1**: transparent bridge to the CH32 USART1 (baud = host's line coding)
   - **HID**: funprog programmer for minichlink
3. RP boot state = standalone defaults (D15): CH32 domain on, NRST released, PB8/PB9 on J1, CAP_SEL = ADC10065,
   Si5351 outputs off. LED D6 green = idle, blue = programming, red at the end of a failed `selftest`.
4. Flash the CH32 — **on rev A use UART ISP through CDC1** (D73; works on blank and programmed chips):
   ```sh
   fw/tools/wchuart.py flash fw/ch32/rp417_ch32.bin      # pwr cycle -> BOOT, erase, program, verify, run (~12 s)
   ```
   SDI through the RP programmer (`minichlink -c 0x12090001 -C funprog -w fw/ch32/rp417_ch32.bin flash -b`) is
   intermittent on rev A (no SWIO pull-up, /TODO.md item 2) and minichlink does not identify the H417 yet. A blank chip
   also enters USB ISP on J2 (`1a86:55e0`).
5. Run `selftest` on the console:

   | Check | How |
   |---|---|
   | VSYS 4.4–5.5 V | RP ADC1 (100k/56k) |
   | CH32 off → rail < 0.3 V, on → > 3.0 V | D29 off-sequence, TPS22918 quick discharge, ADC0 |
   | CH32 UART `ping` | needs the CH32 firmware |
   | MCO = HSE 12 or 25 MHz ± 0.1 % | PIO edge counter on GPIO34, 100 ms gate (rev A boards carry 12 MHz, D72) |
   | LOGIC0..7 both directions | 12 patterns each way |
   | HSYNC/VSYNC RP→CH32, MARK CH32→RP | |
   | Si5351 answers on I2C0 | status register |
   | CH32 debug module (SWD) | funprog init, DMSTATUS read |

## Rev A crystal (D72)

Rev A boards were assembled with a **12 MHz** crystal on Y2 (BOM error, `/TODO.md` item 1). `fw/ch32` builds for it by
default (SYSCLK 48 MHz). After replacing Y2 with the 25 MHz part: `make build RP417_HSE_HZ=25000000`.

Y1 (Si5351) is 12 MHz too (D76): `fw/rp` assumes 12 MHz by default. After replacing Y1 with C70582:
`cmake -DRP417_SI_XTAL_HZ=25000000 .. && make`.

## Known limits / to verify on the board

- **SWIO has no pull-up on rev A** (net `SWIO_RP` = RP GPIO35 + U4 only). funprog tries 1-wire SWIO first, then
  2-wire RVSWD. 1-wire reads use the RP pull-up plus a 15 ns active precharge; RVSWD should not need it. Rev B: add
  a pull-up (TODO).
- SWIO/RVSWD bit timings are taken from cnlohr's ch570funprog and converted to ns at 150 MHz. They are untested
  against the H417, and minichlink's H41x flash path through a funprog programmer is unproven (SPEC §4 ⚠️).
- CH32 USART1 baud uses ch32fun's `UART_BRR` (SYSCLK/baud): correct once HSE_VALUE matches the fitted crystal (verified
  on board #1 with `ch ping` at 115200).
- ch32fun's own UART printf is **off**: on H41x it also drives PA12 (= J2_DP) as USART6 TX.
- The Si5351 driver: CLK0/CLK1 on PLLA (phase-coherent when they share it), CLK2 on PLLB, 8 kHz–150 MHz.
  Phase offsets (`si phase`) untested.
- Not in v0.1: V5F core, USB3/USBHS/DVP/HSADC tests, SD writes (SD read path added after v0.1: `fw/ch32/sd.c`, D75), the RP PIO counter, I2C link to the CH32, QSPI link, SAO.
