// rp417 — microSD bring-up driver for the CH32H417 SDMMC controller (read path).
//
// The SDMMC block is the CH569 EMMC controller (ch32fun aliases EMMC_* = SDMMC_*), so this follows:
//  - WCH CH32H417 EVT  examples/SDMMC/SDMMC_SD (clocks, pins, SWPMI bypass, CONTROL/CLK_DIV setup), and
//  - kelu124/rp569 firmware/ch569/src/SD.c (command flow, CMD17 for single blocks, bounded waits), tested on CH569.
// Pins (QFN88, docs/pinmap.md): PC8..PC11 = D0..D3, PC12 = CLK, PD2 = CMD; SDMMC is the pins' default function
// (DS V1.9 pin table, no AF number), so AF push-pull is enough. 47 k pull-ups on CMD/D0..D3 (R44..R48).
#include "ch32fun.h"
#include <stdio.h>
#include <string.h>
#include "sd.h"

#ifndef RP417_SD_RSTLGC
#define RP417_SD_RSTLGC 1   // E18: build with 0 to test without the D86 RST_LGC pulse before each read
#endif
#ifndef RP417_SD_WCHORDER
#define RP417_SD_WCHORDER 1   // E24 (D101): DMA address after BLOCK_CFG (WCH order, default); 0 = old order (first read after
                              // init loses its first word), 2/3 = bisect variants (see sd_read)
#endif
uint32_t sd_dbg_d1, sd_dbg_d2, sd_dbg_d3, sd_dbg_p3;   // E24b: d3 us at position p3 (1 before DMA_BEG1, 2 after it, 3 after TRAN_MODE, 4 before RST_LGC)   // E24 (D101): busy-wait µs before CMD17 (DMA armed) / after its response; 0 = none
int sd_init_flush = !RP417_SD_WCHORDER;   // D101: the throw-away read is only needed with the old register order      // E18 (D96): 1 = throw-away read at the end of sd_init (`sdinit 0` clears it)

#define RESP_NONE 0x0000
#define RESP_136  0x0100
#define RESP_48   0x0200
#define RESP_R1b  0x0300
#define CHK       ( SDMMC_CKIDX | SDMMC_CKCRC )

#define F_ERR  ( SDMMC_IF_RE_TMOUT | SDMMC_IF_RECRC_WR | SDMMC_IF_REIDX_ER )
#define F_DERR ( SDMMC_IF_DATTMO | SDMMC_IF_TRANERR | SDMMC_IF_FIFO_OV )

sd_card_t sd;
SRAM_BLK( 2 ) __attribute__( ( aligned( 16 ) ) ) uint8_t sd_buf[SD_BUF_BLOCKS * 512];

static inline __attribute__( ( always_inline ) ) uint32_t now_us( void ) { return SysTick->CNT / DELAY_US_TIME; }   // deltas only (wraps)

// E24 (D101): RP417_SD_FLASHFN = bit mask of SD functions kept in flash (slow code) to bisect the first-read glitch:
// 1 sd_gap, 2 sd_cmd, 4 sd_wait_data, 8 sd_read. Default 0 (all in RAM with RP417_RAMLOOPS=1).
#ifndef RP417_SD_FLASHFN
#define RP417_SD_FLASHFN 0
#endif
#define SDFN_FLASH __attribute__( ( noinline ) )
#if RP417_SD_FLASHFN & 1
#define SDFN_GAP SDFN_FLASH
#else
#define SDFN_GAP RAMFN
#endif
#if RP417_SD_FLASHFN & 2
#define SDFN_CMD SDFN_FLASH
#else
#define SDFN_CMD RAMFN
#endif
#if RP417_SD_FLASHFN & 4
#define SDFN_WAIT SDFN_FLASH
#else
#define SDFN_WAIT RAMFN
#endif
#if RP417_SD_FLASHFN & 8
#define SDFN_READ SDFN_FLASH
#else
#define SDFN_READ RAMFN
#endif

// >= 16 SD clocks of gap between a response and the next command (spec Ncc >= 8). Low-speed mode at div 31 is
// ~97 kHz (SYSPLL 192 MHz on rev A), so 16 clocks ~ 165 us; high-speed mode needs only a few us.
SDFN_GAP static void sd_gap( void )
{
	uint32_t t0 = now_us();
	while( !( SDMMC->STATUS & SDMMC_CMDSTA ) && now_us() - t0 < 5000 ) ;   // CMD line back high
	Delay_Us( ( SDMMC->CLK_DIV & SDMMC_CLKMode ) ? 5 : 400 );
}

// Send a command and wait for CMDDONE or a command error. Returns 0, or the INT_FG error bits.
SDFN_CMD uint32_t sd_cmd( uint8_t idx, uint32_t arg, uint16_t flags )
{
	sd_gap();
	SDMMC->INT_FG = SDMMC_IF_CMDDONE | F_ERR;
	SDMMC->ARGUMENT = arg;
	SDMMC->CMD_SET = flags | ( idx & SDMMC_CMDIDX_MASK );
	uint32_t t0 = now_us();
	while( 1 )
	{
		uint16_t f = SDMMC->INT_FG;
		if( f & F_ERR ) { SDMMC->INT_FG = f & ( F_ERR | SDMMC_IF_CMDDONE ); return f & F_ERR; }
		if( f & SDMMC_IF_CMDDONE ) { SDMMC->INT_FG = SDMMC_IF_CMDDONE; return 0; }
		if( now_us() - t0 > 200000 ) return 0x8000;   // no flag at all within 200 ms
	}
}

// Wait for TRANDONE (or a data error) for up to ms. 0 = ok.
SDFN_WAIT static uint32_t sd_wait_data( uint32_t ms )
{
	uint32_t t0 = now_us();
	while( 1 )
	{
		uint16_t f = SDMMC->INT_FG;
		if( f & F_DERR ) { SDMMC->INT_FG = 0xffff; return f; }
		if( f & SDMMC_IF_TRANDONE ) { SDMMC->INT_FG = SDMMC_IF_TRANDONE | SDMMC_IF_CMDDONE; return 0; }
		if( now_us() - t0 > ms * 1000 ) { uint16_t g = SDMMC->INT_FG; SDMMC->INT_FG = 0xffff; return 0x8000 | g; }
	}
}

// Smallest divider of SYSPLL (= RP417_PLL_HZ) giving SDCLK <= hz.
int sd_div_for( uint32_t hz ) { return (int)( ( RP417_PLL_HZ + hz - 1 ) / hz ); }

void sd_set_clock( int high, int div )
{
	SDMMC->CLK_DIV = ( high ? SDMMC_CLKMode : 0 ) | SDMMC_CLKOE | ( div & SDMMC_DIV_MASK );
}

uint16_t sd_clkdiv( void ) { return SDMMC->CLK_DIV; }

static int fail( int step, uint32_t flags )
{
	sd.last_step = step;
	sd.last_flags = flags;
	sd.last_resp = SDMMC->RESPONSE3;
	return -step;
}

int sd_init( void )
{
	uint32_t e;
	memset( &sd, 0, sizeof sd );

	// clocks (WCH example: SDMMC + DMA1; SWPMI transceiver bypassed so PC8 is free for SD_D0)
	RCC->HBPCENR |= RCC_HBPeriph_SDMMC | RCC_HBPeriph_DMA1;
	RCC->HB1PCENR |= RCC_HB1Periph_SWPMI;
	SWPMI->OR |= 1;   // SWP_TBYP
	RCC->HB2PCENR |= RCC_HB2Periph_GPIOC | RCC_HB2Periph_GPIOD | RCC_HB2Periph_AFIO;
	for( int p = PC8; p <= PC12; p++ ) funPinMode( p, GPIO_CNF_OUT_PP_AF, GPIO_Speed_100MHz );
	funPinMode( PD2, GPIO_CNF_OUT_PP_AF, GPIO_Speed_100MHz );

	RCC->HBRSTR |= RCC_HBPeriph_SDMMC;    // SDMMC_DeInit
	RCC->HBRSTR &= ~RCC_HBPeriph_SDMMC;

	// host, 1-bit, sample on the falling edge, DMA on; low-speed clock SYSPLL/31/64 (<= 400 kHz for SYSPLL <= 790 MHz)
	SDMMC->CONTROL = 0;
	SDMMC->CONTROL = SDMMC_NEGSMP | SDMMC_DMAEN;
	sd_set_clock( 0, 31 );
	SDMMC->TIMEOUT = 0x0c;
	Delay_Ms( 2 );

	// CMD0 GO_IDLE (WCH retries until CMDDONE; the first ones also give the card its >= 74 clocks)
	for( int i = 0; i < 74; i++ ) if( !( e = sd_cmd( 0, 0, RESP_NONE ) ) ) break;
	if( e ) return fail( 1, e );
	Delay_Ms( 2 );

	// CMD8 SEND_IF_COND, 2.7-3.6 V + check pattern 0xAA (R7)
	if( !sd_cmd( 8, 0x1aa, CHK | RESP_48 ) && ( SDMMC->RESPONSE3 & 0xfff ) == 0x1aa ) sd.v2 = 1;

	// ACMD41 until the card leaves busy (rp569: 100 x 20 ms)
	int i;
	for( i = 0; i < 100; i++ )
	{
		if( ( e = sd_cmd( 55, 0, CHK | RESP_48 ) ) ) { Delay_Ms( 20 ); continue; }
		if( !( e = sd_cmd( 41, sd.v2 ? 0x40ff8000 : 0x00ff8000, RESP_48 ) ) )   // R3: no CRC, no index
		{
			sd.ocr = SDMMC->RESPONSE3;
			if( sd.ocr & 0x80000000 ) break;
		}
		Delay_Ms( 20 );
	}
	if( i == 100 ) return fail( 2, e ? e : sd.ocr );
	sd.hc = ( sd.ocr >> 30 ) & 1;

	// CMD2 ALL_SEND_CID (R2)
	if( ( e = sd_cmd( 2, 0, RESP_136 ) ) ) return fail( 3, e );
	sd.cid[0] = SDMMC->RESPONSE0; sd.cid[1] = SDMMC->RESPONSE1; sd.cid[2] = SDMMC->RESPONSE2; sd.cid[3] = SDMMC->RESPONSE3;

	// CMD3 SEND_RELATIVE_ADDR (R6)
	if( ( e = sd_cmd( 3, 0, CHK | RESP_48 ) ) ) return fail( 4, e );
	sd.rca = SDMMC->RESPONSE3 >> 16;

	// CMD9 SEND_CSD (R2)
	if( ( e = sd_cmd( 9, (uint32_t)sd.rca << 16, RESP_136 ) ) ) return fail( 5, e );
	sd.csd[0] = SDMMC->RESPONSE0; sd.csd[1] = SDMMC->RESPONSE1; sd.csd[2] = SDMMC->RESPONSE2; sd.csd[3] = SDMMC->RESPONSE3;
	if( sd.csd[3] >> 30 )   // CSD v2: (C_SIZE + 1) * 512 KiB  (rp569 SDReadCSD)
		sd.sectors = ( ( ( ( sd.csd[2] & 0xff ) << 16 ) | ( ( sd.csd[1] & 0xffff0000 ) >> 16 ) ) + 1 ) << 10;
	else                    // CSD v1: (C_SIZE + 1) << (C_SIZE_MULT + 2) << READ_BL_LEN, in 512-byte blocks
	{
		uint32_t cs = ( ( ( sd.csd[2] & 0x3ff ) << 2 ) | ( sd.csd[1] >> 30 ) ) + 1;
		uint32_t bl = ( sd.csd[2] >> 16 ) & 0xf;
		sd.sectors = ( cs << ( ( ( sd.csd[1] >> 15 ) & 7 ) + 2 ) ) << ( bl - 9 );
	}

	// CMD7 SELECT_CARD (R1b)
	if( ( e = sd_cmd( 7, (uint32_t)sd.rca << 16, CHK | RESP_R1b ) ) ) return fail( 6, e );

	// ACMD6 SET_BUS_WIDTH 4
	sd.width = 1;
	if( !sd_cmd( 55, (uint32_t)sd.rca << 16, CHK | RESP_48 ) && !sd_cmd( 6, 2, CHK | RESP_48 ) )
	{
		SDMMC->CONTROL = ( SDMMC->CONTROL & ~SDMMC_LW_MASK ) | 1;
		sd.width = 4;
	}

	// CMD16 SET_BLOCKLEN 512 (ignored by HC cards, needed by SDSC)
	sd_cmd( 16, 512, CHK | RESP_48 );

	// data clock: high-speed mode, SYSPLL/8 = 24 MHz on rev A (SYSPLL 192 MHz = 12 MHz HSE x 16), within the 25 MHz
	// default-speed limit (no CMD6 high-speed switch). With a 25 MHz HSE (URGENT crystal swap) SYSPLL changes: re-check.
	sd_set_clock( 1, sd_div_for( 24000000 ) );   // 8 at PLL 192 MHz
	sd.ok = 1;

	// Board #1: with the DMA address written before BLOCK_CFG, the first data transfer after init left bytes 0..3 unwritten
	// (B2/E18). E24 (D101): writing DMA_BEG1 after BLOCK_CFG (WCH EVT order) fixes it; the throw-away read stays as an option.
	if( sd_init_flush ) sd_read( 0, 1, sd_buf );
	return 0;
}

// Read n blocks (CMD17 for one, CMD18 + CMD12 for more: rp569 found a single-block CMD18 never raises TRANDONE).
SDFN_READ int sd_read( uint32_t lba, uint32_t n, uint8_t *buf )
{
	if( !sd.ok || !n || lba + n > sd.sectors ) return -1;
	uint32_t addr = sd.hc ? lba : lba * 512;
	uint32_t t0 = now_us();
	while( !( SDMMC->STATUS & SDMMC_DAT0STA ) )   // card not busy
		if( now_us() - t0 > 500000 ) return -2;

	// D86: reset the transmit/receive logic first (CONTROL RST_LGC, RM 33.3.4). In high-speed mode the data the card
	// streams after the last block of a CMD18, until CMD12 stops it, stays in the controller and corrupts the next read
	// of a different length (3rd block from byte ~240 for 64 after 1; 1 after 32 fails with INT_FG 0x8080).
#define SD_DBG( p ) do { if( sd_dbg_p3 == ( p ) && sd_dbg_d3 ) { uint32_t t_ = now_us(); while( now_us() - t_ < sd_dbg_d3 ) ; } } while( 0 )
	SD_DBG( 4 );
#if RP417_SD_RSTLGC
	SDMMC->CONTROL |= SDMMC_RST_LGC;
	SDMMC->CONTROL &= ~SDMMC_RST_LGC;
#endif
	SDMMC->INT_FG = 0xffff;
	SD_DBG( 1 );
#if RP417_SD_WCHORDER == 1
	// E24 (D101): WCH EVT SD_ReadSingleBlock order: BLOCK_CFG = 0 first ("MUST Config to 0 first"), TRAN_MODE, then
	// BLOCK_CFG with the count, and the DMA address last.
	SDMMC->BLOCK_CFG = 0;
	SD_DBG( 2 );
	SDMMC->TRAN_MODE = 0;   // card -> controller
	SD_DBG( 3 );
	SDMMC->BLOCK_CFG = ( 512u << 16 ) | n;
	SDMMC->DMA_BEG1 = (uint32_t)buf;
#elif RP417_SD_WCHORDER == 2   // E24 bisect: BLOCK_CFG = 0 first, DMA address before BLOCK_CFG (as ours)
	SDMMC->BLOCK_CFG = 0;
	SDMMC->DMA_BEG1 = (uint32_t)buf;
	SD_DBG( 2 );
	SDMMC->TRAN_MODE = 0;
	SD_DBG( 3 );
	SDMMC->BLOCK_CFG = ( 512u << 16 ) | n;
#elif RP417_SD_WCHORDER == 3   // E24 bisect: no zeroing, DMA address after BLOCK_CFG
	SD_DBG( 2 );
	SDMMC->TRAN_MODE = 0;
	SD_DBG( 3 );
	SDMMC->BLOCK_CFG = ( 512u << 16 ) | n;
	SDMMC->DMA_BEG1 = (uint32_t)buf;
#else
	SDMMC->DMA_BEG1 = (uint32_t)buf;
	SD_DBG( 2 );
	SDMMC->TRAN_MODE = 0;   // card -> controller
	SD_DBG( 3 );
	SDMMC->BLOCK_CFG = ( 512u << 16 ) | n;
#endif
	if( sd_dbg_d1 ) { uint32_t t = now_us(); while( now_us() - t < sd_dbg_d1 ) ; }
	uint32_t e = sd_cmd( n == 1 ? 17 : 18, addr, CHK | RESP_48 );
	if( e ) { sd.last_flags = e; return -3; }
	if( sd_dbg_d2 ) { uint32_t t = now_us(); while( now_us() - t < sd_dbg_d2 ) ; }
	e = sd_wait_data( 100 + 10 * n );
	if( n > 1 ) sd_cmd( 12, 0, CHK | RESP_R1b );
	SDMMC->INT_FG = 0xffff;
	if( e ) { sd.last_flags = e; return -4; }
	return 0;
}

RAMFN static int sd_wait_ready( uint32_t ms )   // card releases DAT0 when it has finished programming
{
	uint32_t t0 = now_us();
	while( !( SDMMC->STATUS & SDMMC_DAT0STA ) )
		if( now_us() - t0 > ms * 1000 ) return -1;
	return 0;
}

// Write n blocks: CMD24 (n = 1) or CMD25 + CMD12, then wait for the card to leave busy. rp569 SDCardWriteMulSec:
// TRAN_MODE bit 6 for a single block only (with it, a multi-block DMA stops after block 1), RESPONSE3 written at
// every block gap.
RAMFN int sd_write( uint32_t lba, uint32_t n, const uint8_t *buf )
{
	if( !sd.ok || !n || lba + n > sd.sectors ) return -1;
	if( sd_wait_ready( 500 ) ) return -2;
	uint32_t addr = sd.hc ? lba : lba * 512;
	SDMMC->INT_FG = 0xffff;
	uint32_t e = sd_cmd( n == 1 ? 24 : 25, addr, CHK | RESP_48 );
	if( e ) { sd.last_flags = e; return -3; }
#if RP417_SD_WORDER
	// WCH EVT SD_WriteBlock order (sdmmc_sd.c): BLOCK_CFG = 0, TRAN_MODE, BLOCK_CFG with the count, DMA address last
	SDMMC->BLOCK_CFG = 0;
	SDMMC->TRAN_MODE = ( n == 1 ) ? ( SDMMC_DMA_DIR | ( 1 << 6 ) ) : SDMMC_DMA_DIR;
	SDMMC->BLOCK_CFG = ( 512u << 16 ) | n;
	SDMMC->DMA_BEG1 = (uint32_t)buf;
#else
	SDMMC->TRAN_MODE = ( n == 1 ) ? ( SDMMC_DMA_DIR | ( 1 << 6 ) ) : SDMMC_DMA_DIR;
	SDMMC->DMA_BEG1 = (uint32_t)buf;
	SDMMC->BLOCK_CFG = ( 512u << 16 ) | n;
#endif
	uint32_t t0 = now_us(), lim = ( 250 + 50 * n ) * 1000;
	int r = 0;
	while( 1 )
	{
		uint16_t f = SDMMC->INT_FG;
		if( f & SDMMC_IF_BKGAP ) { SDMMC->RESPONSE3 = 0; SDMMC->INT_FG = SDMMC_IF_BKGAP; continue; }
		if( f & SDMMC_IF_TRANDONE ) { SDMMC->INT_FG = SDMMC_IF_TRANDONE | SDMMC_IF_CMDDONE; break; }
		if( f & F_DERR ) { sd.last_flags = f; r = -4; break; }
		if( now_us() - t0 > lim ) { sd.last_flags = 0x8000 | f; r = -5; break; }
	}
	if( n > 1 || r ) sd_cmd( 12, 0, CHK | RESP_R1b );
	SDMMC->TRAN_MODE = 0;
	SDMMC->INT_FG = 0xffff;
	if( sd_wait_ready( 1000 ) && !r ) r = -6;
	return r;
}

// CMD6 SWITCH_FUNC (SD spec 4.3.10): mode 0 = check, 1 = switch; returns the 64-byte switch status in st.
// arg = mode << 31 | 0xfffff0 | group-1 function (1 = high speed). 0 = ok.
int sd_cmd6( uint32_t mode, uint32_t fn, uint8_t *st )
{
	if( !sd.ok ) return -1;
	if( sd_wait_ready( 500 ) ) return -2;
	SDMMC->INT_FG = 0xffff;
#if RP417_SD_WCHORDER
	SDMMC->TRAN_MODE = 0;
	SDMMC->BLOCK_CFG = ( 64u << 16 ) | 1;
	SDMMC->DMA_BEG1 = (uint32_t)st;   // D101: DMA address after BLOCK_CFG
#else
	SDMMC->DMA_BEG1 = (uint32_t)st;
	SDMMC->TRAN_MODE = 0;
	SDMMC->BLOCK_CFG = ( 64u << 16 ) | 1;
#endif
	uint32_t e = sd_cmd( 6, ( mode << 31 ) | 0x00fffff0u | ( fn & 0xf ), CHK | RESP_48 );
	if( e ) { sd.last_flags = e; return -3; }
	e = sd_wait_data( 200 );
	SDMMC->INT_FG = 0xffff;
	SDMMC->BLOCK_CFG = 512u << 16;   // D91: BKNUM = 0. A non-zero BKNUM write starts a transfer (RM 33.2.5): "| 1" here armed a stray 512-byte receive into st
	if( e ) { sd.last_flags = e; return -4; }
	return 0;
}
