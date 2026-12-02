// rp417 — E13 (D90): V5F core start + shared-RAM mailbox (v5f.c)
#pragma once
#include <stdint.h>
#define V5F_MAGIC 0x5f5f0001u
typedef struct { uint32_t magic, hart, sp, loops, mcycle, cmd, arg0, arg1, arg2, result, cycles, done, idle_nops; } v5f_mbox_t;
extern volatile v5f_mbox_t v5f_mb;
void v5f_start( void );
uint32_t v5f_bench_alu( uint32_t n );
uint32_t v5f_bench_alu_ram( uint32_t n );
uint32_t v5f_bench_mem( const volatile uint32_t *p, uint32_t words, uint32_t rounds );
