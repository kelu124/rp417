"""pytest fixtures for the E28 transfer suite (RP counter -> CH32 DVP -> USB2 HS -> PC). See README.md.
The suite drives the real board: RP on J3, J1 on the PC/hub, RP `usbsel usb`. One board process at a time: set
RP417_BOARD_LOCK to a lock file and the session holds it (flock) from start to end."""
import datetime, fcntl, json, os, platform, subprocess, sys, time
import pytest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "bringup"))
import dvpusb as s          # noqa: E402  (library: Reader, check_parts, run_gen, run_dvp, open_rig)
import usb3test as u        # noqa: E402

ROOT = u.ROOT
RESULTS = {}                # nodeid -> dict(metrics..., outcome)


def pytest_addoption(parser):
    g = parser.getgroup("rp417 stream")
    g.addoption("--fw", default=s.BIN, help="CH32 stream firmware (fw/usbhs APP=stream)")
    g.addoption("--fw-ofs16", default=os.path.join(ROOT, "fw/usbhs/build/usbhs_stream_ofs16.bin"),
                help="misaligned-ring build for the alignment A/B test")
    g.addoption("--noflash", action="store_true", help="the stream firmware already runs: do not flash")
    g.addoption("--keep", action="store_true", help="leave the stream firmware on the CH32 at the end")
    g.addoption("--with-ab", action="store_true", help="also run the 32-byte alignment A/B test (two re-flashes)")
    g.addoption("--endurance", type=float, default=30.0, help="seconds of the endurance stream (default 30)")
    g.addoption("--rd", type=int, default=s.RD, help="bytes per host read (default 4 MiB, preallocated)")
    g.addoption("--results", default=os.path.join(ROOT, "fw/usbhs/build/streamtest"),
                help="directory for results.json and summary.md")


class Rig:
    """The board: dvpcap module `d` (RP console d.C, CH32 UART d.br), the USB device `dev`, the flash banner."""
    def __init__(self, cfg):
        self.cfg = cfg
        self.rd = cfg.getoption("--rd")
        self.d = self.dev = None
        self.banner = ""

    def open(self, binf=None, flash=True):
        self.close()
        self.d, self.dev, self.banner = s.open_rig(binf or self.cfg.getoption("--fw"), flash)
        if self.dev is None:
            pytest.exit("1a86:5537 did not enumerate (J1 cable? RP `usbsel usb`?)", 3)
        self.d.C("capsel rp")
        return self

    def close(self):
        if self.dev is not None:
            import usb.util
            usb.util.dispose_resources(self.dev)
        if self.d is not None:
            try: self.d.C("cnt stop"); self.d.C("hv z")
            except Exception: pass
            self.d.con.close(); self.d.br.close()
        self.d = self.dev = None

    def gen(self, ln, mib=64): return s.run_gen(self.dev, self.d, ln, mib, self.rd)

    def dvp(self, hz, secs=2.0, chunk=4096, burst=32768, keep_data=False):
        return s.run_dvp(self.dev, self.d, hz, secs, chunk, burst, self.rd, keep_data)


@pytest.fixture(scope="session")
def rig(request):
    cfg = request.config
    lock = os.environ.get("RP417_BOARD_LOCK")
    lf = None
    if lock:
        lf = open(lock, "a+"); fcntl.flock(lf, fcntl.LOCK_EX)
    r = Rig(cfg).open(flash=not cfg.getoption("--noflash"))
    yield r
    r.close()
    if not cfg.getoption("--keep"):
        u.restore()
    if lf: lf.close()


@pytest.fixture
def record(request):
    """record(**metrics): stored under the test id in results.json / summary.md."""
    def rec(**kw):
        RESULTS.setdefault(request.node.nodeid, {}).update(kw)
    return rec


def lossless_or_loud(r):
    """The suite's invariant: a run is complete and clean, or the CH32 reported OVERRUN and stopped; whatever reached
    the PC is clean in both cases (never silent corruption)."""
    assert r["bad"] == 0 and r["high"] == 0, f"corrupted data: {s.describe(r)}"
    dv = r["device"]
    assert dv is not None, "no UART report from the CH32"
    if dv["state"] == "OK":
        assert r["got"] == r["expect"] and r["err"] is None, f"device OK but host got {r['got']}/{r['expect']} ({r['err']})"
        assert dv["done"] == dv["sent"] == dv["n"]
    else:
        assert dv["state"] == "OVERRUN", f"device state {dv['state']}"
        cb = r["chunk"] * 2   # the burst in flight at the stop still completes: up to burst/cb chunks more than `sent`
        assert dv["sent"] * cb <= r["got"] <= (dv["sent"] + max(1, r["burst"] // cb)) * cb, \
            f"host got {r['got']} B, device sent {dv['sent']} chunks"
    return dv["state"] == "OK"


def summary_row(r):
    keep = ("hz", "pclk", "burst", "chunk", "rate", "samples", "bad", "high", "got", "expect", "err")
    m = {k: r[k] for k in keep if k in r}
    if r.get("device"): m["device"] = {k: r["device"][k] for k in ("state", "done", "sent", "maxbacklog", "slots") if k in r["device"]}
    return m


@pytest.hookimpl(hookwrapper=True)
def pytest_runtest_makereport(item, call):
    out = yield
    rep = out.get_result()
    if rep.when == "call" or (rep.when == "setup" and rep.outcome != "passed"):
        RESULTS.setdefault(item.nodeid, {})["outcome"] = rep.outcome


def pytest_sessionfinish(session, exitstatus):
    d = session.config.getoption("--results")
    os.makedirs(d, exist_ok=True)
    git = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()
    dirty = bool(subprocess.run(["git", "-C", ROOT, "status", "--porcelain"], capture_output=True, text=True).stdout.strip())
    meta = dict(date=datetime.datetime.now().isoformat(timespec="seconds"), git=git + ("+dirty" if dirty else ""),
                host=platform.node(), python=platform.python_version(), fw=session.config.getoption("--fw"),
                exitstatus=int(exitstatus))
    json.dump(dict(meta=meta, tests=RESULTS), open(os.path.join(d, "results.json"), "w"), indent=1, default=str)
    lines = [f"# E28 stream suite — {meta['date']} — git {meta['git']}", "",
             "| test | outcome | key numbers |", "|---|---|---|"]
    for k, v in RESULTS.items():
        nums = ", ".join(f"{a}={b}" for a, b in v.items() if a not in ("outcome", "runs", "detail"))
        lines.append(f"| `{k.split('::', 1)[-1]}` | {v.get('outcome', '?')} | {nums[:300]} |")
    open(os.path.join(d, "summary.md"), "w").write("\n".join(lines) + "\n")
