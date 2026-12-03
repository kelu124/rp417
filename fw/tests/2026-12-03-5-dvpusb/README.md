# 2026-12-03-5 — RP counter → CH32 DVP → USB2 high speed → PC (E28)

| path | what |
|---|---|
| `rp/`, `ch32/`, `bin/rp417_rp.uf2`, `bin/rp417_ch32.bin` | main firmware pair before and after the test (unchanged from 2026-12-03-3) |
| `bin/usbhs_stream.bin` | `APP=stream fw/usbhs/build.sh`: WCH USBHS stack + `stream.c`, ring 256 KB 32-byte aligned (runs 3–6) |
| `bin/usbhs_stream_ofs16.bin` | same with `CFLAGS_EXTRA=-DRP417_RING_OFS=16`: ring 16 bytes off a 32-byte boundary (run 4 A/B; same layout as the first build of runs 1–2) |
| `bin/usbhs_stream_ring384k.bin` | same with `CFLAGS_EXTRA=-DRING_BYTES=393216` (48 slots, run 7) |
| `usbhs/build.sh`, `usbhs/stream.c`, `usbhs/src/` | build script, stream application, patched WCH sources of the default stream build |
| `scripts/dvpusb.py` (+ `usb3test.py`, `dvpcap.py` it imports) | the test |
| `results.txt` | all runs in order |

Results: `docs/experiments/E28.md`.
