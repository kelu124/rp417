# rp417 — CH32H417 dev/test board supervised by an RP2350

Hardware project: a board where an RP2350 powers, resets, programs, stimulates and measures a
CH32H417 for automated limit testing (USB3, parallel ADC capture, internal ADCs, SD).

## Where things are

- `.claude/SPEC.md` — the living specification. Update it whenever a design decision is made or changed.
- `.claude/DECISIONS.md` — append-only log of **every** design decision (ID, date, decision, why,
  alternatives, who decided, SPEC section). Changes = new entry that supersedes the old one.
- `datasheets/` — PDFs and their markdown translations (`markitdown file.pdf > file.md`).
  Grep the `.md` files; quote the source file when citing a fact in .claude/SPEC.md.
- `.claude/userinputs/` — raw notes from the user. Treat claims there as **unverified** until checked
  against datasheets; record the verdict in .claude/SPEC.md.
- `projects/` — cloned CH32H417 reference repos (hardware/sdk/firmware/tools). List + rationale in
  `projects/README.md`; clones are gitignored, recreate with `projects/clone.sh`. Grep them for
  pinouts, USB3/UHSIF/DVP examples before designing a block.
- `docs/` — GitHub Pages site (https://kelu124.github.io/rp417/), same template as kelu124/rp569. Regenerate
  images, `pinmap.md` and `bom.md` with `hw/gen/gen_site.py` after board/BOM changes; keep the prose pages in sync.
- `TODO.md` (repo root) — what the next hardware iteration (rev B) must change, incl. bring-up findings.
- `.claude/TODO.md` — open actions and open questions.
- `.claude/DONE.md` — completed actions (move items from TODO, with date).
- `.claude/LESSONS.md` — lessons learned (bring-up, manufacturing, tooling): read before hardware work.
- `docs/experiments/<ID>.md` — one page per bench experiment (B = bring-up, E = experiment): date, status, decisions,
  `fw/tests` archive, scripts, results, lesson. Each gets a bullet `- [ID](docs/experiments/ID.md) — YYYY-MM-DD — topic —
  summary` in README.md `## Experiments` and in `docs/experiments/index.md`. A Stop hook (`.claude/hooks/experiments-index.py`,
  D88) blocks when a page, archive or ticked E-item in `.claude/TODO.md` lacks its page or links.
- `fw/LEARNINGS.md` — log of CH32H417 experiments (date, commit, archive, learned facts). A Stop hook
  (`.claude/hooks/ch32-learnings.py`, D80) asks for an entry when CH32 work changed and this file did not.
- `datasheet/` — rp417 datasheet (D110), `make -C datasheet`; annexes come from `docs/experiments/index.md`,
  `.claude/LESSONS.md` and `docs/ch32h417-bugs.md`. A Stop hook (`.claude/hooks/datasheet-annexes.py`, D111) blocks
  until the PDF is rebuilt and committed after an experiment, lesson or bug is added.
- `fw/tests/` — firmware pair (sources + `rp417_rp.uf2` + `rp417_ch32.bin`) of every bench-test session, with results
  (D78). Archive each new session with `fw/tests/archive.sh`.
- `fw/tools/` — host tools: `wchuart.py` (CH32 flashing over UART ISP, D73), `rp417con.py`; `bringup/` = board #1 scripts.
- `.claude/commits.md` — one entry per commit: date, short hash, what and why.

## Rules

- **Log every design decision in `.claude/DECISIONS.md`** the moment it is made (user's or Claude's call),
  and reflect it in .claude/SPEC.md in the same commit.

- Every commit gets an entry in `.claude/commits.md` (add it in the same commit; hash can be
  filled in by the following commit or left as "this commit").
- Never state a chip capability in .claude/SPEC.md without a datasheet reference or a "to verify" flag.
- Key gotchas (see .claude/SPEC.md §3): QFN128 package required for ISP; lot digit 5 must be ≠ 0;
  SWD pins PB8/PB9 are the USBHS pins; ISP entry is by power-cycle (no BOOT0 pin).
- **Session start hook** (`.claude/settings.json` → `.claude/hooks/pending-decisions.py`) lists every
  unchecked item under `## Open questions (user)` in `.claude/TODO.md` and every proposal row
  (`<tr><td>Pn-m</td>…`) in `docs/design/*.html` not yet tagged `<span class="tag d">Dxx</span>`.
  When it reports pending points, ask the user about them first. Keep those two formats so the hook
  keeps finding them: tick/remove answered questions, tag approved proposals with their Dxx
  (withdrawn ones with `<span class="tag w">→ Pn-m</span>`).
