"""E28 transfer suite: RP2350 PIO counter -> CH32H417 DVP (10-bit) -> CH32 USBHS EP1 IN (burst) -> PC.
Every sample is checked (+1 mod 1024, nothing above bit 9). Run from the repo root:
    RP417_BOARD_LOCK=/path/board.lock python3 -m pytest fw/tools/streamtest -v [--with-ab] [--noflash] [--keep]
Thresholds come from E28 (board #1, bench PC behind a USB3 hub); the numbers are recorded in results.json either way."""
import re, time
import pytest
from conftest import lossless_or_loud, summary_row, s, u

MB = 1e6


# ---------------------------------------------------------------- link and firmware
def test_enumerates_high_speed(rig, record):
    node, speed, ver = u.sysfs_speed()
    eps = [e.bEndpointAddress for e in rig.dev.get_active_configuration()[(0, 0)]]
    record(node=node, speed=speed, bcdUSB=ver, endpoints=[hex(e) for e in eps])
    assert speed == "480" and ver.strip() == "2.00"
    assert 0x01 in eps and 0x81 in eps


def test_firmware_banner(rig, record, request):
    if request.config.getoption("--noflash"):
        pytest.skip("not flashed in this session (--noflash)")
    record(banner=rig.banner.splitlines())
    assert "E28 DVP->USBHS stream" in rig.banner
    assert re.search(r"USBHS_PLL LOCKED .*PLLCFGR2 0008072b", rig.banner), "USBHS PLL not set as D105"


def test_rp_firmware_status(rig, record):
    st = rig.d.C("status")
    record(status=st.splitlines()[1:4])
    assert "usb_sel usb" in st and "cap_sel rp" in st


@pytest.mark.parametrize("hz", [1e6, 10e6, 20.5e6])
def test_rp_counter_pclk(rig, record, hz):
    """The RP PIO counter's PCLK, as set (fractional divider) and as counted on GPIO30 by the RP itself."""
    set_ = float(re.search(r"cnt pclk ([\d.]+)", rig.d.C(f"cnt run {hz}"))[1])
    meas = float(re.search(r"GPIO30: (\d+) Hz", rig.d.q(rig.d.con, "freq 30 100", 3))[1])
    rig.d.C("cnt stop")
    record(requested=hz, set=set_, measured=meas, ppm=(meas / set_ - 1) * 1e6)
    assert abs(set_ / hz - 1) < 0.002
    assert abs(meas / set_ - 1) < 0.0005


# ---------------------------------------------------------------- USB alone (CH32 RAM -> PC)
GEN_MIN = {2048: 26, 8192: 32, 16384: 35, 32768: 36, 63488: 36}   # MB/s, ~85 % of E28 with 4 MiB preallocated reads


@pytest.mark.parametrize("burst", sorted(GEN_MIN))
def test_usb_ceiling_gen(rig, record, burst):
    g = rig.gen(burst, 64)
    record(**summary_row(g))
    assert g["err"] is None and g["got"] == g["expect"]
    assert g["bad"] == 0 and g["high"] == 0, s.describe(g)
    assert g["device"] and g["device"]["sent"] == g["n"]
    assert g["rate"] >= GEN_MIN[burst], f"{g['rate']:.2f} MB/s < {GEN_MIN[burst]}"


def test_usb_gen_long(rig, record):
    """512 MiB from RAM in 32 KB bursts: sustained rate, no error over ~13 s."""
    g = rig.gen(32768, 512)
    record(**summary_row(g))
    assert g["err"] is None and g["got"] == g["expect"] and g["bad"] == 0
    assert g["rate"] >= 36


# ---------------------------------------------------------------- DVP -> USB, every sample checked
@pytest.mark.parametrize("hz", [1e6, 5e6, 10e6, 15e6, 18.75e6, 20e6, 20.5e6])
def test_dvp_stream_rate(rig, record, hz):
    """Default set-up (4096-sample chunks, 32 KB bursts, 256 KB ring): complete and clean up to 20.5 MS/s."""
    r = rig.dvp(hz, max(2.0, 12e6 / (2 * hz)))   # >= 3 host reads of 4 MiB for the rate
    record(**summary_row(r))
    assert lossless_or_loud(r), f"OVERRUN at {r['pclk'] / 1e6:.2f} MS/s"
    assert abs(r["rate"] / (2 * r["pclk"] / MB) - 1) < 0.015, f"rate {r['rate']:.2f} MB/s vs PCLK {r['pclk']:.0f}"


def test_dvp_max_rate(rig, record):
    """Raise PCLK by 0.25 MHz from 19.5 MHz until the first run that is not complete; the last clean one is the max."""
    best, runs = 0.0, []
    for hz in [19.5e6 + 0.25e6 * i for i in range(11)]:
        r = rig.dvp(hz, 2.0)
        ok = lossless_or_loud(r)
        runs.append(dict(pclk=r["pclk"], ok=ok, rate=round(r["rate"], 2),
                         backlog=r["device"]["maxbacklog"] if r["device"] else None))
        if not ok: break
        best = r["pclk"]
    record(max_clean_pclk=best, max_clean_MBps=round(2 * best / MB, 2), runs=runs)
    assert best >= 20e6, f"max clean {best / 1e6:.2f} MS/s"


@pytest.mark.parametrize("chunk", [256, 512, 1024, 2048, 4096])
def test_dvp_chunk_sizes(rig, record, chunk):
    """10 MS/s with each DMA row size: never silent corruption; record which sizes keep up."""
    r = rig.dvp(10e6, 1.0, chunk=chunk)
    ok = lossless_or_loud(r)
    record(complete=ok, **summary_row(r))
    if chunk >= 1024:
        assert ok, "chunks >= 1024 samples must keep up with 10 MS/s"


@pytest.mark.parametrize("burst", [8192, 16384, 32768, 65024])
def test_dvp_burst_sizes(rig, record, burst):
    """18.75 MS/s with each USB burst cap: never silent corruption; 32 KB (the default) must be complete."""
    r = rig.dvp(18.75e6, 2.0, burst=burst)
    ok = lossless_or_loud(r)
    record(complete=ok, **summary_row(r))
    if burst == 32768:
        assert ok


def test_overrun_is_reported(rig, record):
    """Above the link's rate the CH32 must stop and say OVERRUN, and what arrived must still be clean."""
    r = rig.dvp(23e6, 2.0)
    record(**summary_row(r))
    assert not lossless_or_loud(r), "23 MS/s unexpectedly complete: raise this test's rate"
    assert r["device"]["state"] == "OVERRUN" and r["got"] < r["expect"]


def test_restart_after_overrun_and_repeat(rig, record):
    """Re-arming works: after an overrun, 5 short streams and a RAM burst run in a row, all clean."""
    lossless_or_loud(rig.dvp(23e6, 0.5))
    runs = []
    for i in range(5):
        r = rig.dvp(10e6, 0.5)
        runs.append(dict(i=i, ok=lossless_or_loud(r), samples=r["samples"]))
        assert runs[-1]["ok"]
    g = rig.gen(32768, 8)
    record(runs=runs, gen_rate=round(g["rate"], 2))
    assert g["bad"] == 0 and g["got"] == g["expect"]


def test_dvp_endurance(rig, record, request):
    """20 MS/s (40 MB/s) for --endurance seconds (default 30 s = 600 M samples, 1.2 GB), every sample checked.
    Needs the 384 KB ring: with 256 KB, 20 MS/s overran after ~20 s (19.5 MS/s held 30 s)."""
    secs = request.config.getoption("--endurance")
    r = rig.dvp(20e6, secs)
    record(**summary_row(r))
    assert lossless_or_loud(r)


# ---------------------------------------------------------------- command handling
@pytest.mark.parametrize("c,args,expect", [
    ("Z", (), "err cmd"),
    ("D", (100, 4, 32768), "err chunk"),      # chunk < 256
    ("D", (3000, 4, 32768), "err chunk"),     # not a power of 2 of the ring
    ("G", (1000, 4), "err gen len"),          # not a multiple of 2048
])
def test_bad_commands_rejected(rig, record, c, args, expect):
    rig.d.br.reset_input_buffer()
    rid = s.cmd(rig.dev, c, *args)
    line = s.reply(rig.d, 2, rid, "err")
    record(reply=line.splitlines()[-1:] if line else [])
    assert expect in line
    g = rig.gen(2048, 1)                      # still alive and in step afterwards
    assert g["bad"] == 0 and g["got"] == g["expect"]


# ---------------------------------------------------------------- A/B: the 32-byte DMA alignment rule (D107)
def test_alignment_ab(rig, record, request):
    """usbhs_stream_ofs16.bin puts the ring 16 bytes off a 32-byte boundary: the last 16 bytes of the ring (8 samples)
    are never written by the DVP, so every ring pass shows exactly 9 bad steps at the last 9 indices mod the ring.
    Proves both the D107 rule and that the checker catches real corruption. Re-flashes the default build after."""
    if not request.config.getoption("--with-ab"):
        pytest.skip("needs --with-ab (two re-flashes)")
    rig.open(request.config.getoption("--fw-ofs16"))
    try:
        r = rig.dvp(5e6, 1.0)
    finally:
        rig.open(request.config.getoption("--fw"))
    ring = r["device"]["slots"] * r["chunk"]   # samples in the ring (384 KB default: 196608)
    passes = r["samples"] // ring
    pos = sorted({i % ring for i in r["bad_idx"]})
    record(samples=r["samples"], bad=r["bad"], ring_passes=passes, bad_positions_mod_ring=pos)
    assert r["got"] == r["expect"] and r["device"]["state"] == "OK"
    assert abs(r["bad"] - 9 * passes) <= 9, f"{r['bad']} bad steps for {passes} ring passes"
    assert pos and all(ring - 9 <= p < ring for p in pos)
    ok = rig.dvp(5e6, 1.0)                   # default build again: clean
    assert lossless_or_loud(ok)
