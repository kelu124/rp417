# RP2350 ↔ CH32 UART protocol (v0.1)

Link: RP GPIO0/GPIO1 (UART0) ↔ 220 Ω ↔ CH32 PA10/PA9 (USART1), **115200 8N1**, ASCII lines.

- Request: `<cmd> [arg]\n` (`\r` ignored), ≤ 63 characters.
- Reply: zero or more data lines, then **`ok`** or **`err <reason>`**. Lines end in `\r\n`.
- Lines starting with `#` are unsolicited events (e.g. `# rp417-ch32 0.1 boot` after reset). The RP ignores them
  while waiting for a reply.
- Normally the RP bridges this UART to its USB CDC1 port, so a host can type the same commands. When the RP itself
  sends a command (console `ch …`, `selftest`), it takes the UART over until `ok`/`err`.

| Command | Reply data | Meaning |
|---|---|---|
| `ping` | `pong` | liveness |
| `ver` | `rp417-ch32 <ver> <date> <time> hse … pll x… = … hclk … fpre … flash actlr … ramloops …` | firmware build: crystal, PLL, V3F clock and prescaler (E19), whether the polling loops run from RAM (E16) |
| `clk` | `sysclk <Hz> hse <Hz> cfgr0 <hex>` | configured clocks |
| `led <0-7>` / `led hb` | — | D7 RGB (bit0 R, bit1 G, bit2 B) / back to green heartbeat |
| `mco <off\|sys\|hsi\|hse\|pll2\|utmi\|ss2\|eth8\|serdes16>` | — | MCO source on PB0 (default `hse`, counted by the RP on GPIO34); `ss2` = USBSS_PLL/2, `eth8` = ETH_PLL/8, `serdes16` = SERDES_PLL/16 (RM V1.8 RCC_CFGR0) |
| `usbsspll <refsel\|off>` | `usbsspll refsel <r>: locked\|no lock after <n> polls, pllcfgr2 <hex>` | E7a: USBSS_PLL on with USBSSPLL_REFSEL = r (0..7 = 20/24/25/30/32/40/60/80 MHz reference), or off |
| `lin` | `logic <hex>` | read LOGIC0..7 (PD12 PD13 PD14 PD15 PD10 PD11 PC6 PC7) |
| `lout <hex>` | — | drive LOGIC0..7 (push-pull) |
| `lz` | — | LOGIC0..7 back to inputs (default after reset) |
| `sync` | `hsync <0\|1> vsync <0\|1>` | read PA4/PA5 (driven by the RP) |
| `mark <0\|1\|z>` | — | drive PB14 low/high or release it |
| `sd` | `sd_cd <0\|1>` | microSD card-detect PD0 (pull-up on): **0 = card in, 1 = no card** (measured) |
| `rcc` | `ctlr … cfgr0 … pllcfgr … cfgr2 … pllcfgr2 …` | RCC dump (SYSPLL source/multiplier for SDCLK) |
| `sdinit [flush]` | `sd no card (sd_cd 1)`, or 2 lines: CID (mid, oid, pnm, rev, psn, date), then type/rca/ocr/width/sectors/clkdiv; or `sd init failed step <n> flags <hex> resp <hex>` | SD init (D75): CMD0, 8, ACMD41, 2, 3, 9, 7, ACMD6 (4-bit), 16; data clock SYSPLL/8; `sdinit 0` skips the throw-away read at the end of init (E18, D96), the setting sticks |
| `sdfirst <lba> <d1> <d2> [rounds] [pos d3]` | per bad round: `round …: e …, … bytes differ (…), guard before …, after …; first word read … ref …`; then `sdfirst lba … d1 … d2 … pos … d3 …: … of … first reads wrong` | E24 (D101), read-only: re-init without the throw-away read, first read with delays (d1 before CMD17, d2 after it, d3 µs at pos 1–4 inside sd_read before BLOCK_CFG, 5/6 before/after the buffer prefill), compared with a second read. Ends with a normal `sd_init`. |
| `sdwfirst <lba> [rounds] [nblk]` | per bad round (and round 0): `round …: write … readback …, … words wrong (first at byte …)`; then `sdwfirst lba … n … worder …: … of … first writes wrong (… words, first at byte …), … not restored` | E26 (D104): save, `sd_init` without the throw-away read, pattern write as the first transfer, read back, restore and verify; refuses LBA outside 0x400–0x7ff (hex args) |
| `sdcid` | raw CID and CSD words | |
| `sdrd <lba>` | bytes 000–01f and 1f0–1ff + byte sum | read one block (hex lba); buffer pre-filled with 0xEE |
| `sdcheck <lba> <n> [chunk]` | `sd check … <k> bytes differ` | read each chunk twice (0x00 / 0xFF prefill) and compare |
| `sdbench <lba> <n> [chunk]` | `sd read … KiB/s` | read throughput, chunk ≤ 16 blocks |
| `sdclk [hi\|lo <div>]` | `clkdiv <hex>` | SDMMC CLK_DIV: hi = SYSPLL/div, lo = SYSPLL/div/64 |
| `sdcmd <idx> <arg> [flags]` / `sdctl [hex]` | responses + STATUS / CONTROL | raw debug access. **Can write to the card**: no data commands without a reason |
| `sdwtest <lba> <n> [chunk]` | `sd wtest … words wrong, … chunks not restored; … KiB/s` | **writes the card**: save, pattern, verify, restore, verify (D77) |
| `cap` | `cap <hex>` | read D0..D9 (bits 0–9) + PCLK (bit 10) on the DVP pins as GPIO |
| `capstat [n]` | `cap ever1 … ever0 … toggling …` | sample the bus n times (default 0x2000) |
| `fcnt [ms]` | `fcnt <edges> edges in <ms> ms = <Hz> Hz` | count CAP_PCLK on PF2 (TIM8_ETR, /8), default 100 ms (RP bridge waits 1 s) |
| `adc [ch] [n]` | `adc ch … avg … min … max … = … mV` | ADC1, 12-bit, average of n (default ch 10 = PC0 CH_AIN0) |
| `adcrun <ch> <pre> <smp> [n] [lp] [flags]` | `adcrun … -> <S/s>; min … max … mean …; rises …, samples/period x100 …` | ADC1 continuous capture of n samples (≤ 0x4000). pre 0–3 = HCLK/2/4/6/8; smp 0–7 = 1.5…239.5 cycles; flags: 1 DMA (default), 2 input buffer off, 4 AUX fast sample times (D79); 8 = ADC clock from the USBHS PLL, pre = code, f_ADC = 480 MHz/(code+5) (D87: `adcrun 5 1 5 4000 0 f` = 5 MS/s) |
| `adcdump <start> [count]` | hex samples, 16 per line | samples of the last `adcrun`/`hsrun` (≤ 0x80 per call) |
| `hsrun <ch 0-3> <div> [n]` | `hsrun … -> <S/s>; min … max … mean …` | HSADC DMA capture, clock = PLL_CLK/(div+1); div 1 = 96 MHz = 19.2 MS/s. div 0 is out of spec |
| `dvpcap <chunk> <nchunks> [ms]` | `dvpcap ok|TIMEOUT chunk … events … ifr|st …; … S/s; steps!=1: …` | E1: DVP capture of chunk × nchunks samples (≤ 0x10000) into one buffer, checks the +1 counter sequence |
| `dvpstream <chunk> <ms>` | `dvpstream chunk … : chunks … samples (… S/s), bad chunks …` | E1: sustained ping-pong stream, per-chunk continuity check (first = prev last + 1, last = first + chunk − 1) |
| `dvpv5f <chunk> <ms> [base1]` | `dvpv5f chunk … : chunks … samples (… S/s), …; v5f done checked … chunks, bad samples … (first …), lag max … of … slots, overrun …, busy … %, caught up … ms after` | E17 (D95): DVP stream into a 64 K-sample ring, every sample checked live by the V5F (needs `v5f start`); chunk = power of 2, 16–4096 E22 (D100): base1 = 20164000 (block 3) or 20140000 (block 2, overwrites the sdcheck/sdstream scratch) puts the odd ring slots in another SRAM block. |
| `dvpv5frun <chunk> <ms>` | `dvpv5frun chunk … : chunks … samples (… S/s), ifr …, waited … ms; v5f done bad samples … (first …), busy … %; v3f free … % (… loops, ref … us per 16)` | E23 (D102): the V5F re-arms the DVP ring and checks each chunk; the V3F runs its RAM ALU loop meanwhile. Pause between the V5F's DVP->IFR polls = `v5f idle <n> <chk>` (chk). Needs `v5f start`. |
| `dvpdump <start> [count]` / `dvpreg [1]` / `dvppol <bits>` | hex samples / registers + GPIO inputs / CR0 override | DVP debug: polarity bits 02 V, 04 H, 08 P; 80 = RAW mode |
| `dac <1|2> <code> [boff]` / `dac off` | `dac … ctlr … dor …` | E3: DAC1 → PA4, DAC2 → PA5 (boff 1 = output buffer off); release the RP side first (`hv off`) |
| `dacramp <ch> <step> <avg ≤ 10> [boff] [settle_us] [smp]` | `dacramp points … in … ms` | E3: DAC code ramp read by ADC_IN4/IN5; per-code sums of avg readings in the `adcdump` buffer |
| `adccal [bufen]` | `adccal bufen-before-cal … rdatar after cal …` | re-run ADC1 reset + calibration (bufen 1 = input buffer on during calibration) |
| `ts [n]` | `ts n …: vsense … mV, vrefint … mV …; T = … C (DS typ); AVDD from vrefint … mV` | E4: temperature sensor (IN16) + VREFINT (IN17), AVDD assumed 3.3 V for the mV values |
| `sdstream <lba> <win ≤ 100> <chunk ≤ 40> <total>` | `sdstream … KB/s; write us min/avg/max; verify …; restore ok` + histogram line | E5: cyclic writes over a saved window, per-chunk latency log2 histogram, verify, restore |
| `sdtune [dato dati clkcmd]` | `tune dato … dati … clkcmd …` | D86: SDMMC TUNE_DATO / TUNE_DATI / TUNE_CLK_CMD (RM 33.3.14–16) |
| `sdhs [div]` | `cmd6 check …`, `cmd6 switch …`, `sd clkdiv …` | E5: CMD6 high-speed switch then SDCLK = PLL/div (default 48 MHz); works at PLL ×16 only (D83) |
| `sdclkraw <hex>` | `clkdiv …` | raw SDMMC CLK_DIV (bit 10 phase invert, 9 high-speed mode, 8 output enable, 4:0 divider) |
| `adcdual <ch> <pre> <smp> [n] [flags]` | `adcdual … -> <S/s>; min … max … mean adc1 … adc2 …; rises …, samples/period x100 …` | E12/D89: ADC1+ADC2 fast interleaved, DMA 32-bit words, stream time-ordered in `adc_buf` (read with `adcdump`); flags as `adcrun` (default 0xc: buffer on, USBHS clock) |
| `v5f start \| stat \| bench <alu\|itcm\|ram\|mem> [n] \| idle <nops> [chk nops]` (and `chk`: debug, start/stop the DVP checker with no data) | `v5f start: magic … hart 1 sp …` / `v5f magic … loops … mcycle … -> <Hz>` / `v5f bench …: v3f <us> … \| v5f <us> <cycles> … match` | E13/D90: start the V5F (once per reset), its clock (mcycle over 100 ms SysTick), same loop on both cores. Default pauses 100 nops (D97): never let the V5F spin on shared RAM |
| `flashcfg [ehmod 0\|1] [sck 0-2]` | `flash actlr … (ehmod …, enhance_status …, sck …)` | E14/D90: FLASH_ACTLR enhanced read mode / wait states (EHMOD on at boot) |
| `flashsum [len] [reps]` | `flashsum len … reps …: fnv …, reps differing …, … us (… KB/s), actlr …` | E21 (D99): FNV-1a of flash words 0..len (data reads through the flash interface; loop in RAM); host compares with the .bin (`clockspec.py`). |
| `bc0 [hex]` | `bc0 <hex>` | V3F CSR 0xBC0 CPU_RUN_CTLR (prefetch `pipe_acc`), read/write |
| `peek <addr> [words ≤ 32]` | `peek <addr>: <words>` | debug: dump RAM/registers (found D91) |
| `usbfs stat timing` | stat line + `usbfs in timed <n> wait avg_ns … max_us … dev avg_ns … max_ns … hist <12 bins>` | E15/D92: EP3 IN re-arm → next completion (host) and completion → re-arm (device); hist bin k = waits in [2^k, 2^k+1) µs |
| `usbfs on \| off \| stat` | `usbfs on: 0` / `usbfs addr … mis … setups … stream … in_pkts … out_pkts … out_bytes … out_errs …` | E9 (D85): CDC ACM test device on J2 (1209:d035); data protocol in `fw/ch32/usbfs_test.c`, host side `fw/tools/bringup/usbfs.py` |
| `usbpll [src div ref] \| usbpll off` | `usbpll … LOCKED|no lock after … us, pllcfgr2 … ctlr …` | E2: USBHS PLL (src 0 HSE, 1 HSI, 2 ETH 20M, 3 PLLCLK; ref 0 25, 1 20, 2 24, 3 32 MHz); default 3 8 2; enables UTMI (`mco utmi`) |
| `help` | command list | |

RP console additions used by the tests (fw/rp `help`): `cnt <hex>|z` drives D0–D9 + PCLK on the counter bus;
`sq hsync|vsync <hz>|off` outputs a PWM square wave to CH32 PA4/PA5 (ADC_IN4/5); `cnt run <hz>` / `cnt stop` runs the
PIO counter (D0–D9 incrementing, PCLK = hz, ≤ 75 MHz); `hv <h> <v>` / `hv z` sets static HSYNC/VSYNC levels. All refuse
while the CH32 is off (D29); `pwr off` stops the counter first. DVP sequence (D81): `hv 0 1`, arm `dvpcap`/`dvpstream`,
`hv 0 0`, `hv 1 0`. `hv off` also disables the RP pad input buffers (analog use of PA4/PA5, E3).

Rule (D29): every CH32 pin facing the RP is an input after reset; the CH32 only drives a shared line
when told to (`lout`, `mark`), and the RP releases its side first.
