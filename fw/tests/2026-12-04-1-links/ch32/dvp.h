// rp417 — DVP capture of the capture bus (D0..D9 + PCLK, E1). See dvp.c.
#pragma once
#include <stdint.h>
#define DVP_BUF_SAMPLES 65536
extern uint16_t dvp_buf[DVP_BUF_SAMPLES];
extern uint8_t dvp_cr0_extra;   // OR-ed into CR0: polarity bits (V 0x02, H 0x04, P 0x08); 0x40 JPEG cleared if 0x80
void dvp_pins( void );
// Capture nchunks x chunk samples (10-bit, JPEG mode = static HSYNC, ping-pong buffers re-pointed into one linear
// buffer). Returns 0, or <0 on timeout. *events = ROW_DONE events seen, *flags = OR of IFR, *ov = FIFO overflow seen.
// Sustained stream: fixed BUF0/BUF1 ping-pong (chunk samples each) for ms milliseconds. For every finished chunk check
// first == previous last + 1 and last == first + chunk - 1 (mod 1024). Returns chunks seen; *bad = failed checks.
uint32_t dvp_stream( uint32_t chunk, uint32_t ms, uint32_t *bad, uint32_t *flags, uint32_t *wait_ms );
int dvp_capture( uint32_t chunk, uint32_t nchunks, uint32_t timeout_ms, uint32_t *events, uint32_t *flags, uint32_t *us );
// E17 (D95): ring stream checked by the V5F (v5f.c cmd 5). chunk = power of 2, 16..4096.
uint32_t dvp_ring_v5f( uint32_t chunk, uint32_t ms, uint32_t *wait_ms, uint32_t *v3f_loops, uint32_t *stuck );   // E23
uint32_t dvp_ring( uint32_t chunk, uint32_t ms, uint32_t base1, uint32_t *flags, uint32_t *wait_ms, uint32_t *us, uint32_t *catchup_ms );
