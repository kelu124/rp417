#!/usr/bin/env python3
"""rp417 datasheet campaign 2026-12-03 (D110): raw bench files -> datasheet/values.tex, datasheet/figures/*.pdf, report.txt.
Usage: analyze.py <bench dir> <datasheet dir>   (called by `make -C datasheet`). Every \\v... macro used for a measured
value in datasheet/rp417-datasheet.tex is written here; a missing measurement stops the script (no silent default)."""
import json, os, re, statistics, sys
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

BENCH, OUT = sys.argv[1], sys.argv[2]
ACC, ACC2, WARN, GREY = "#2E6B3A", "#8FBF99", "#B03A2E", "#9AA7B5"
plt.rcParams.update({"font.size": 8, "font.family": "sans-serif", "axes.spines.top": False, "axes.spines.right": False,
                     "axes.grid": True, "grid.color": "#E3E7EB", "grid.linewidth": 0.6, "axes.axisbelow": True})
V, REPORT = {}, []


def rd(name):
    return open(os.path.join(BENCH, name), encoding="utf-8", errors="replace").read()


def grab(pat, text, what, cast=float, allm=False):
    m = re.findall(pat, text) if allm else re.search(pat, text)
    if not m: sys.exit(f"analyze.py: {what} not found (pattern {pat!r})")
    return [cast(x) for x in m] if allm else cast(m.group(1))


def put(name, value, note=""):
    V[name] = str(value)
    REPORT.append(f"{name:16s} {value!s:>14s}  {note}")


def fig(name, w=3.3, h=2.1):
    f, ax = plt.subplots(figsize=(w, h))
    return f, ax


def save(f, name):
    f.tight_layout(pad=0.3)
    f.savefig(os.path.join(OUT, "figures", name + ".pdf"))
    plt.close(f)


os.makedirs(os.path.join(OUT, "figures"), exist_ok=True)

# ---------------------------------------------------------------- T1 identification
t = rd("t1_ident.txt")
put("vcampdate", grab(r"^# (\d{4}-\d\d-\d\d)T", t, "date", str), "campaign date")
put("vrpid", grab(r"SN ([0-9A-F]{16})", t, "RP chip id", str), "RP2354B unique ID (USB serial)")
ver = grab(r"(rp417-ch32 [^\n]*?) hse", t, "ch ver", str)
put("vchver", re.sub(r"\s+", " ", ver), "CH32 main firmware banner")
x = grab(r"VSYS ([\d.]+) V  \+3V3", t, "vmon VSYS"); put("vvsys", f"{x:.2f}", "VSYS (vmon)")
put("vsysclk", int(grab(r"sysclk (\d+)", t, "sysclk") / 1e6), "V3F clock (ch clk)")
t = rd("t1_selftest.txt")
npass, nfail = len(re.findall(r"\bPASS\b", t)), len(re.findall(r"\bFAIL\b", t))
put("vselftest", f"{npass}/{npass + nfail}", "selftest checks passed")
x = grab(r"rail < 0.3 V\s+PASS\s+([\d.]+) V", t, "rail off"); put("vrailoff", f"{x:.2f}", "+3V3_CH off")
x = grab(r"rail > 3.0 V\s+PASS\s+([\d.]+) V", t, "rail on"); put("vrailon", f"{x:.2f}", "+3V3_CH on (selftest, right after switch-on)")

# ---------------------------------------------------------------- T2 clocks, temperature
t = rd("t2_clocks.txt")
hse = grab(r"1 s gates: \[([\d, ]+)\]", t, "HSE counts", str)
hse = statistics.mean(int(x) for x in hse.split(","))
put("vhsehz", f"{hse:,.0f}".replace(",", "\\,"), "HSE on MCO, mean of 3 x 1 s")
a = grab(r"HSE vs RP XOSC ([-+\d.]+) ppm", t, "HSE ppm")
b = grab(r"RP XOSC vs HSE ([-+\d.]+) ppm", t, "RP ppm")
c = grab(r"Si5351 vs RP XOSC ([-+\d.]+) ppm", t, "Si ppm")
c2 = grab(r"Si5351 vs HSE ([-+\d.]+) ppm", t, "Si vs HSE ppm")
put("vhseppm", f"{a:+.1f}", "HSE vs RP XOSC"); put("vrpppm", f"{b:+.1f}", "RP XOSC vs HSE")
put("vsippm", f"{c:+.1f}", "Si5351 vs RP XOSC"); put("vclosure", f"{a + b:+.2f}", "triangle closure a+b")
temps = grab(r"T = ([\d.]+) C", t, "die T", allm=True)
put("vtdie", f"{statistics.mean(temps):.1f}", f"die temperature, {len(temps)} readings")
x = statistics.mean(grab(r"vrefint ([\d.]+) mV \(", t, "vrefint", allm=True)); put("vvrefint", f"{x:.0f}", "VREFINT")
x = statistics.mean(grab(r"AVDD from vrefint (\d+) mV", t, "avdd", allm=True)); put("vavdd", f"{x:.0f}", "VDD33A from VREFINT")
f, ax = fig("clocks")
lab = ["HSE (Y2)\nvs RP (Y3)", "RP (Y3)\nvs HSE (Y2)", "Si5351 (Y1)\nvs HSE (Y2)", "Si5351 (Y1)\nvs RP (Y3)"]
vals = [a, b, c2, c]
ax.bar(lab, vals, color=[ACC, ACC2, ACC, ACC2], width=0.6)
for i, v in enumerate(vals): ax.text(i, v + (1.5 if v >= 0 else -4), f"{v:+.1f}", ha="center", fontsize=7)
ax.axhline(0, color="black", lw=0.6); ax.set_ylabel("frequency error (ppm)"); ax.tick_params(axis="x", labelsize=6.5)
save(f, "clocks")

# ---------------------------------------------------------------- T3 V5F
t = rd("t3_v5f.txt")
x = grab(r"in 100001 us -> (\d+) Hz", t, "v5f clock"); put("vvfivemhz", f"{x / 1e6:.0f}", "V5F mcycle over 100 ms")
part2 = t.split("== 2. V5F")[1].split("== 3.")[0]
def bench(n):
    m = re.search(rf"bench {n} n \d+: v3f (\d+) us result (\w+) \| v5f (\d+) us .*result (\w+) match", part2)
    if not m: sys.exit(f"analyze.py: v5f bench {n} not found / not matching")
    return int(m[1]), int(m[3])
fl3, fl5 = bench(1); r3, r5 = bench(4)
put("vvfivefl", f"{fl3 / fl5:.0f}", f"ALU flash: V3F {fl3} us / V5F {fl5} us")
put("vvfiveram", f"{r3 / r5:.1f}", f"ALU RAM: V3F {r3} us / V5F {r5} us")
put("vvthreeflx", f"{fl3 / r3:.1f}", "V3F flash vs RAM (enhanced read mode on)")

# ---------------------------------------------------------------- T4 ADCs
t = rd("t4_adc5m.txt")
rates = {(m[0], float(m[1])): int(m[2]) for m in re.findall(r"(\S+)\s+f_ADC\s+[\d.]+ MHz smp\s+([\d.]+) cyc:\s+(\d+) S/s", t)}
if not rates: sys.exit("analyze.py: adc5m rates not found")
put("vadconemax", f"{max(rates.values()) / 1e6:.2f}", "ADC1 best rate (SysTick)")
put("vadconefive", f"{rates[('USBHS/6', 3.5)] / 1e6:.3f}", "ADC1 at 80 MHz, 3.5 cycles")
put("vadconeslow", f"{rates[('HCLK/2', 1.5)] / 1e6:.2f}", "ADC1 at HCLK/2 = 48 MHz, 1.5 cycles")
m = re.search(r"DAC buffer on\s+code 2048: ref 239.5 mean\s+[\d.]+ \( \+0.0\) sd ([\d.]+).*?5M buf on mean\s+[\d.]+ \(\s*([-+\d.]+)\) sd ([\d.]+)", t)
if not m: sys.exit("analyze.py: adc5m DC line not found")
put("vadconeref", m[1], "ADC1 sd at 239.5 cycles (slow reference), code 2048")
put("vadconesd", m[3], "ADC1 sd at 5 MS/s, ADC buffer on, code 2048")
put("vadconeofs", m[2], "ADC1 offset at 5 MS/s vs slow reference")
t = rd("t4_adcdual.txt")
dual = grab(r"square wave\s+(\d+) S/s", t, "dual rates", int, allm=True)
put("vadcdualmax", f"{max(dual) / 1e6:.2f}", "ADC1+ADC2 interleaved (square-wave count)")
x = grab(r"code 2048 .*?11.4M: .*?merged sd ([\d.]+)", t, "dual sd"); put("vadcdualsd", f"{x:.1f}", "dual merged sd, code 2048")
x = grab(r"buffers on : \d+ rising edges, (\d+) with a reversal", t, "reversal", int); put("vadcdualrev", x, "sample-order reversals")
t = rd("t4_hsadc.txt")
hs = [(int(d), int(mhz), int(r), int(lo), int(hi)) for d, mhz, r, lo, hi in
      re.findall(r"hsrun ch 0 div (\d+) \((\d+) MHz\) n \d+: [\d.]+ us -> (\d+) S/s; min (\d+) max (\d+)", t)]
if not hs: sys.exit("analyze.py: hsrun lines not found")
spec = [h for h in hs if h[1] <= 100]
put("vhsadcmax", f"{max(h[2] for h in spec) / 1e6:.1f}", "HSADC best in-spec rate (clock <= 100 MHz)")
put("vhsadcclk", f"{max(spec, key=lambda h: h[2])[1]}", "HSADC clock for it")
f, ax = fig("adc_rates")
names = ["ADC1\nHCLK/2", "ADC1\n80 MHz", "ADC1+ADC2\ninterleaved", f"HSADC\n{max(spec, key=lambda h: h[2])[1]} MHz"]
vals = [rates[("HCLK/2", 1.5)] / 1e6, max(rates.values()) / 1e6, max(dual) / 1e6, max(h[2] for h in spec) / 1e6]
ax.bar(names, vals, color=[ACC2, ACC, ACC, ACC], width=0.6)
for i, v in enumerate(vals): ax.text(i, v + 0.3, f"{v:.2f}", ha="center", fontsize=7)
ax.set_ylabel("sample rate (MS/s)"); ax.tick_params(axis="x", labelsize=6.5)
save(f, "adc_rates")

# ---------------------------------------------------------------- T5 DVP capture (E1)
t = rd("t5_dvp.txt")
runs = re.findall(r"cnt run ([\d.]+)\s+(dvpcap (ok|TIMEOUT)[^\n]*)", t)
if not runs: sys.exit("analyze.py: dvpcap runs not found")
good = [float(p) for p, line, st in runs if st == "ok" and re.search(r"steps!=1: 0\b", line)]
put("vdvpruns", len(runs), "dvpcap runs"); put("vdvpfail", len(runs) - len(good), "runs not ok or with steps != 1")
put("vdvpcapmax", f"{max(good) / 1e6:.0f}", "highest PCLK with a bit-exact capture")

# ---------------------------------------------------------------- T6 microSD
t = rd("t6_sd.txt")
secs = re.split(r"## ", t)
def sd(sec):
    rdk = [int(x) for x in re.findall(r"sd read \d+ blocks .*? = (\d+) KiB/s", sec)]
    st = re.findall(r"sdstream (\d+) blocks \((\d+) MB\) chunk (\d+) .*?= (\d+) KB/s; write us min (\d+) avg (\d+) max (\d+); "
                    r"verify words wrong (\d+).*?restore ok \((\d+) chunks differ\)", sec)
    if not rdk or not st: sys.exit("analyze.py: sd section incomplete")
    st = [tuple(int(x) for x in s) for s in st]
    return rdk, st
lo = sd([s for s in secs if s.startswith("24 MHz")][0]); hi = sd([s for s in secs if s.startswith("48 MHz")][0])
for s in lo[1] + hi[1]:
    if s[7] or s[8]: sys.exit("analyze.py: SD verify/restore errors")
best = lambda st: max(st, key=lambda s: s[2])        # largest chunk
wr = lambda s: s[2] * 512 / s[5]                      # bytes / avg write time = MB/s (1e6)
put("vsdrd", f"{max(lo[0]) * 1024 / 1e6:.1f}", "SD read 24 MHz, best chunk")
put("vsdrdhs", f"{max(hi[0]) * 1024 / 1e6:.1f}", "SD read 48 MHz, best chunk")
put("vsdmb", lo[1][0][1], "MB per stream")
put("vsdwr", f"{wr(best(lo[1])):.1f}", "write rate 24 MHz (chunk bytes / avg write time)")
put("vsdwrhs", f"{wr(best(hi[1])):.1f}", "write rate 48 MHz")
put("vsdcyc", f"{best(hi[1])[3] / 1000:.1f}", "48 MHz stream incl. verify reads (sdstream KB/s)")
put("vsdlat", f"{max(s[6] for s in lo[1] + hi[1]) / 1000:.0f}", "worst single write (ms)")
f, ax = fig("sd")
x = range(2); w = 0.35
ax.bar([i - w / 2 for i in x], [max(lo[0]) * 1.024e-3, max(hi[0]) * 1.024e-3], w, color=ACC2, label="read")
ax.bar([i + w / 2 for i in x], [wr(best(lo[1])), wr(best(hi[1]))], w, color=ACC, label="write (verified stream)")
ax.set_xticks(list(x)); ax.set_xticklabels(["24 MHz default", "48 MHz high speed"]); ax.set_ylabel("MB/s"); ax.legend(frameon=False)
save(f, "sd")

# ---------------------------------------------------------------- T7 USB2 HS stream suite (E28)
d = json.load(open(os.path.join(BENCH, "t7_stream_results.json")))
T = d["tests"]
oc = [v.get("outcome") for v in T.values()]
put("vsuitepass", f"{oc.count('passed')}/{len(oc)}", f"E28 suite {d['meta']['date']} git {d['meta']['git']}")
put("vgit", d["meta"]["git"].replace("+dirty", ""), "git of the suite run")
gen = {v["burst"]: v["rate"] for k, v in T.items() if "test_usb_ceiling_gen[" in k}
put("vgenmin", f"{min(gen.values()):.1f}", "gen, 2 KB bursts"); put("vgenmax", f"{max(gen.values()):.1f}", "gen, best burst")
put("vgenlong", f"{T[[k for k in T if 'test_usb_gen_long' in k][0]]['rate']:.1f}", "512 MiB in 32 KB bursts")
mx = T[[k for k in T if "test_dvp_max_rate" in k][0]]
put("vdvpmaxms", f"{mx['max_clean_pclk'] / 1e6:.2f}", "max clean PCLK (MS/s)")
end = T[[k for k in T if "test_dvp_endurance" in k][0]]
put("vendsec", f"{end['samples'] / end['pclk']:.0f}", "endurance seconds")
put("vendsamples", f"{end['samples'] / 1e6:.0f}", "endurance samples (M)")
put("vendrate", f"{end['rate']:.1f}", "endurance MB/s")
dvp = [v for k, v in T.items() if "dvp" in k and "samples" in v]
put("vdvptotal", f"{sum(v['samples'] for v in dvp) / 1e6:,.0f}".replace(",", "\\,"), "samples checked in DVP tests (M)")
put("vdvpbad", sum(v["bad"] + v["high"] for v in dvp), "wrong samples in DVP tests (excl. the A/B misaligned build)")
ab = T[[k for k in T if "test_alignment_ab" in k][0]]
put("vabbad", ab["bad"], "A/B misaligned: bad steps"); put("vabpasses", ab["ring_passes"], "A/B ring passes")
ppm = [abs(v["ppm"]) for k, v in T.items() if "test_rp_counter_pclk" in k]
put("vpclkppm", f"{max(ppm):.1f}", "RP counter PCLK, worst |ppm| set vs counted")
f, ax = fig("stream_rate", 3.3, 2.2)
pts = sorted((v["pclk"] / 1e6, v["rate"]) for k, v in T.items() if "test_dvp_stream_rate[" in k)
pts += [(r["pclk"] / 1e6, r["rate"]) for r in mx["runs"] if r["ok"]]
pts.sort()
ax.plot([0, 23], [0, 46], color=GREY, lw=0.8, ls="--", label="2 bytes × PCLK")
ax.plot([p[0] for p in pts], [p[1] for p in pts], "o", color=ACC, ms=3.5, label="complete, 0 wrong samples")
bad = [r for r in mx["runs"] if not r["ok"]]
ov = T[[k for k in T if "test_overrun_is_reported" in k][0]]
ax.plot([r["pclk"] / 1e6 for r in bad] + [ov["pclk"] / 1e6], [2 * r["pclk"] / 1e6 for r in bad] + [2 * ov["pclk"] / 1e6],
        "x", color=WARN, ms=5, label="OVERRUN reported, data clean")
ax.axhline(max(gen.values()), color=ACC2, lw=0.8)
ax.text(0.5, max(gen.values()) + 0.8, f"USB alone {max(gen.values()):.1f} MB/s", fontsize=6.5, color=ACC)
ax.set_xlabel("RP counter PCLK (MS/s)"); ax.set_ylabel("received (MB/s)"); ax.set_xlim(0, 24); ax.set_ylim(0, 50)
ax.legend(frameon=False, fontsize=6.5, loc="lower right")
save(f, "stream_rate")
f, ax = fig("usb_bursts")
bs = sorted(gen)
ax.plot([b / 1024 for b in bs], [gen[b] for b in bs], "o-", color=ACC, ms=3.5)
for b in bs: ax.text(b / 1024, gen[b] - 2.2, f"{gen[b]:.1f}", ha="center", fontsize=6.5)
ax.set_xscale("log", base=2); ax.set_xticks([b / 1024 for b in bs]); ax.set_xticklabels([f"{b / 1024:.0f}" for b in bs])
ax.set_xlabel("burst size (KB, one DMA set-up)"); ax.set_ylabel("MB/s"); ax.set_ylim(25, 47)
save(f, "usb_bursts")

# ---------------------------------------------------------------- outputs
put("vdsdate", V["vcampdate"], "datasheet date = campaign date")
with open(os.path.join(OUT, "values.tex"), "w") as fh:
    fh.write("% generated by docs/bench/2026-12-03-datasheet/analyze.py -- do not edit\n")
    for k, v in V.items():
        fh.write(f"\\newcommand{{\\{k}}}{{{v}}}\n")
with open(os.path.join(BENCH, "report.txt"), "w") as fh:
    fh.write("rp417 datasheet campaign: value, number, source (generated by analyze.py)\n" + "\n".join(REPORT) + "\n")
print(f"analyze.py: {len(V)} values -> {OUT}/values.tex, figures -> {OUT}/figures/")
