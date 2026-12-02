#!/usr/bin/env bash
# Archive the firmware pair used for a bench test (D78): sources + binaries of both chips, test scripts, results.
#   fw/tests/archive.sh <date-name> <commit|"working tree"> [repo root holding the built tree] [script ...]
# Copies fw/rp (CMakeLists, src, boards) and fw/ch32 (Makefile, funconfig.h, *.c, *.h, *.ld) sources, fw/rp/build/rp417_rp.uf2
# and fw/ch32/rp417_ch32.bin, and the given scripts into fw/tests/<date-name>/. Write README.md (what, results) by hand.
# Variant builds of one session (A/B firmware, D93): EXTRA_BINS="a.bin b.bin" copies them into bin/ as well (name them
# so the README can say which result came from which binary). Every experiment page must point at such an archive (D93).
set -eu
name=$1; commit=$2; root=${3:-$(git -C "$(dirname "$0")" rev-parse --show-toplevel)}; shift 3 || shift $#
dst=$(git -C "$(dirname "$0")" rev-parse --show-toplevel)/fw/tests/$name
mkdir -p "$dst"/rp "$dst"/ch32 "$dst"/bin "$dst"/scripts
cp -r "$root"/fw/rp/CMakeLists.txt "$root"/fw/rp/src "$root"/fw/rp/boards "$root"/fw/rp/funprog "$dst"/rp/
cp "$root"/fw/ch32/Makefile "$root"/fw/ch32/funconfig.h "$root"/fw/ch32/*.c "$root"/fw/ch32/*.h "$root"/fw/ch32/*.ld "$dst"/ch32/ 2>/dev/null || true
cp "$root"/fw/rp/build/rp417_rp.uf2 "$root"/fw/ch32/rp417_ch32.bin "$dst"/bin/
for b in ${EXTRA_BINS:-}; do cp "$b" "$dst"/bin/; done
for s in "$@"; do cp "$s" "$dst"/scripts/; done
( cd "$dst"/bin && sha256sum *.uf2 *.bin > SHA256SUMS )
echo "$commit" > "$dst"/COMMIT
echo "archived $name ($commit) -> $dst"
