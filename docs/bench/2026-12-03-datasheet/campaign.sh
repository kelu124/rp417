#!/bin/bash
# Datasheet measurement campaign, board #1 (rev A, Y2 = 12 MHz), main firmware fw/ch32 + fw/rp as on the board.
# Run from the repo root with the board connected (RP on J3; J1 may stay on the hub). One board process at a time:
#   RP417_BOARD_LOCK=/path/board.lock docs/bench/2026-12-03-datasheet/campaign.sh
# Every step reruns an experiment script that is already in the repo, on today's firmware, and keeps its raw output
# here; analyze.py turns these files into datasheet/values.tex and datasheet/figures/. SD writes stay inside the
# LBA 0x400-0x7ff window (saved and restored by the CH32; the card's FAT32 starts at 0x800).
set -u
D=docs/bench/2026-12-03-datasheet
B=fw/tools/bringup
L=${RP417_BOARD_LOCK:-/tmp/rp417-board.lock}
run() { local out=$1; shift; echo "== $out: $*"; { echo "# $(date -Is) $*"; flock "$L" timeout 900 "$@" 2>&1; } > "$D/$out"; tail -2 "$D/$out"; }
export PYTHONUNBUFFERED=1
# T1 identification: RP status, rails, selftest; CH32 firmware build and clocks
run t1_ident.txt python3 -I fw/tools/rp417con.py status vmon "ch ver" "ch clk" "ch rcc" "ch sd"
run t1_selftest.txt python3 -I fw/tools/rp417con.py selftest
# T2 clocks: HSE / Si5351 / RP crystal triangle, die temperature, VREFINT (E4)
run t2_clocks.txt python3 -I $B/clocks_ts.py
# T3 cores: V5F start and benchmarks against the V3F (E13); needs a fresh CH32 reset
run t3_pwrcycle.txt python3 -I fw/tools/rp417con.py "pwr cycle 300"
run t3_v5f.txt python3 -I $B/v5fbench.py
# T4 HSADC (E10) at PLL_CLK/(div+1) = 48/64/96 MHz (in spec) and 128 MHz (out of spec), ADC1 at 5 MS/s on DC (E11),
#    dual interleaved (E12). (adcspeed.py, E10, assumes the old 48 MHz HCLK / 192 MHz PLL and is not rerun.)
run t4_hsadc.txt python3 -I fw/tools/rp417con.py "ch hsrun 0 7 1000" "ch hsrun 0 5 1000" "ch hsrun 0 3 1000" "ch hsrun 0 2 1000"
run t4_adc5m.txt python3 -I $B/adc5m.py
run t4_adcdual.txt python3 -I $B/adcdual.py
# T5 DVP capture of the RP counter, 1-75 MS/s, three chunk sizes (E1)
run t5_dvp.txt python3 -I $B/dvpcap.py
# T6 microSD: read bench + 100 MB verified write streams at 24 and 48 MHz (E5), window 0x400 only
run t6_sd.txt python3 -I $B/sdstream.py
# T7 USB2 HS stream: copy of the E28 suite run of 2026-12-03 (fw/tests/2026-12-03-6-streamsuite, 37/37)
cp fw/tests/2026-12-03-6-streamsuite/results/results.json $D/t7_stream_results.json
echo "campaign done $(date -Is)"
