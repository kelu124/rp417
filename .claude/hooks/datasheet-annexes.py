#!/usr/bin/env python3
"""Stop hook (D111): the datasheet PDF follows its annex sources.

Annexes A/B/C of datasheet/rp417-datasheet.pdf are generated (D110) by datasheet/annexes.py from
  docs/experiments/index.md   (experiments)
  .claude/LESSONS.md          (lessons learned)
  docs/ch32h417-bugs.md       (CH32H417 bugs and pitfalls)
Blocks the stop once (loop guard: stop_hook_active) when:
  1. the annexes regenerated now differ from datasheet/annex_*.tex  -> sources changed, run `make -C datasheet`;
  2. a datasheet input (annex_*.tex, values.tex, the .tex, figures/*.pdf) is newer than the PDF, uncommitted while
     the PDF is not, or committed after the PDF's last commit       -> rebuild the PDF;
  3. the rebuilt PDF or its generated inputs are not committed        -> commit them (with commits.md row).
Run by hand to see the report: python3 .claude/hooks/datasheet-annexes.py --report
"""
import glob, json, os, subprocess, sys, tempfile

ROOT = os.environ.get("CLAUDE_PROJECT_DIR") or os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
DS = "datasheet"
PDF = f"{DS}/rp417-datasheet.pdf"
ANNEXES = ["annex_experiments.tex", "annex_lessons.tex", "annex_bugs.tex"]


def git(*a):
    r = subprocess.run(["git", "-C", ROOT, *a], capture_output=True, text=True, timeout=10)
    return r.stdout if r.returncode == 0 else ""


def inputs():
    figs = [os.path.relpath(p, ROOT) for p in glob.glob(os.path.join(ROOT, DS, "figures", "*.pdf"))]
    return [f"{DS}/{a}" for a in ANNEXES] + [f"{DS}/values.tex", f"{DS}/rp417-datasheet.tex"] + sorted(figs)


def problems():
    out = []
    # 1. annexes in step with their markdown sources
    with tempfile.TemporaryDirectory() as tmp:
        r = subprocess.run([sys.executable, os.path.join(ROOT, DS, "annexes.py"), ROOT, tmp],
                           capture_output=True, text=True, timeout=30)
        if r.returncode != 0:
            return [f"datasheet/annexes.py failed: {(r.stderr or r.stdout).strip()[-300:]}"]
        stale = []
        for a in ANNEXES:
            try:
                cur = open(os.path.join(ROOT, DS, a), encoding="utf-8").read()
            except OSError:
                cur = None
            if open(os.path.join(tmp, a), encoding="utf-8").read() != cur:
                stale.append(a)
    if stale:
        out.append("annex sources changed (" + ", ".join(stale) + " out of date): run `make -C datasheet`")
        return out
    # 2. PDF built from the current inputs
    ins = inputs()
    try:
        pdf_t = os.path.getmtime(os.path.join(ROOT, PDF))
    except OSError:
        return [f"{PDF} missing: run `make -C datasheet`"]
    newer = [p for p in ins if os.path.exists(os.path.join(ROOT, p)) and os.path.getmtime(os.path.join(ROOT, p)) > pdf_t + 1]
    pdf_dirty = bool(git("status", "--porcelain", "--", PDF).strip())
    dirty_in = [l[3:] for l in git("status", "--porcelain", "--", *ins).splitlines()]
    last_pdf = git("log", "-1", "--format=%H", "--", PDF).strip()
    later = git("log", "--format=%h %s", f"{last_pdf}..HEAD", "--", *ins).splitlines() if last_pdf else []
    if newer:
        out.append("datasheet inputs newer than the PDF (" + ", ".join(newer[:6]) + "): run `make -C datasheet`")
    elif (dirty_in and not pdf_dirty) or later:
        what = [f"uncommitted {p}" for p in dirty_in[:6]] + [f"commit {c}" for c in later[:4]]
        out.append("datasheet inputs changed after the PDF (" + "; ".join(what) + "): run `make -C datasheet`")
    # 3. rebuilt outputs committed
    elif pdf_dirty or dirty_in:
        out.append("rebuilt datasheet not committed (" + ", ".join(([PDF] if pdf_dirty else []) + dirty_in[:6])
                   + "): commit the PDF with its generated annex/values files and a .claude/commits.md row")
    return out


def main():
    if "--report" in sys.argv:
        p = problems()
        print("\n".join(p) if p else "datasheet up to date")
        return
    try:
        payload = json.load(sys.stdin)
    except Exception:
        payload = {}
    if payload.get("stop_hook_active"):
        return   # already blocked once in this stop sequence: never loop
    p = problems()
    if p:
        print(json.dumps({"decision": "block", "reason": "Datasheet (D110/D111): " + " | ".join(p)
                          + ". Annexes come from docs/experiments/index.md, .claude/LESSONS.md and docs/ch32h417-bugs.md."}))


if __name__ == "__main__":
    main()
