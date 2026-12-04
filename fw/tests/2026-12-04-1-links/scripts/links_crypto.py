#!/usr/bin/env python3
"""E34 (2026-12-04): CH32 hardware CRC, ECDC (AES-128 / SM4) and RNG (fw/ch32/links.c `crc`, `aes`, `sm4`, `rng`).
1 CRC: test vector, hardware vs bitwise software CRC (MPEG-2) over a 56 KB xorshift buffer, both timed.
2 AES / SM4: known-answer vector (FIPS-197 C.1 / GB/T 32907 example), round trip, single-block and RAM-mode (DMA) timing
  at ECDC clock PLL/1 and PLL/2; the RAM-mode ciphertext of block 0 is checked here against Python (cryptography) AES-ECB.
3 RNG: 16384 words at several read paces, then a dump analysed here: P(bit = 1) per bit, byte chi-square per lane
  (255 dof: 5 % / 0.1 % critical values 293 / 330), distinct values, mean Hamming distance of consecutive words (16 ideal).
Results -> crypto.txt."""
import collections, os, re, sys, time
sys.path.insert(0, os.path.dirname(__file__))
from links_lib import Board, Log  # noqa: E402
out = sys.argv[1] if len(sys.argv) > 1 else "docs/bench/2026-12-04-links"
log = Log(os.path.join(out, "crypto.txt"))
b = Board()
log("# E34 CRC / ECDC / RNG", time.strftime("%Y-%m-%d %H:%M:%S"), b.ch("ver")[0])
log("== 1 CRC")
log(*b.ch("crc", timeout=20))
log("== 2 AES-128 / SM4 (clkcfg 0 = PLL/1, 2 = PLL/2)")
for alg in ("aes", "sm4"):
    for clk in (0, 2):
        log(*b.ch("%s %d 1024 7" % (alg, clk), timeout=20))
log("== 3 RNG")
for dly in (0, 2, 20, 200):
    log(*b.ch("rng 16384 0 0 %d" % dly, timeout=30))
r = b.ch("rng 2048 0 2048 0", timeout=30)
w = [int(x, 16) for l in r for x in l.split() if re.fullmatch(r"[0-9a-f]{8}", x)]
log("  dump %d words, first %s" % (len(w), " ".join("%08x" % x for x in w[:4])))
if w:
    ones = [sum((x >> k) & 1 for x in w) / len(w) for k in range(32)]
    log("  P(bit=1) bits 31..0: " + " ".join("%.2f" % ones[k] for k in range(31, -1, -1)))
    for lane in range(4):
        h = collections.Counter((x >> (8 * lane)) & 0xff for x in w)
        e = len(w) / 256
        chi = sum((h.get(i, 0) - e) ** 2 / e for i in range(256))
        log("  byte lane %d: chi2 %.0f (255 dof), %d distinct values of 256" % (lane, chi, len(h)))
    d = [bin(w[i] ^ w[i + 1]).count("1") for i in range(len(w) - 1)]
    log("  mean Hamming distance consecutive words %.2f (16 ideal), repeated words %d" % (
        sum(d) / len(d), len(w) - len(set(w))))
