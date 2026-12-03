# Datasheet campaign 2026-12-03 (D110)

Raw data behind every measured (ᴹ) value of the rp417 datasheet (`datasheet/rp417-datasheet.pdf`). Same method as
kelu124/minus: a campaign script reruns the experiment scripts already in the repo and stores their raw output here;
`analyze.py` parses it into `datasheet/values.tex` (one `\newcommand` per number), `datasheet/figures/*.pdf` and
`report.txt` (every value with its source). Nothing measured is typed by hand in the `.tex`.

Board #1 (RP chip ID 12A716003B085081), rev A with 12 MHz Y1/Y2, CH32 main firmware `fw/ch32` (PLL ×32, V3F 96 MHz,
V5F 384 MHz), RP firmware `fw/rp`, RP on J3 behind a USB3 hub, room temperature.

| File | Step | Script (rerun) | Experiment |
|---|---|---|---|
| `t1_ident.txt` | RP status, rails, CH32 build and clocks | `fw/tools/rp417con.py` | B1 |
| `t1_selftest.txt` | 11-check selftest | `rp417con.py selftest` | B1 |
| `t2_clocks.txt` | crystal triangle, die temperature, VREFINT | `fw/tools/bringup/clocks_ts.py` | E4 |
| `t3_pwrcycle.txt`, `t3_v5f.txt` | V5F start, V3F/V5F benchmarks | `v5fbench.py` | E13/E14 |
| `t4_adc5m.txt` | ADC1 rates, DC accuracy/noise at 5 MS/s | `adc5m.py` | E11 |
| `t4_adcdual.txt` | ADC1+ADC2 interleaved | `adcdual.py` | E12 |
| `t4_hsadc.txt` | HSADC rate at 48/64/96/128 MHz | `rp417con.py "ch hsrun …"` | E10 |
| `t5_dvp.txt` | DVP capture of the RP counter, 1–75 MS/s × 3 chunk sizes | `dvpcap.py` | E1 |
| `t6_sd.txt` | SD read bench + 100 MB verified write streams at 24/48 MHz (LBA 0x400 window, restored) | `sdstream.py` | E5 |
| `t7_stream_results.json` | USB2 HS stream suite, 37 tests (copy) | `fw/tools/streamtest` | E28 |

```
RP417_BOARD_LOCK=/path/board.lock docs/bench/2026-12-03-datasheet/campaign.sh   # ~5 min, board connected
make -C datasheet                                                                # analyze.py + pdflatex
```

`fw/tools/bringup/adcspeed.py` (E10) was dropped from the campaign: it assumes the E10 clocks (HCLK 48 MHz, PLL_CLK
192 MHz) and no longer finds its test edge with today's ×32 build; the HSADC step calls `hsrun` directly instead.
