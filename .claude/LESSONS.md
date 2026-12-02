# Lessons learned

What cost time or would have, and what to do differently. Newest first. Facts live in SPEC/TODO/DECISIONS; this file
holds the *how to work* part.

## Board #1 bring-up (2026-12-02)

### Manufacturing
- **Check the exported BOM line by line against the schematic fields before ordering.** The v1.0 `bom.csv` put the RP's
  12 MHz crystal (C50430) on all three crystals, which share one footprint, while the schematic and PCB fields were right.
  Reading the design files was not enough; the export is what JLC builds from. (`/TODO.md` urgent item + Must fix 1, D74.)
- **Keep production files as built.** Don't patch `bom.csv` after the fact: fix the design-to-export path and warn on the
  docs page (user decision, D74).
- **Label connectors with ref + role.** "USB3"/"USB2" alone was misread at the bench; J3 had no label.

### Bring-up order that worked
1. RP first: `picotool info -a` (blank chip in BOOTSEL), `picotool load -v -x --ser <chipid>`, then `selftest`.
2. **Measure every clock early.** CH32 `mco hsi|hse|pll2` + RP `freq` would have shown the 12 MHz HSE in a minute. A UART that
   only answers at a ratio of its configured baud (57.6k for 115200 = 48/100) is a clock-source error, not a UART bug.
   Sweep the host baud (`fw/tools/bringup/sniff.py`) before debugging the protocol.
3. CH32: identify through the bootloader (USB on J2 for a blank chip, UART via CDC1 always), then flash with
   `fw/tools/wchuart.py` (D73).

### CH32H417 programming
- The bootloader listens on **UART PA9/PA10 at 115200 after every power-up**, blank or programmed; the RP's `pwr cycle`
  is the BOOT entry. USB ISP on J2 only works on a blank chip on rev A.
- ISP identity: device_type **0x28**, chip_id **0x71** for the QFN88 MEU6 (wchisp upstream lists only QEU6 = 0x70),
  BTVER 2.40. wchisp 0.3.0 (release) has no H41x; upstream main has the 0x28 family file.
- Without a Rust toolchain, a ~200-line Python port of the wchisp protocol was faster than installing one. Validate a
  new flasher with a **negative verify on the blank chip** (must fail) and the ISP_KEY checksum before writing.
- SDI over 1-wire SWIO on rev A: only the first session after a CH32 power cycle is reliable; minichlink says "Unknown
  chip type" (HARTINFO 0x00212340 is stable, likely the real value). Don't sink time there while UART ISP works.

### microSD on the CH32H417 SDMMC (2026-12-02)
- The controller sends a new command as soon as CMD_SET is written. At the ~100 kHz init clock, back-to-back commands
  gave **index errors on CMD3/CMD7 that looked like a bit-shifted CID**. Waiting for CMD high plus ≥ 16 clocks before
  each command fixed it. Debug with a raw `sdcmd` console command: stepping the init by hand isolated it in one run.
- Never trust the first data transfer after init blindly: fill the buffer with a pattern first. Here bytes 0–3 and the
  last 16 stayed unwritten once. Then compare two reads with different prefills (`sdcheck`) before quoting speeds.
- Card-detect polarity came out opposite to the guess: measure it, don't infer it from the pull-up.

### Host / tooling
- **Find the board by USB identity, never by `/dev/ttyACMx`** (user request): pyserial `list_ports`, VID:PID 1209:0001,
  product "rp417 supervisor", `location` ending `:1.0` (console) / `:1.2` (CDC1). USB serial = RP chip ID.
- **Plug the RP into a direct PC port.** Behind the VIA hub chain, a soft reboot (`bootsel`, `picotool -x`) wedged the RP twice;
  only a replug fixed it. On a direct port it reboots fine.
- `lsusb` hangs on a wedged device: poll `/sys/bus/usb/devices/*/idVendor` instead, with `timeout` on every USB tool.
- A physical action (replug, second cable) needs the user: stop, say exactly which connector, and wait.
- Keep bring-up scripts in the repo (`fw/tools/bringup/`) with what each one showed; scratch files get lost.
