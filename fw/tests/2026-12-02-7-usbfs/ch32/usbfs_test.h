// rp417 — E9 (D85): CH32 USBFS CDC throughput test (usbfs_test.c)
#pragma once
#include <stdint.h>
typedef struct { uint32_t in_pkts, out_pkts, out_bytes, out_errs, setups; uint8_t streaming; } usbfs_stats_t;
extern volatile usbfs_stats_t ufs;
int usbfs_start( void );
void usbfs_stop( void );
uint8_t usbfs_addr( void );
uint8_t usbfs_mis( void );
