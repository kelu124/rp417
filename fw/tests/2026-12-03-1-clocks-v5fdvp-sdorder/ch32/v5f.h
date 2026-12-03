// rp417 — E13 (D90): V5F core start + shared-RAM mailbox (v5f.c)
#pragma once
#include <stdint.h>
#define V5F_MAGIC 0x5f5f0001u
typedef struct {
	uint32_t magic, hart, sp, loops, mcycle, cmd, arg0, arg1, arg2, result, cycles, done, idle_nops;
	// E17 (D95) DVP ring check: V3F publishes dvp_k (chunks completed) and dvp_stop; V5F publishes chk_*.
	uint32_t dvp_k, dvp_stop, chk_k, chk_bad, chk_first, chk_lagmax, chk_over, chk_busy;
	uint32_t chk_idle;   // nops between two polls of dvp_k when the V5F checker has caught up (E17)
	uint32_t dvp_base1;   // E22: 0 = ring linear at arg0; else even slots at arg0, odd slots at dvp_base1 (other SRAM block)
	uint32_t dvp_span;    // E23: V5F cycles from the first to the last ROW_DONE it handled
} v5f_mbox_t;
extern volatile v5f_mbox_t v5f_mb;
void v5f_start( void );
uint32_t v5f_bench_alu( uint32_t n );
uint32_t v5f_bench_alu_ram( uint32_t n );
uint32_t v5f_bench_mem( const volatile uint32_t *p, uint32_t words, uint32_t rounds );
// E17 (D95): V3F streams the DVP into a ring of arg2 slots of arg1 samples at arg0 and counts chunks in dvp_k;
// the V5F (cmd 5) checks every sample (+1 mod 1024) of every chunk while the stream runs.
#define V5F_CMD_DVPCHECK 5
// E23 (D102): the V5F runs the whole DVP ring: polls DVP->IFR, re-arms the finished ping-pong buffer to slot (k+2)%R,
// then checks that chunk inline. Results in chk_*; dvp_k = chunks; arg0/arg1/arg2 as DVPCHECK; result = IFR flags OR;
// cycles span first..last ROW_DONE in `dvp_span`. The V3F only sets up, starts and stops the DVP.
#define V5F_CMD_DVPRUN 6
// E17/E19 (D95, D97): the V5F must not spin on shared RAM: a pure load loop on one word (0 nops) locks the V3F out
// completely, at either clock; 1 nop is enough to avoid it, 100 (~0.3 us) is the default.
// Separately, keep the mailbox out of the 128 KB SRAM block holding the V3F's RAM code (v5f.c): in the same block a
// polling V5F slowed that code 1.66x (156 MHz) to 2.1x (96 MHz); in another block, no effect at any polling rate.
#define V5F_IDLE_DEFAULT 100
#define V5F_CHK_IDLE_DEFAULT 100
