# fw/tools — host-side helpers (bring-up)

Both find the board by **USB identity**, never by `/dev/ttyACMx`: VID:PID `1209:0001`, product "rp417 supervisor",
interface 0 = console (CDC0), interface 2 = CH32 UART bridge (CDC1). The USB serial number is the RP2350 chip ID,
so two boards can be told apart (`--serial` in `rp417con.py`).

| Tool | Use |
|---|---|
| `rp417con.py [--if N] [--serial SN] cmd…` | send console commands, print replies (`rp417con.py selftest`) |
| `wchuart.py info \| flash <bin> \| verify <bin> \| reset` | **flash the CH32 over UART ISP** through CDC1 (D73): `pwr cycle` on the console, then the WCH ISP protocol (as ch32-rs/wchisp f51b1ce) on PA9/PA10 at 115200. Works on a blank and on a programmed chip |

Test suites:
- `streamtest/` — E28 transfer suite (pytest, on the board): RP counter → CH32 DVP → USB2 HS → PC, every sample
  checked; `RP417_BOARD_LOCK=… python3 -m pytest fw/tools/streamtest -v --with-ab`. See `streamtest/README.md`.

Typical CH32 update: `cd fw/ch32 && make build && ../tools/wchuart.py flash rp417_ch32.bin` (~12 s for 5 KB).
Needs `pyserial`. wchuart refuses to touch read- or write-protected chips.
