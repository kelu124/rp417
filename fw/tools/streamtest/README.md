# E28 transfer suite — RP counter → CH32 DVP → USB2 high speed → PC

pytest suite for the streaming path of [E28](../../../docs/experiments/E28.md) (decisions D107–D109). It runs on the
real board and checks **every sample**: each 10-bit value must be the previous one + 1 (mod 1024), with no bit above 9.

```
RP2350 PIO counter (fw/rp `cnt run <hz>`, D0..D9 + PCLK on GPIO20..30)
  → capture switch (`capsel rp`) → CH32H417 DVP, 10-bit JPEG mode, DMA ping-pong along a 384 KB ring
  → CH32 USBHS EP1 IN, burst mode (up to 32 KB per DMA set-up) → J1 → PC (libusb/pyusb, preallocated 4 MiB reads)
```

## Setup

- Board #1: RP on the PC (J3), J1 (silk "USB3") on the PC or a hub, both at once. The CH32 must have a 12 MHz HSE build
  (rev A) and the RP firmware with `cnt`, `hv`, `capsel`, `usbsel`, `freq` (fw/rp, any build since E1).
- udev rule for 1a86:5537: `sudo cp fw/tools/60-rp417.rules /etc/udev/rules.d/ && sudo udevadm control --reload`.
- Firmware: `APP=stream fw/usbhs/build.sh` → `fw/usbhs/build/usbhs_stream.bin`. For the alignment A/B test also
  `APP=stream OUT=usbhs_stream_ofs16 CFLAGS_EXTRA=-DRP417_RING_OFS=16 fw/usbhs/build.sh`.
- Python: pyusb, numpy, pyserial, pytest.

## Run (repo root)

```
RP417_BOARD_LOCK=/path/to/board.lock python3 -m pytest fw/tools/streamtest -v --with-ab
```

The suite flashes the stream firmware over UART ISP (`wchuart.py`), power-cycles the CH32 through the RP, and at the end
flashes `fw/ch32/rp417_ch32.bin` back. Options: `--noflash` (the stream firmware already runs), `--keep` (leave it),
`--with-ab` (alignment A/B, two extra flashes), `--endurance S` (default 30 s), `--rd B` (bytes per host read),
`--fw` / `--fw-ofs16` (binaries), `--results DIR` (default `fw/usbhs/build/streamtest`: `results.json` with every
number, `summary.md`). About 9 minutes with `--with-ab`. Peak host memory ≈ 1.3 GB (the endurance stream is kept
for the check).

## Tests

| group | test | passes when |
|---|---|---|
| link | `test_enumerates_high_speed` | 1a86:5537 at 480 Mb/s, bcdUSB 2.00, EP 0x01/0x81 |
| | `test_firmware_banner` | stream firmware banner, USBHS PLL locked with PLLCFGR2 0008072b (D105) |
| RP | `test_rp_firmware_status` | RP reports `usb_sel usb`, `cap_sel rp` |
| | `test_rp_counter_pclk[1, 10, 20.5 MHz]` | PCLK set within 0.2 % of the request; RP's own count of GPIO30 within 500 ppm of the setting |
| USB alone | `test_usb_ceiling_gen[2 K … 62 KB]` | 64 MiB of RAM counter data, 0 wrong, ≥ 26 / 32 / 35 / 36 / 36 MB/s per burst size |
| | `test_usb_gen_long` | 512 MiB in 32 KB bursts, 0 wrong, ≥ 36 MB/s |
| DVP → USB | `test_dvp_stream_rate[1 … 20.5 MHz]` | complete, 0 wrong, rate within 1.5 % of 2 × PCLK |
| | `test_dvp_max_rate` | stepping 19.5 MHz + 0.25 MHz: last clean 2 s run ≥ 20 MS/s (recorded) |
| | `test_dvp_chunk_sizes[256 … 4096]` | at 10 MS/s, never silent corruption; chunks ≥ 1024 samples complete |
| | `test_dvp_burst_sizes[8 K … 64 KB]` | at 18.75 MS/s, never silent corruption; 32 KB complete |
| | `test_overrun_is_reported` | at 23 MS/s the CH32 stops with OVERRUN, and what arrived is clean |
| | `test_restart_after_overrun_and_repeat` | after an overrun: 5 streams + a RAM burst in a row, all clean |
| | `test_dvp_endurance` | 20 MS/s for 30 s (600 M samples), complete and clean |
| commands | `test_bad_commands_rejected[…]` | unknown command, bad chunk sizes, bad burst length: `err` reply with the run id, link still in step |
| A/B | `test_alignment_ab` (`--with-ab`) | ring 16 B off a 32 B boundary: exactly 9 bad steps per ring pass, at the ring end (D107); default build clean again |

**Invariant in every DVP test: lossless or loud.** Either the run is complete and clean, or the CH32 reported OVERRUN
and stopped. Either way, the data that reached the PC is clean (`conftest.lossless_or_loud`).

## Protocol (fw/usbhs/stream.c)

EP1 OUT command packet: 1 command byte, 3 little-endian u32 arguments (zero-padded), u32 run id. Every UART report
line of that command ends with `id <run id>`, so the host never takes a late reply for the current one.

| command | arguments | CH32 action | UART report |
|---|---|---|---|
| `G` | len, n | send a len-byte RAM buffer of counter samples n times (len multiple of 2048, ≤ 65024) | `rp417 stream gen len … n … sent … id …` |
| `D` | chunk, n, burst | arm the DVP (chunk samples per DMA row, power of 2, 256–4096), stream n chunks in bursts ≤ burst bytes | `… armed …`, then `rp417 stream dvp … done … sent … bursts … maxbacklog x/slots OK\|OVERRUN\|HOSTGONE … id …` |
| other | | | `rp417 stream err cmd …` |

The host drains EP1 IN before each run (a burst can still be in flight after an overrun), allocates all read buffers
before arming the CH32, and scales the read timeout to the expected rate.
