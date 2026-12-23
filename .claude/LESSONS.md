# Lessons learned

What cost time or would have, and what to do differently. Newest first. Facts live in SPEC/TODO/DECISIONS; this file
holds the *how to work* part.

## Link and limit tests E29–E36 (2026-12-04)

- **When an outcome depends on code layout, look for a window where the chip runs out of spec before your own init**
  (E37). The ×40 hang moved with RAMLOOPS and with unrelated new code; the cause was the flash clock left at /1 by
  ch32fun's SystemInit. A knob that only changes a value written *after* the suspect window (`RP417_FLASH_SCK=2`) not
  helping is evidence about where the window is.
- **The same result at every setting points at the test.** QSPI "every read 100 % bad" came from a hang left by an
  earlier failed 96 MHz write. Reproduce one failing row by hand right after the step that runs before it.
- **Check the counters before theorising.** The I2C "STAR2 read clears ADDR too early" theory was disproved by an
  exact ADDR count. A diagnostic counter in the ISR (pointer at the first byte of each read) found the real fault in
  one run: the pointer byte is lost.
- **Check one raw line against the parsed values before believing a failure count.** A key/value parser shifted by two
  words reported 200 failed power cycles that had all passed.
- **A pure function can be timed at 0 µs.** GCC moved the software CRC out of the timed window; put asm barriers around
  benchmarks. `__builtin_bswap32` called a libgcc routine in flash from a RAM loop: write the swap inline.
- **Short UART FIFOs lose replies.** The RP's UART FIFO is 32 bytes; while the RP is busy in a PIO measurement loop, the
  CH32 must wait before printing (100 ms).
- **Bisect a "does not boot" build against the last good binary before changing settings.** The ×40 build failure was
  not about the core voltage: the archived E21 ×40 binary still booted, HEAD at ×40 booted, and only RAMLOOPS=0 made
  today's source boot.
- **A delay loop from flash on HSI is slow:** 3.3 µs per pass, so 20 000 passes added 67 ms to boot. Measure delays
  with the RP (`pwrt on` banner time), don't guess them.

## Board #1 bring-up (2026-12-02)

### Manufacturing
- **Check the exported BOM line by line against the schematic fields before ordering.** The v1.0 `bom.csv` put the RP's
  12 MHz crystal (C50430) on all three crystals, which share one footprint, while the schematic and PCB fields were right.
  Reading the design files was not enough; the export is what JLC builds from. (`/TODO.md` urgent item + Must fix 1, D74.)
- **Keep production files as built.** Don't patch `bom.csv` after the fact: fix the design-to-export path and warn on the
  docs page (user decision, D74).
- **Choose the JLCPCB stackup before sizing impedance pairs, and name it in the order.** The outer prepreg sets the width:
  90 Ω is 0.1537 mm / 0.2032 mm gap on `JLC06161H-3313`. "No requirement" lets JLC choose the layers. Read the Chinese
  suffix notes in the calculator tabs: 3313A is marked "do not select". (D123, `docs/production.md`.)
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

- Before writing to a card that holds data, read the partition table: here FAT32 filled the card from LBA 0x800, so
  the MBR–partition gap was the only free area. Make the write test restore what it overwrote and check it.
- Single-block writes are slow at first (9 KiB/s for the first one, about 50 ms of card latency). Quote write
  speeds for a stated chunk size: 3.1 / 6.9 / 8.1 MB/s for 16 / 32 / 64 blocks.

### Feature tests and BOM checks (2026-12-02)
- **A JLC BOM line can merge parts and show only one comment**: "25MHz10pF" covered three 12 MHz crystals. Diff the
  part numbers per reference, never the comments (a 207-reference diff script took a minute).
- **A frequency that comes out at an exact ratio points to a reference-clock error**: 480 kHz for 1 MHz = 12/25 named
  the Si5351 crystal at once. Same pattern as the UART at 48/100 earlier.
- Watch 32-bit overflow in count × 1000 / ms: anything above about 43 MHz wrapped and looked like a broken path.
- Keep each CH32 console command under the RP bridge's 1 s reply window, or the test shows "timeout" rather than data.
- A path test needs a pattern source on the far side. The RP counter bus with static `cnt` patterns checked all 11
  capture-switch channels in seconds, before any DVP code.
- Look at the board (photo) before planning tests: U10 and the 2.54 mm headers are DNP, so the ADC10065 and
  GEN→ADC tests were impossible on board #1.

### ADC / HSADC speed tests (2026-12-02)
- **A rate that doesn't change with the prescaler means the CPU is the limit.** Polling gave about 343–360 kS/s at
  every ADC clock; DMA gave the exact theoretical rates. Use DMA as soon as you measure speed.
- **Check a rate two independent ways:** SysTick time per sample, and samples per period of a known stimulus (RP
  PWM). They agreed to 0.02 %.
- **The WCH library numbers DMAMUX channels from 0** (`DMA_MuxChannel1` = 0). Copying the macro name instead of its
  value put the request in channel 2's field, and the DMA never moved (CNTR unchanged): check CNTR first.
- **Find a stimulus already on the board:** PA4/PA5 (RP-driven HSYNC/VSYNC) are ADC inputs, and an output pin
  (PC2, LED) can be read by the HSADC. Grep the pin table for the ADC function of every RP-driven net.
- Read the datasheet's minimum ADC clock too: f_ADC 14–80 MHz, and HCLK/4 or /8 here is below 14 MHz although it still converts.
- **Keep the binaries:** each test session's firmware pair now goes to `fw/tests/` (D78). Rebuilding an old commit
  takes a git worktree plus `CH32FUN=` / `-DCH32FUN_PATH=` and `-DPICO_SDK_PATH=`.

### E1/E3/E4 experiments (2026-12-02)
- **When a peripheral stays silent, flip one input at a time while it is armed** and watch the flags. The DVP set only
  STR_FRM with every static level; toggling VSYNC, then HSYNC, one by one showed that storing starts at an HSYNC edge.
  A static sweep over polarities × levels (32 runs) showed nothing, because the edge happened before the arm.
- **Check that a test can fail:** the 256-sample chunks at 75 MHz failing (23 boundary errors) proved the gap
  detector works, so the zero-error runs mean something.
- **ch32fun printf prints `***` when a value overflows the field width** (`%03x` of 0x1234). Use `%x` for dumps.
- **Know the noise floor before quoting DNL:** with 16 averages, ±1.3 LSB of per-code "DNL" is pure noise over 4000
  codes. Look at block means for INL and at where the big steps sit (binary transitions = real; random = noise).
- **A command that re-initialises a peripheral confounds run-to-run comparisons:** each `dacramp` recalibrated the ADC
  and the offset jumped ±7 LSB. Hold everything fixed but one thing (a single calibration, then repeated reads) to
  find which step moves.
- **Gate a software frequency counter for ≥ 1 s:** `sleep_ms(100)` gates scattered ±25 ppm and made an early HSE
  reading (−9 ppm) wrong; 1–3 s gates agree to 0.4 ppm. Close the loop by measuring the same pair both ways.
- Clamp sums to the buffer type (avg 64 × 4095 saturated a uint16 buffer and produced nonsense, not an error).

### E5/E6 (2026-12-02)
- **A test script that runs another test in the middle must restore the state it relies on:** `selftest` put the
  capture switch back on the ADC side and every following DVP run "failed" (no data), at every clock.
- **Same interface clock, different source divider, different result:** SD 48 MHz worked from PLL/4 and failed from
  PLL/8 after CMD6. When raising a core clock, re-test every peripheral that shares the PLL, not only the CPU.
- **Flag a rejected step loudly:** the first E5 run labelled a section "48 MHz" while the CMD6 switch had been
  rejected and the clock never changed. Print the actual divider next to each result.
- Non-destructive storage tests on a card with data: cycle over a small window saved in RAM, verify, restore, compare.

### E2 clock / E9 USBFS (2026-12-02)
- **A "ready" flag is not a measurement:** USBHS_PLLRDY set for every PLL setting, right or wrong. Route the clock to MCO
  and count it; deliberately wrong settings that give the predicted wrong frequency prove the model.
- **Before porting a USB stack, diff the register struct against the families the library already supports:** the H41x
  USBFS matched the L103 layout, so the port was a clock block and two `#if` lines, and it enumerated first time.
- ~~Vary the CPU clock to find a throughput bottleneck~~ **Wrong on the CH32H417 V3F (E14):** code running from flash
  barely speeds up with HCLK (48 → 96 MHz: −8 %), so "same USB rate at 48 and 96 MHz" did not prove the ISR fast
  enough. Moving the ISR to RAM raised USB IN from 525 to 880 kB/s. Vary the *code location* (flash vs RAM) as well.
- Re-initialising a USB device in a test script re-enumerates it: turn it off, wait for the port to vanish, then on.

### SD high-speed debugging (2026-12-02)
- **Don't judge PASS with a substring:** `"0 bytes differ" in "470 bytes differ"` is true. Match the whole field.
- **When every setting of a sweep fails the same way, suspect the test, not the knob:** the identical error position
  across 16 timing settings was a read-sequence effect, not timing. Repeat the same check twice in a row: if the second
  passes, it is state left over by the previous operation.
- **Hunt the trigger by changing one thing in the sequence** (length 1, 2, 3, 64 after each other): the corruption
  followed a change of read length, so warm-up reads could never fix it, but a controller logic reset could.
- Make a read-compare check say *which* copy is wrong (count bytes still equal to the prefill).
- A helper script that hard-codes a divider (`sdhs 4`) silently changes meaning when the PLL changes: let the
  firmware compute dividers from the frequency.

### ADC 5 MS/s (2026-12-02)
- **A rate is only half the test:** 5 MS/s timed perfectly but carried 3–9 LSB of noise. Always measure DC noise against
  a slow reference, and vary one factor (clock source vs sample time) to see which one brings the noise.
- Test the measurement against a source impedance you know: buffered vs unbuffered DAC showed the sampling-time limit at once.

### E12–E14: dual ADC, V5F, flash vs RAM (2026-12-02)
- **Benchmark where the code runs before calling anything "CPU-limited":** the same 10-instruction loop took 2 µs per
  iteration from flash and 135 ns from RAM (×15). One small benchmark (same function compiled into `.text` and `.data`)
  would have saved every earlier "CPU-bound" guess. Read the memory-architecture page of the RM first: it says the V3F
  has no instruction cache and that shared SRAM is its zero-wait code area.
- **A second core is a free memory-corruption detector:** the V5F mailbox stopped after `sdhs` and exposed a DMA that
  had been writing 448 bytes past a 64-byte buffer since D86. Dump the memory around a variable that changes
  unexpectedly (`peek`) and look at the neighbours in `nm -n`.
- **"Writing a field starts an action" registers:** restoring a "default" value into BLOCK_CFG armed a transfer. When
  a peripheral register has a side effect on write (RM: "each time non-zero data is written…"), never write it back
  out of habit.
- **A workaround that "just works" may hide the real bug:** D86's RST_LGC pulse fixed a symptom of the stray transfer;
  `sdhs` also accepted a TRANERR that was a symptom. Revisit accepted errors when a new bug in the same path appears.
- **Check that the experiment actually changed the code:** a `sed` on a two-line statement matched nothing and the
  "without RST_LGC" run silently tested the unchanged firmware. `grep -c` the edit before flashing.
- In dual fast-interleaved mode, check the sample spacing, not only the average rate: 3.5-cycle sampling gives
  10.0 MS/s on average but alternating 7/9-clock gaps.

### E15 USB direct port (2026-12-02)
- **Timestamp both sides of a handshake on the device** (re-arm → next completion vs completion → re-arm): one counter
  pair settled "device or host?" that throughput numbers alone could not. Then halve the device time: no change in
  throughput = not the device.
- **Know the resolution of a host-side rate:** `usbfs.py` reads 64 KiB chunks over 5 s, so its IN rate moves in ≈ 1.5 %
  steps and the 880 vs 833 kB/s "drop" was mostly that. Prefer a device-side count over a short window.

### E16–E19 RAM loops, V5F checker, SD init, 156 MHz (2026-12-02)
- **Re-measure every "CPU-limited" result after moving the loop to RAM, with an A/B build of the same source**
  (`RP417_RAMLOOPS=0/1`): ADC polling went from 0.45 to 4.6 MS/s and DVP chunks from 512 to 32 samples; SD did not move
  (the card was the limit). One build switch, two binaries, one script: the comparison is clean.
- **Running the CH32's main core at 156 MHz means slowing its second core from 384 to 312 MHz, because both share one
  clock** (user's lesson). V3F = PLL / FPRE, V5F = PLL / HPRE (/1): with FPRE /4 the V3F caps at 100 MHz (PLL ≤ 400 MHz for the V5F; the E6 ×40 build ran SYSCLK at 480 MHz, over that limit:
  WCH's 480 MHz presets halve the V5F with HPRE /2),
  with FPRE /2 the PLL must drop to ≤ 320 MHz for the V3F's 160 MHz limit. Pick the split per experiment: 96/384 (default)
  for V5F work, 156/312 when the V3F is the bottleneck.
- **A second core can starve the first on shared RAM:** a V5F loop of plain loads on one mailbox word locked the V3F out
  completely (looked like a firmware hang: no console, needs a reset). Add a pause to every V5F polling loop. When a
  two-core test hangs, first suspect the idle loop.
- **Shared SRAM contends per 128 KB block, not per clock ratio.** A polling V5F slowed V3F RAM code 1.66–2.1×, which I first
  blamed on the 156 MHz clock ratio. The real change was mine: an initializer moved the mailbox from `.bss` into `.data`,
  next to the RAM code. Back in `.bss` (another block): no slowdown at any rate, either clock. When a result flips between
  two builds, list everything that moved (`nm -n`), not only the parameter you meant to change.
- **Make the debug path minimal before guessing:** the `v5f chk` command (start and stop the checker with no data) hung
  too, which ruled out the DVP, the ring logic and the printf in one step.
- **Integer time constants lie at odd clocks:** ch32fun `DELAY_US_TIME` = HCLK/8/1e6 = 19 at 156 MHz (19.5): every µs
  printed was 2.6 % off and rates looked 2.6 % low. Cross-check one rate against a known source (RP counter at 75 MHz)
  whenever the clock changes.
- **A bug that "went away" can be hidden by speed:** the SD first-read glitch vanished at 96 MHz with RAM code and came
  back with flash code or at 48 MHz. Bisect the factors (clock × code location × the suspected fix) before deleting a
  workaround.
- **Report live state from a worker core:** the first V5F checker wrote its stats only at the end, so lagging runs
  printed stale numbers from the previous run. Publish counters as they change and wait for the worker to finish.

### E21–E24 autonomous TODO pass (2026-12-03)
- **Compare register sequences with the vendor example before hunting timing.** The SD first-read glitch took E18 and
  half of E24 (delay sweeps, function bisect) before a look at WCH's `SD_ReadSingleBlock` showed the difference: DMA
  address written after BLOCK_CFG. When a peripheral misbehaves only "sometimes", diff our register order against
  the EVT example first.
- **"Every check passed" is not "in spec" (user, 2026-12-03).** The 156 MHz main-core setting (E19, ×26 + FPRE /2) runs
  the CH32's flash above the 150 MHz HCLK its reference manual allows (RM V1.8 46.4.1), even though every check passed
  (selftest, SD, ADC, DVP, flash checksum). The datasheet's 160 MHz is the core/bus limit; the flash has its own, lower
  one. Before adopting a clock, read the RM limit of every block it feeds, not only the core limit; keep in-spec builds
  as the recommendation (×24 = 144 MHz) and flag the others (D99).
- **An undefined macro reads as 0 in `#if`.** `FUNCONF_SYSTEM_CORE_CLOCK` is only defined later by ch32fun for default
  builds, so the new flash-clock rule picked SCK /1 (flash at 96 MHz) for the default ×32 build; only `fcnt` showed it.
  Compute derived clocks in our own macros and add `#error` range checks.
- **Benchmarks of pure functions get merged or dropped by GCC.** A bare call with an unused result vanished; 16 identical
  calls became one. Use the result (volatile sink) and a volatile argument.
- **A figure that stays identical across very different conditions is a measurement bug.** "V3F free 6.3 %" at every
  chunk size, both clocks and half the data rate: the reference was wrong, not the chip.
- **Snapshot sources with every binary set.** Firmware kept changing while runs were queued; a source snapshot per build
  set (and one final rerun on the final tree) keeps each archive's sources, binaries and results consistent.
- **Never `rm` with a possibly empty variable** (user rule): overwrite with `cp` or guard with `${S:?}`.

### E28 test suite (2026-12-03)
- **Quote the sustained figure, not the peak.** 2 s sweeps said 20.5 MS/s; a 30 s run at 20 MS/s overran. Add an
  endurance test before calling a rate the limit.
- **A first suite run that fails everywhere usually tests the harness.** One read timeout too short left a burst in
  flight; every later test then read stale data and a late UART reply. Tag commands with an id that the device
  echoes, drain the data pipe before each run, and allocate everything before starting the device.

### E28 DVP → USB stream (2026-12-03)
- **Check a stream at its wrap points.** The first run had 9 bad steps per 128 K samples, all at the ring end: a 16-byte
  alignment left the last 16 bytes of the ring unwritten. A check of chunk heads and tails only (as `dvp_stream`) would
  have passed it. Verify every sample, then look at *where* errors sit (index mod ring, mod chunk) before guessing.
- **A throughput test measures the reader too.** The first ceilings (16.7 MS/s, then overrun at the first 4 MiB read)
  were pyusb allocating a new array per read. Log the device's backlog next to the host rate to see which side is late.
- **Bigger is not always better:** 4 MiB reads were worse than 1 MiB until the buffers were preallocated; 64 KB USB
  bursts worse than 32 KB (more of the ring in flight).

### E27 USB2 high speed (2026-12-03)
- **A vendor library is tested on the vendor's board only.** WCH's `RCC_USBHSPLLReferConfig()` writes its constant
  unshifted; with WCH's 25 MHz crystal the constant is 0 and the bug is invisible. Off the reference design, check the
  bits a library call writes against the RM (read the register back and decode it) before trusting it.
- **Reading the target's UART after a reset: no other process may hold the port.** `wchuart.py reset` still owned the
  bridge when the banner went out, so the script read nothing; an RP `pwr cycle` from the reading script shows it all.
- **Device permissions are part of the test setup:** a new VID:PID needs a udev rule (user, sudo) before pyusb can
  open it; ship the rule in the repo (`fw/tools/60-rp417.rules`).

### E26 CDC1 baud fix (2026-12-03)
- **A "keep the host's setting" fix changes what every other user of the line sees.** Keeping the host's CDC1 baud
  across a CH32 power-on broke the RP selftest whenever the last program had opened CDC1 at another baud: the selftest
  and `ch` share that UART, the CH32 boots at 115200, and Linux sets a baud on every open. List every user of a shared
  resource before changing its default; code that power-cycles a chip knows its boot state and must use it.
- **Test a fix on the board before calling it done.** It was built and committed in ebffd43 but not flashed; the
  regression showed in the first selftest.

### E20 SRAM split (2026-12-02)
- **Read the linker map before blaming the CPU:** the default ch32fun script puts RAM code, DMA buffers and the stack in
  one region; `nm -n` showed the DVP buffer starting 40 KB after the V3F's RAM code. A layout switch (`RP417_SRAM_SPLIT`)
  turned "32-sample chunks impossible" into "clean" without touching the code.
- **NOLOAD sections are not zeroed:** moving a variable that relies on zero-init (the V5F mailbox magic) out of `.bss`
  needs an explicit clear at boot.

### Hooks (2026-12-02)
- **Test a hook in a throwaway clone with synthetic states**: clean, change, a further edit, after an ack, build files only.
  The first fingerprint hashed only `git status` lines, so a second edit to an already-modified file looked
  "acknowledged". Hash the diff content too.
- A hook cannot judge "significant": make it detect *work without a matching record* and leave the judgement to
  Claude, with an explicit acknowledge path and a `stop_hook_active` loop guard.

### Host / tooling
- **Find the board by USB identity, never by `/dev/ttyACMx`** (user request): pyserial `list_ports`, VID:PID 1209:0001,
  product "rp417 supervisor", `location` ending `:1.0` (console) / `:1.2` (CDC1). USB serial = RP chip ID.
- **Plug the RP into a direct PC port.** Behind the VIA hub chain, a soft reboot (`bootsel`, `picotool -x`) wedged the RP twice;
  only a replug fixed it. On a direct port it reboots fine.
- **The bench PC has only one direct USB port** (bus 1 port 1). Default: RP (J3) there, CH32 J2 behind the dock hub. Swap them
  only for a USBFS throughput run (the hub costs ~25 % OUT, E15), and ask the user before any RP reflash while J3 is on the hub.
- `lsusb` hangs on a wedged device: poll `/sys/bus/usb/devices/*/idVendor` instead, with `timeout` on every USB tool.
- A physical action (replug, second cable) needs the user: stop, say exactly which connector, and wait.
- **One board, one test process.** A background suite that looked dead (no output: Python buffers stdout into a file)
  was still running when a second copy started, and a manual `wchuart.py info` (= `pwr cycle`) hit the middle of both.
  Run suites with `PYTHONUNBUFFERED=1` under `flock`, refuse to start if `fuser /dev/ttyACM*` shows a user, and never
  touch the board by hand while a suite runs.
- Keep bring-up scripts in the repo (`fw/tools/bringup/`) with what each one showed; scratch files get lost.
