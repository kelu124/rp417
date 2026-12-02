#!/usr/bin/env python3
"""Stop hook (D88): every experiment has a page and a README link.

Checks, and blocks the stop once (loop guard: stop_hook_active) when one fails:
  1. every docs/experiments/<ID>.md (ID = B<n> or E<n>) has a bullet in README.md, in the exact format
       - [ID](docs/experiments/ID.md) — YYYY-MM-DD — topic — summary
     and a bullet in docs/experiments/index.md ( - [ID](ID.md) — date — topic — summary );
  2. every archived test session fw/tests/<YYYY-MM-DD-n-name>/ is referenced by at least one experiment page
     (a new bench session = a new or updated experiment page);
  3. every experiment ticked done in .claude/TODO.md (`- [x] E<n>`) has a page;
  4. (D93) every page references at least one fw/tests/<session>/ archive that holds the firmware: sources
     (ch32/*.c) and binaries (bin/rp417_ch32.bin, bin/rp417_rp.uf2), so each result can be rebuilt or reflashed.
Run by hand to see the report: python3 .claude/hooks/experiments-index.py --report
"""
import json, os, re, sys

ROOT = os.environ.get("CLAUDE_PROJECT_DIR") or os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
EXP = os.path.join(ROOT, "docs", "experiments")
BUL = r"^- \[{id}\]\({pre}{id}\.md\) — \d{{4}}-\d{{2}}-\d{{2}} — [^—\n]+? — .+$"


def read(p):
    try:
        return open(os.path.join(ROOT, p), encoding="utf-8").read()
    except OSError:
        return ""


def problems():
    out = []
    pages = sorted(f[:-3] for f in os.listdir(EXP) if re.fullmatch(r"[BE]\d+\.md", f)) if os.path.isdir(EXP) else []
    readme, index = read("README.md"), read("docs/experiments/index.md")
    for i in pages:
        if not re.search(BUL.format(id=i, pre=re.escape("docs/experiments/")), readme, re.M):
            out.append(f"README.md has no bullet `- [{i}](docs/experiments/{i}.md) — date — topic — summary`")
        if not re.search(BUL.format(id=i, pre=""), index, re.M):
            out.append(f"docs/experiments/index.md has no bullet `- [{i}]({i}.md) — date — topic — summary`")
    for m in re.finditer(r"^- \[([BE]\d+)\]\(docs/experiments/", readme, re.M):
        if m.group(1) not in pages:
            out.append(f"README.md links {m.group(1)} but docs/experiments/{m.group(1)}.md does not exist")
    text = "".join(read(f"docs/experiments/{i}.md") for i in pages)
    tests = os.path.join(ROOT, "fw", "tests")
    for d in sorted(os.listdir(tests)) if os.path.isdir(tests) else []:
        if re.match(r"\d{4}-\d{2}-\d{2}-", d) and os.path.isdir(os.path.join(tests, d)) and d not in text:
            out.append(f"test archive fw/tests/{d} is not referenced by any docs/experiments/<ID>.md page")
    for i in pages:
        refs = set(re.findall(r"fw/tests/(\d{4}-\d{2}-\d{2}-[0-9A-Za-z-]+)", read(f"docs/experiments/{i}.md")))
        ok = [r for r in refs if all(os.path.exists(os.path.join(tests, r, *f.split("/")))
                                     for f in ("bin/rp417_ch32.bin", "bin/rp417_rp.uf2", "ch32/Makefile"))]
        if not ok:
            out.append(f"docs/experiments/{i}.md references no fw/tests/<session> archive with firmware sources + "
                       "binaries (fw/tests/archive.sh)")
    for e in sorted(set(re.findall(r"^- \[x\] (E\d+)\b", read(".claude/TODO.md"), re.M))):
        if e not in pages:
            out.append(f".claude/TODO.md marks {e} done but docs/experiments/{e}.md does not exist")
    return out


def main():
    if "--report" in sys.argv:
        p = problems()
        print("\n".join(p) if p else "experiments index OK")
        return
    try:
        payload = json.load(sys.stdin)
    except Exception:
        payload = {}
    if payload.get("stop_hook_active"):
        return
    p = problems()
    if p:
        print(json.dumps({"decision": "block", "reason":
            "Experiment pages/links are out of step (D88): " + "; ".join(p[:10]) +
            ". Each experiment needs docs/experiments/<ID>.md (ID, date, status, decisions, fw/tests archive, scripts, "
            "summary, results, lesson) and a bullet `- [ID](docs/experiments/ID.md) — YYYY-MM-DD — topic — summary` in "
            "README.md (## Experiments) and in docs/experiments/index.md."}))


if __name__ == "__main__":
    main()
