// rp417 — microSD on the CH32H417 SDMMC controller (PC8..PC11 = D0..D3, PC12 = CLK, PD2 = CMD, CD on PD0).
#pragma once
#include <stdint.h>

typedef struct {
	uint8_t  ok;          // 1 after a successful sd_init()
	uint8_t  v2, hc;      // CMD8 answered / high-capacity (block-addressed) card
	uint8_t  width;       // 1 or 4
	uint16_t rca;
	uint32_t ocr;
	uint32_t cid[4], csd[4];   // RESPONSE0..3 as read (index 3 = bits 127:96)
	uint32_t sectors;     // 512-byte blocks
	uint32_t last_flags;  // SDMMC INT_FG of the last failing step
	int      last_step;   // which init step failed (see sd.c)
	uint32_t last_resp;   // RESPONSE3 at that failure
} sd_card_t;

extern sd_card_t sd;
extern uint32_t sd_dbg_d1, sd_dbg_d2, sd_dbg_d3, sd_dbg_p3;   // E24: delay knobs inside sd_read
extern int sd_init_flush;   // E18 throw-away read at the end of sd_init; D101: default 0 with RP417_SD_WCHORDER (fixed), 1 with the old order
extern uint8_t sd_buf[];            // DMA buffer, SD_BUF_BLOCKS x 512 bytes, 16-byte aligned
#define SD_BUF_BLOCKS 64
#ifndef RP417_SD_WORDER
#define RP417_SD_WORDER 0     // sd_write register order: 0 = DMA_BEG1 before BLOCK_CFG (ours), 1 = WCH EVT (DMA address last)
#endif

int  sd_init( void );                                  // 0 = ok, else -step
int  sd_read( uint32_t lba, uint32_t n, uint8_t *buf ); // n <= SD_BUF_BLOCKS when buf = sd_buf; 0 = ok
void sd_set_clock( int high, int div );                // CLK_DIV: high (SYSPLL/div) or low (SYSPLL/div/64)
uint16_t sd_clkdiv( void );
int  sd_div_for( uint32_t hz );                        // SYSPLL divider for SDCLK <= hz
int  sd_write( uint32_t lba, uint32_t n, const uint8_t *buf ); // 0 = ok; waits until the card is ready again
uint32_t sd_cmd( uint8_t idx, uint32_t arg, uint16_t flags );
int  sd_cmd6( uint32_t mode, uint32_t fn, uint8_t *st );    // CMD6 switch function, 64-byte status; 0 = ok   // raw command; 0 = ok, else INT_FG error bits
