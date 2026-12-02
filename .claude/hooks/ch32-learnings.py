#!/usr/bin/env python3
"""Stop hook (D80): keep fw/LEARNINGS.md in step with CH32 work.

When Claude is about to stop, look for CH32-related work that fw/LEARNINGS.md has not caught up with:
  - uncommitted changes under the watched paths, or
  - commits touching them since the last commit that changed fw/LEARNINGS.md,
while fw/LEARNINGS.md itself has no uncommitted change. If so, block the stop once and ask Claude to add an entry
(date, commit, archive in fw/tests/, what was learned about the chip), or to acknowledge that nothing new about the
chip was learned:  python3 .claude/hooks/ch32-learnings.py --ack
The acknowledgement stores a fingerprint of the current state in .claude/hooks/.ch32-learnings.ack (gitignored), so
the same state does not trigger again; any new change does.
"""
import hashlib, json, os, subprocess, sys

WATCH = ["fw/ch32", "fw/tools/bringup", "fw/tools/wchuart.py", "fw/tests"]
LEARN = "fw/LEARNINGS.md"
ROOT = os.environ.get("CLAUDE_PROJECT_DIR") or os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
ACK = os.path.join(ROOT, ".claude", "hooks", ".ch32-learnings.ack")
IGNORE_SUFFIX = (".elf", ".hex", ".lst", ".map", ".bin")   # build outputs in fw/ch32 are not learnings


def git(*a):
    r = subprocess.run(["git", "-C", ROOT, *a], capture_output=True, text=True, timeout=10)
    return r.stdout if r.returncode == 0 else ""


def state():
    dirty = [l for l in git("status", "--porcelain", "--", *WATCH).splitlines()
             if not l.rstrip().endswith(IGNORE_SUFFIX) or "fw/tests/" in l]
    learn_dirty = bool(git("status", "--porcelain", "--", LEARN).strip())
    last = git("log", "-1", "--format=%H", "--", LEARN).strip()
    rng = f"{last}..HEAD" if last else "HEAD"
    commits = git("log", "--format=%h %s", rng, "--", *WATCH).splitlines()
    diff = git("diff", "HEAD", "--", *WATCH)   # content, so a further edit to an already-modified file re-triggers
    fp = hashlib.sha256(("\n".join(dirty) + "|" + "\n".join(commits) + "|" + diff).encode()).hexdigest()
    return dirty, commits, learn_dirty, fp


def main():
    if "--ack" in sys.argv:
        _, _, _, fp = state()
        with open(ACK, "w") as f:
            f.write(fp + "\n")
        print("acknowledged: no new CH32 learning for the current state")
        return
    try:
        payload = json.load(sys.stdin)
    except Exception:
        payload = {}
    if payload.get("stop_hook_active"):
        return   # already blocked once in this stop sequence: never loop
    dirty, commits, learn_dirty, fp = state()
    if learn_dirty or not (dirty or commits):
        return
    try:
        if open(ACK).read().strip() == fp:
            return
    except OSError:
        pass
    items = [f"uncommitted: {l[3:]}" for l in dirty[:8]] + [f"commit: {c}" for c in commits[:8]]
    reason = (
        "CH32 work changed (" + "; ".join(items) + ") but fw/LEARNINGS.md has not been updated since. "
        "If this work taught anything significant about the CH32H417 (a register quirk, a measured limit, a "
        "peripheral behaviour, a clock/pin fact), add a dated entry at the top of fw/LEARNINGS.md: commit, fw/tests "
        "archive, setup, learned facts with numbers, refs. If nothing new about the chip was learned, run "
        "`python3 .claude/hooks/ch32-learnings.py --ack` and stop."
    )
    print(json.dumps({"decision": "block", "reason": reason}))


if __name__ == "__main__":
    main()
