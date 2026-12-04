# rp417 datasheet (D110). `make` regenerates values.tex + figures from the bench data, then builds the PDF.
# Same principle as kelu124/minus: every measured number in the PDF comes from a generated macro, never typed by hand.
BENCH := ../docs/bench/2026-12-03-datasheet
IMG   := ../docs/images
# Reproducible build (D111): fixed timestamps (campaign date 2026-12-03, UTC) in the PDF and figures, so a rebuild with
# no source change gives byte-identical files and the Stop hook (.claude/hooks/datasheet-annexes.py) stays quiet.
# Not taken from git: committing the PDF would move the date and make the next rebuild differ.
export SOURCE_DATE_EPOCH := 1796256000
export FORCE_SOURCE_DATE := 1

all: rp417-datasheet.pdf

values.tex: $(BENCH)/analyze.py $(wildcard $(BENCH)/t*.txt) $(wildcard $(BENCH)/t*.json)
	python3 $(BENCH)/analyze.py $(BENCH) .

figures/photo.jpg: $(IMG)/rp417_v1.0.jpg
	cp $< $@
figures/top.png: $(IMG)/rp417-v1.0-top.png
	cp $< $@
figures/bottom.png: $(IMG)/rp417-v1.0-bottom.png
	cp $< $@

ANNEX_SRC := ../docs/experiments/index.md ../.claude/LESSONS.md ../docs/ch32h417-bugs.md
annex_experiments.tex annex_lessons.tex annex_bugs.tex &: annexes.py $(ANNEX_SRC)
	python3 annexes.py .. .

rp417-datasheet.pdf: rp417-datasheet.tex values.tex annex_experiments.tex annex_lessons.tex annex_bugs.tex figures/photo.jpg figures/top.png figures/bottom.png
	pdflatex -interaction=nonstopmode -halt-on-error rp417-datasheet.tex >/dev/null
	pdflatex -interaction=nonstopmode -halt-on-error rp417-datasheet.tex >/dev/null
	pdflatex -interaction=nonstopmode -halt-on-error rp417-datasheet.tex | grep -E "Output written|Warning: (Reference|Citation)" || true

clean:
	rm -f *.aux *.log *.out *.toc

.PHONY: all clean
