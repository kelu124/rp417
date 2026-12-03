// rp417 — E9 (D85): CH32 USBFS CDC throughput test (usbfs_test.c)
#pragma once
#include <stdint.h>
// in_wait: SysTick ticks from EP3 re-arm to the next IN completion (host side); in_dev: ticks spent in the handler
// refilling (device side); in_hist[k]: waits in [2^k, 2^(k+1)) us, k = 0..11 (k 0 also < 1 us). E14 follow-up.
typedef struct { uint32_t in_pkts, out_pkts, out_bytes, out_errs, setups; uint8_t streaming;
                 uint32_t in_wait_sum, in_wait_max, in_dev_sum, in_dev_max, in_timed, in_hist[12]; } usbfs_stats_t;
extern volatile usbfs_stats_t ufs;
int usbfs_start( void );
void usbfs_stop( void );
uint8_t usbfs_addr( void );
uint8_t usbfs_mis( void );
