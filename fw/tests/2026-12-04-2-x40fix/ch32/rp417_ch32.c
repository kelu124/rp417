// rp417 — CH32H417MEU6 bring-up firmware v0.1 (V3F core only)
//
// Talks to the RP2350 supervisor over USART1 (PA9 TX / PA10 RX, 115200 8N1) with the line protocol
// in fw/PROTOCOL.md, and gives the RP something to measure: LED, MCO on PB0, the 8-bit logic bus,
// the DVP sync inputs and the MARK line. Nothing here is hardware-tested yet (no board).
//
// Pin map: docs/pinmap.md (generated from hw/gen/build.py).

#include "ch32fun.h"
#include <stdio.h>
#include <string.h>
#include "usbfs_test.h"
#include "v5f.h"
#include "sd.h"
#include "dvp.h"
#include "links.h"

#define FW_VERSION "0.1"

// ---------------------------------------------------------------- pins (QFN88, D54..D66)
// RGB status LED D7, common anode on +3V3_CH -> active LOW (D62/D63)
#define PIN_LED_R PC2
#define PIN_LED_G PF0
#define PIN_LED_B PF1
// RP <-> CH32 logic bus LOGIC0..7 (D56): PD12 PD13 PD14 PD15 PD10 PD11 PC6 PC7
static const uint8_t logic_pins[8] = { PD12, PD13, PD14, PD15, PD10, PD11, PC6, PC7 };
#define PIN_HSYNC PA4   // driven by the RP (D37)
#define PIN_VSYNC PA5   // driven by the RP (D37)
#define PIN_MARK  PB14  // CH32 -> RP shot marker (TIM9_CH1 later, D56)
#define PIN_MCO   PB0   // MCO -> RP GPIO34 (frequency check)
#define PIN_SD_CD PD0   // microSD card detect
#define PIN_UART_TX PA9 // USART1, AF7 (DS V1.9 pin table)
#define PIN_UART_RX PA10

// ---------------------------------------------------------------- time
static uint32_t millis( void )
{
	return SysTick->CNT / DELAY_MS_TIME;   // 32-bit SysTick wraps after ~10.7 s at HCLK; only used for deltas
}

// E19 (D97): tick -> us conversions use DELAY_MS_TIME (exact): SysTick = HCLK/8, and ch32fun's DELAY_US_TIME is an
// integer (156 MHz / 8 = 19.5 ticks/us -> 19, 2.6 % error at 156 MHz). Delay_Us and sd.c timeouts keep DELAY_US_TIME.

// ---------------------------------------------------------------- USART1
// Same BRR formula as ch32fun's own UART printf for H41x (uartdemo example).
// ⚠️ To verify on hardware: USART1 kernel clock vs FUNCONF_SYSTEM_CORE_CLOCK (baud may be off by the HB divider).
static void uart_init( void )
{
	RCC->HB2PCENR |= RCC_HB2Periph_GPIOA | RCC_HB2Periph_USART1 | RCC_HB2Periph_AFIO;
	funPinAF( PIN_UART_TX, 7 );
	funPinMode( PIN_UART_TX, GPIO_CNF_OUT_PP_AF, GPIO_Speed_50MHz );
	funPinAF( PIN_UART_RX, 7 );
	funPinMode( PIN_UART_RX, GPIO_CNF_IN_PUPD, GPIO_Speed_10MHz );
	funDigitalWrite( PIN_UART_RX, FUN_HIGH );   // pull-up: RX idles high if the RP has it tri-stated

	USART1->CTLR1 = USART_WordLength_8b | USART_Parity_No | USART_Mode_Tx | USART_Mode_Rx;
	USART1->CTLR2 = USART_StopBits_1;
	USART1->CTLR3 = USART_HardwareFlowControl_None;
	USART1->BRR = UART_BRR;
	USART1->CTLR1 |= CTLR1_UE_Set;
}

int putchar( int c )
{
	while( !( USART1->STATR & USART_FLAG_TXE ) );
	USART1->DATAR = (uint8_t)c;
	return 1;
}

int _write( int fd, const char *buf, int size )
{
	for( int i = 0; i < size; i++ )
	{
		if( buf[i] == '\n' ) putchar( '\r' );
		putchar( buf[i] );
	}
	return size;
}

static int uart_getc( void )
{
	if( USART1->STATR & USART_FLAG_RXNE ) return USART1->DATAR & 0xff;
	return -1;
}

// ---------------------------------------------------------------- LED
static uint8_t led_override = 0xff;   // 0xff = heartbeat, else bit0 R, bit1 G, bit2 B

static void led_set( uint8_t rgb )
{
	funDigitalWrite( PIN_LED_R, ( rgb & 1 ) ? FUN_LOW : FUN_HIGH );
	funDigitalWrite( PIN_LED_G, ( rgb & 2 ) ? FUN_LOW : FUN_HIGH );
	funDigitalWrite( PIN_LED_B, ( rgb & 4 ) ? FUN_LOW : FUN_HIGH );
}

// ---------------------------------------------------------------- MCO (PB0, AF0 = MCO, as ch32fun blink_and_mco)
static const struct { const char *name; uint32_t sel; } mco_srcs[] = {
	{ "off", RCC_CFGR0_MCO_NOCLOCK },
	{ "sys", RCC_CFGR0_MCO_SYSCLK },   // 400 MHz: too fast for the RP counter, scope only
	{ "hsi", RCC_CFGR0_MCO_HSI },
	{ "hse", RCC_CFGR0_MCO_HSE },      // HSE crystal (RP417_HSE_HZ): default, measured by the RP 'freq' command
	{ "pll2", RCC_CFGR0_MCO_PLL_DIV2 },
	{ "utmi", 0x08u << 24 },           // USBHS PHY UTMI clock (60 MHz when the USBHS PLL runs), WCH lib RCC_MCO_UTMI
	{ "ss2", 0x09u << 24 },            // USBSS_PLL / 2 (62.5 MHz when right), RM V1.8 RCC_CFGR0 MCO 1001 (E7a)
	{ "eth8", 0x0Au << 24 },           // ETH_PLL / 8 (62.5 MHz when right), MCO 1010
	{ "serdes16", 0x0Bu << 24 },       // SERDES_PLL / 16, MCO 1011
};

static int mco_set( const char *name )
{
	for( unsigned i = 0; i < sizeof( mco_srcs ) / sizeof( mco_srcs[0] ); i++ )
	{
		if( strcmp( name, mco_srcs[i].name ) ) continue;
		RCC->CFGR0 = ( RCC->CFGR0 & ~RCC_CFGR0_MCO ) | mco_srcs[i].sel;
		return 0;
	}
	return -1;
}

// ---------------------------------------------------------------- logic bus
static void logic_hiz( void )
{
	for( int i = 0; i < 8; i++ ) funPinMode( logic_pins[i], GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
}

static void logic_out( uint8_t v )
{
	for( int i = 0; i < 8; i++ )
	{
		funDigitalWrite( logic_pins[i], ( v >> i ) & 1 );
		funPinMode( logic_pins[i], GPIO_CNF_OUT_PP, GPIO_Speed_50MHz );
	}
}

static uint8_t logic_in( void )
{
	uint8_t v = 0;
	for( int i = 0; i < 8; i++ ) v |= funDigitalRead( logic_pins[i] ) << i;
	return v;
}

// ---------------------------------------------------------------- parsing (no libc: ch32fun links -nostdlib)
static char *next_word( char **p )
{
	char *s = *p;
	while( *s == ' ' || *s == '\t' ) s++;
	if( !*s ) { *p = s; return NULL; }
	char *w = s;
	while( *s && *s != ' ' && *s != '\t' ) s++;
	if( *s ) *s++ = 0;
	*p = s;
	return w;
}

static uint32_t parse_hex( const char *s )
{
	uint32_t v = 0;
	if( s[0] == '0' && ( s[1] == 'x' || s[1] == 'X' ) ) s += 2;
	for( ; *s; s++ )
	{
		char c = *s | 0x20;
		if( c >= '0' && c <= '9' ) v = v * 16 + ( c - '0' );
		else if( c >= 'a' && c <= 'f' ) v = v * 16 + ( c - 'a' + 10 );
		else break;
	}
	return v;
}

// ---------------------------------------------------------------- SD (sd.c)
static void sd_print_init( int r )
{
	if( r ) { printf( "sd init failed step %d flags %08lx resp %08lx\n", -r, (unsigned long)sd.last_flags, (unsigned long)sd.last_resp ); return; }
	const uint32_t *c = sd.cid;   // c[3] = CID bits 127:96
	char pnm[6] = { (char)( c[3] & 0xff ), (char)( c[2] >> 24 ), (char)( c[2] >> 16 ), (char)( c[2] >> 8 ), (char)c[2], 0 };
	for( int i = 0; i < 5; i++ ) if( pnm[i] < 32 || pnm[i] > 126 ) pnm[i] = '.';
	char oid[3] = { (char)( c[3] >> 16 ), (char)( c[3] >> 8 ), 0 };
	for( int i = 0; i < 2; i++ ) if( oid[i] < 32 || oid[i] > 126 ) oid[i] = '.';
	uint32_t psn = ( c[1] << 8 ) | ( c[0] >> 24 );
	uint32_t mdt = ( c[0] >> 8 ) & 0xfff;
	printf( "sd mid %02lx oid %s pnm %s rev %lu.%lu psn %08lx date %lu-%02lu\n", (unsigned long)( c[3] >> 24 ), oid, pnm,
	        (unsigned long)( ( c[1] >> 28 ) & 0xf ), (unsigned long)( ( c[1] >> 24 ) & 0xf ), (unsigned long)psn,
	        (unsigned long)( 2000 + ( mdt >> 4 ) ), (unsigned long)( mdt & 0xf ) );
	printf( "sd %s%s rca %04x ocr %08lx width %d sectors %lu (%lu MB) clkdiv %04x\n", sd.v2 ? "v2" : "v1",
	        sd.hc ? " SDHC/XC" : " SDSC", sd.rca, (unsigned long)sd.ocr, sd.width, (unsigned long)sd.sectors,
	        (unsigned long)( sd.sectors / 2048 ), sd_clkdiv() );
}

static void cmd_sdrd( uint32_t lba )
{
	memset( sd_buf, 0xee, 512 );   // so a partly written block shows
	int r = sd_read( lba, 1, sd_buf );
	if( r ) { printf( "sd read %lu failed %d flags %08lx\n", (unsigned long)lba, r, (unsigned long)sd.last_flags ); return; }
	uint32_t sum = 0;
	for( int i = 0; i < 512; i++ ) sum += sd_buf[i];
	for( int row = 0; row < 2; row++ )
	{
		printf( "%03x:", row * 16 );
		for( int i = 0; i < 16; i++ ) printf( " %02x", sd_buf[row * 16 + i] );
		printf( "\n" );
	}
	for( int row = 0x1b; row < 0x20; row++ )   // includes the MBR partition table (0x1be..0x1fd) and 55 aa
	{
		printf( "%03x:", row * 16 );
		for( int i = 0; i < 16; i++ ) printf( " %02x", sd_buf[row * 16 + i] );
		printf( "\n" );
	}
	printf( "sum %08lx\n", (unsigned long)sum );
}

// Read every chunk twice, into a buffer pre-filled with 0x00 then 0xFF: any byte the DMA did not write differs.
static void cmd_sdcheck( uint32_t lba, uint32_t n, uint32_t chunk )
{
	SRAM_BLK( 2 ) static uint8_t first[SD_BUF_BLOCKS * 512];
	if( !chunk || chunk > SD_BUF_BLOCKS ) chunk = SD_BUF_BLOCKS;
	uint32_t bad = 0, reads = 0, first_bad = 0xffffffff, pre1 = 0, pre2 = 0;   // differing bytes still = prefill
	for( uint32_t done = 0; done < n; )
	{
		uint32_t k = ( n - done < chunk ) ? n - done : chunk;
		memset( sd_buf, 0x00, k * 512 );
		int r = sd_read( lba + done, k, sd_buf );
		memcpy( first, sd_buf, k * 512 );
		memset( sd_buf, 0xff, k * 512 );
		if( !r ) r = sd_read( lba + done, k, sd_buf );
		if( r ) { printf( "sd read %lu failed %d flags %08lx\n", (unsigned long)( lba + done ), r, (unsigned long)sd.last_flags ); return; }
		for( uint32_t i = 0; i < k * 512; i++ )
			if( first[i] != sd_buf[i] )
			{
				if( first_bad == 0xffffffff ) first_bad = ( lba + done ) * 512 + i;
				bad++; pre1 += first[i] == 0x00; pre2 += sd_buf[i] == 0xff;
			}
		reads += 2;
		done += k;
	}
	printf( "sd check %lu blocks x2, chunk %lu: %lu bytes differ", (unsigned long)n, (unsigned long)chunk, (unsigned long)bad );
	if( bad ) printf( ", first at byte %lu (block %lu + %lu); still prefill: read1 %lu read2 %lu", (unsigned long)first_bad,
	                  (unsigned long)( first_bad / 512 ), (unsigned long)( first_bad % 512 ), (unsigned long)pre1, (unsigned long)pre2 );
	printf( "\n" );
}

// Non-destructive write test: per chunk, save the original blocks, write a pattern (lba/offset-dependent, never the
// same twice), read it back and compare, write the original back and compare again. Times the pattern writes only.
SRAM_BLK( 2 ) static uint8_t sd_save[SD_BUF_BLOCKS * 512];
static void cmd_sdwtest( uint32_t lba, uint32_t n, uint32_t chunk )
{
	static uint32_t seed = 0x1234567;
	if( !chunk || chunk > SD_BUF_BLOCKS ) chunk = SD_BUF_BLOCKS;
	uint32_t bad = 0, restored_bad = 0, wus = 0;
	for( uint32_t done = 0; done < n; )
	{
		uint32_t k = ( n - done < chunk ) ? n - done : chunk, b = lba + done;
		int r = sd_read( b, k, sd_save );
		if( r ) { printf( "save %lu failed %d\n", (unsigned long)b, r ); return; }
		seed = seed * 1103515245u + 12345u;
		for( uint32_t i = 0; i < k * 512; i += 4 ) { uint32_t v = ( b * 512 + i ) ^ seed; memcpy( sd_buf + i, &v, 4 ); }
		uint32_t t0 = SysTick->CNT;
		r = sd_write( b, k, sd_buf );
		wus += ( SysTick->CNT - t0 ) * 1000ull / DELAY_MS_TIME;
		if( r ) { printf( "write %lu+%lu failed %d flags %08lx (original saved, not restored)\n", (unsigned long)b, (unsigned long)k, r, (unsigned long)sd.last_flags ); return; }
		memset( sd_buf, 0x5a, k * 512 );
		if( ( r = sd_read( b, k, sd_buf ) ) ) { printf( "readback %lu failed %d\n", (unsigned long)b, r ); return; }
		for( uint32_t i = 0; i < k * 512; i += 4 )
		{ uint32_t v = ( b * 512 + i ) ^ seed, w; memcpy( &w, sd_buf + i, 4 ); if( v != w ) bad++; }
		if( ( r = sd_write( b, k, sd_save ) ) ) { printf( "RESTORE %lu+%lu failed %d\n", (unsigned long)b, (unsigned long)k, r ); return; }
		memset( sd_buf, 0xa5, k * 512 );
		if( ( r = sd_read( b, k, sd_buf ) ) ) { printf( "restore readback %lu failed %d\n", (unsigned long)b, r ); return; }
		if( memcmp( sd_buf, sd_save, k * 512 ) ) restored_bad++;
		done += k;
	}
	printf( "sd wtest %lu blocks, chunk %lu: %lu words wrong, %lu chunks not restored; pattern writes %lu us = %lu KiB/s\n",
	        (unsigned long)n, (unsigned long)chunk, (unsigned long)bad, (unsigned long)restored_bad, (unsigned long)wus,
	        (unsigned long)( wus ? (uint64_t)n * 512 * 1000000 / 1024 / wus : 0 ) );
}

// E5: sustained writes. Save `win` blocks at lba (<= 256 = 128 KB, kept in dvp_buf), then write `total` blocks in
// chunks of `chunk` cyclically over the window, timing each sd_write: log2 histogram of the per-chunk latency (bin k =
// [2^k, 2^(k+1)) us), min/max/total. Verify the last pass, then restore the window and check the restore.
// E21: FNV-1a of flash words 0..len (RAM code: instruction fetches stay off the flash, only data reads go through it)
RAMFN static uint32_t flash_fnv( uint32_t len )
{
	static volatile uintptr_t base = 0;   // flash at address 0: through a volatile so GCC cannot treat it as a null pointer
	volatile const uint32_t *p = (volatile const uint32_t *)base;
	uint32_t h = 2166136261u;
	for( uint32_t i = 0; i < len / 4; i++ ) h = ( h ^ p[i] ) * 16777619u;
	return h;
}

static void cmd_sdstream( uint32_t lba, uint32_t win, uint32_t chunk, uint32_t total )
{
	uint8_t *save = (uint8_t *)dvp_buf;
	if( !chunk || chunk > SD_BUF_BLOCKS ) chunk = SD_BUF_BLOCKS;
	if( win > 256 || win < chunk || win % chunk ) { printf( "err win\n" ); return; }
	if( sd_read( lba, win / 2, save ) || sd_read( lba + win / 2, win - win / 2, save + win / 2 * 512 ) ) { printf( "save failed\n" ); return; }
	uint32_t hist[24] = { 0 }, mn = 0xffffffff, mx = 0, n = 0, bad = 0, rbad = 0, pass = 0;
	uint64_t sum = 0;
	uint32_t tstart = SysTick->CNT;
	for( uint32_t done = 0; done < total; done += chunk )
	{
		uint32_t off = done % win, b = lba + off;
		pass = done / win;
		for( uint32_t i = 0; i < chunk * 512; i += 4 ) { uint32_t v = ( ( b * 512 + i ) ^ ( pass * 0x9e3779b9u ) ); memcpy( sd_buf + i, &v, 4 ); }
		uint32_t t0 = SysTick->CNT;
		int r = sd_write( b, chunk, sd_buf );
		uint32_t us = ( SysTick->CNT - t0 ) * 1000ull / DELAY_MS_TIME;
		if( r ) { printf( "write %lu failed %d flags %08lx at block %lu (window NOT restored: sdstream again restores nothing)\n", (unsigned long)b, r, (unsigned long)sd.last_flags, (unsigned long)done ); break; }
		n++; sum += us; if( us < mn ) mn = us; if( us > mx ) mx = us;
		int k = 0; while( ( 2u << k ) <= us && k < 23 ) k++;
		hist[k]++;
	}
	uint32_t ttot = ( SysTick->CNT - tstart ) / DELAY_MS_TIME;
	// verify the last full pass (pass value per chunk from its position in the stream)
	uint32_t last = total - 1;
	for( uint32_t off = 0; off < win; off += chunk )
	{
		uint32_t b = lba + off, p = ( off <= last % win ) ? last / win : last / win - 1;
		if( sd_read( b, chunk, sd_buf ) ) { rbad++; continue; }
		for( uint32_t i = 0; i < chunk * 512; i += 4 ) { uint32_t v = ( b * 512 + i ) ^ ( p * 0x9e3779b9u ), w; memcpy( &w, sd_buf + i, 4 ); if( v != w ) bad++; }
	}
	uint32_t rest = 0;
	if( sd_write( lba, win / 2, save ) || sd_write( lba + win / 2, win - win / 2, save + win / 2 * 512 ) ) rest = 0xffffffff;
	else for( uint32_t off = 0; off < win; off += chunk )
		if( sd_read( lba + off, chunk, sd_buf ) || memcmp( sd_buf, save + off * 512, chunk * 512 ) ) rest++;
	printf( "sdstream %lu blocks (%lu MB) chunk %lu over %lu-block window: %lu ms = %lu KB/s; write us min %lu avg %lu max %lu; "
	        "verify words wrong %lu (read fails %lu); restore %s (%lu chunks differ)\n",
	        (unsigned long)total, (unsigned long)( total / 2048 ), (unsigned long)chunk, (unsigned long)win, (unsigned long)ttot,
	        (unsigned long)( ttot ? (uint64_t)total * 512 / ttot : 0 ), (unsigned long)mn, (unsigned long)( n ? sum / n : 0 ),
	        (unsigned long)mx, (unsigned long)bad, (unsigned long)rbad, rest ? "FAILED" : "ok", (unsigned long)rest );
	printf( "sdstream hist (bin: count, bin k = [2^k, 2^k+1) us):" );
	for( int k = 0; k < 24; k++ ) if( hist[k] ) printf( " %d:%lu", k, (unsigned long)hist[k] );
	printf( "\n" );
}

static void cmd_sdbench( uint32_t lba, uint32_t n, uint32_t chunk )
{
	if( !chunk || chunk > SD_BUF_BLOCKS ) chunk = SD_BUF_BLOCKS;
	uint32_t t0 = SysTick->CNT, done = 0;
	while( done < n )
	{
		uint32_t k = ( n - done < chunk ) ? n - done : chunk;
		int r = sd_read( lba + done, k, sd_buf );
		if( r ) { printf( "sd read %lu+%lu failed %d flags %08lx\n", (unsigned long)( lba + done ), (unsigned long)k, r, (unsigned long)sd.last_flags ); return; }
		done += k;
	}
	uint32_t us = ( SysTick->CNT - t0 ) * 1000ull / DELAY_MS_TIME;
	printf( "sd read %lu blocks (%lu KiB) in %lu us = %lu KiB/s, chunk %lu\n", (unsigned long)n, (unsigned long)( n / 2 ),
	        (unsigned long)us, (unsigned long)( us ? (uint64_t)n * 512 * 1000000 / 1024 / us : 0 ), (unsigned long)chunk );
}

// ---------------------------------------------------------------- feature tests (board #1, 2026-12-02)
// Capture bus as wired (docs/pinmap.md, SPEC §5 D55): D0..D9 then PCLK (PB12; PF2 = same net, TIM8_ETR).
static const uint8_t cap_pins[11] = { PE0, PE1, PB13, PE3, PE4, PF14, PE5, PE6, PF4, PF3, PB12 };

static uint16_t cap_read( void )
{
	uint16_t v = 0;
	for( int i = 0; i < 11; i++ ) v |= funDigitalRead( cap_pins[i] ) << i;
	return v;
}

// Count CAP_PCLK edges on PF2 = TIM8_ETR (AF3, DS V1.9) for ms: external clock mode 2, ETR prescaler /8 so the
// input may exceed the timer clock; 16-bit counter extended by polling the update flag.
static uint32_t fcnt( uint32_t ms )
{
	RCC->HB2PCENR |= RCC_HB2Periph_TIM8;
	funPinAF( PF2, 3 );
	funPinMode( PF2, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	TIM8->CTLR1 = 0;
	TIM8->SMCFGR = TIM_ECE | TIM_ETPS_0 | TIM_ETPS_1;   // ECE, ETPS = /8, no filter, rising edge
	TIM8->PSC = 0;
	TIM8->ATRLR = 0xffff;
	TIM8->SWEVGR = 1;   // load PSC
	TIM8->INTFR = 0;
	TIM8->CNT = 0;
	uint32_t wraps = 0, t0 = SysTick->CNT, n = ms * DELAY_MS_TIME;
	TIM8->CTLR1 = TIM_CEN;
	while( SysTick->CNT - t0 < n )
		if( TIM8->INTFR & TIM_UIF ) { TIM8->INTFR = ~TIM_UIF; wraps++; }
	TIM8->CTLR1 = 0;
	uint32_t c = TIM8->CNT;
	if( TIM8->INTFR & TIM_UIF ) { wraps++; }
	return ( ( wraps << 16 ) + c ) * 8;
}

// ADC1, software trigger, one channel (WCH EVT ADC/Internal_Temperature sequence, registers only).
static int adc_cal_bufen;   // 1: enable the ADC input buffer before the calibration (E3 test)
static void adc_init( void )
{
	RCC->HB2PCENR |= RCC_HB2Periph_ADC1;
	RCC->CFGR0 = ( RCC->CFGR0 & ~( RCC_ADCSRC | RCC_ADCPRE ) ) | ( 3u << 14 );   // HCLK source, /8 -> 6 MHz at 48 MHz
	RCC->HB2PRSTR |= RCC_HB2Periph_ADC1;
	RCC->HB2PRSTR &= ~RCC_HB2Periph_ADC1;
	ADC1->CTLR2 = 0x000e0000;   // EXTSEL = SWSTART, right aligned, single
	ADC1->RSQR1 = 0;            // 1 conversion
	ADC1->CTLR2 |= 1;           // ADON
	Delay_Us( 50 );
	ADC1->CTLR2 |= 8; while( ADC1->CTLR2 & 8 ) ;   // reset calibration
	ADC1->SAMPTR1 |= 7u << 27;
	if( adc_cal_bufen ) { ADC1->CTLR1 |= ADC_BUFEN; Delay_Us( 50 ); }
	ADC1->CTLR2 |= 4; while( ADC1->CTLR2 & 4 ) ;   // calibrate
	ADC1->CTLR1 |= ADC_BUFEN;
}

// ADC speed test: continuous conversions of one channel, polled into a buffer (sd_save, 16384 samples max).
// pre = HCLK prescaler code 0..3 (/2 /4 /6 /8), smp = sample-time code 0..7 (1.5 7.5 13.5 28.5 41.5 55.5 71.5 239.5
// cycles; T_conv = smp + 12.5 cycles, RM V1.8 ch. 11), lp = ADC_LP (CTLR2 bit 7, RM: < 2 MS/s).
SRAM_BLK( 2 ) static uint16_t adc_buf[16384];   // 32 KB
static uint32_t adc_n;

// USBHS PLL (480 MHz) from PLLCLK / n = 24 MHz, REFSEL 24 MHz (D84); also done by fsusb.c USBFSSetup.
static void usbhspll_on( void )
{
	if( RCC->CTLR & RCC_USBHS_PLLON ) return;
	RCC->PLLCFGR2 = ( RCC->PLLCFGR2 & ~( RCC_USBHSPLLSRC | RCC_USBHSPLL_REFSEL | RCC_USBHSPLL_IN_DIV ) ) |
	                3 | ( 2 << 2 ) | ( ( RP417_PLL_HZ / 24000000 - 1 ) << 8 );
	RCC->CTLR |= RCC_USBHS_PLLON;
	Delay_Ms( 1 );
}

// ADC kernel clock (D87). HCLK source: ADCPRE (CFGR0 15:14) = /2 /4 /6 /8. USBHS PLL source (ADCSRC, CFGR0 bit 31):
// CFGR0 bits 15:11 = code, ADC clock = 480 MHz / (code + 5); code 1 = /6 = 80 MHz, the RM maximum (WCH EVT ADC_DMA,
// RCC_ADCUSBHSPLLCLKAsSourceConfig). Bits 13:11 are PPRE2 in HCLK mode: restored to their boot value.
static uint32_t cfgr0_ppre2_boot = 0xffffffff;
static void adc_clock( int usbhs, int code )
{
	if( cfgr0_ppre2_boot == 0xffffffff ) cfgr0_ppre2_boot = RCC->CFGR0 & RCC_PPRE2;
	if( usbhs )
	{
		usbhspll_on();
		RCC->CFGR0 = ( RCC->CFGR0 & ~( RCC_PPRE2 | RCC_ADCPRE ) ) | ( (uint32_t)( code & 0x1f ) << 11 ) | RCC_ADCSRC;
	}
	else
		RCC->CFGR0 = ( RCC->CFGR0 & ~( RCC_ADCSRC | RCC_PPRE2 | RCC_ADCPRE ) ) | cfgr0_ppre2_boot | ( (uint32_t)( code & 3 ) << 14 );
}

static void adc_setup( int pre, int smp, int lp, int ch, int usbhs )
{
	RCC->HB2PCENR |= RCC_HB2Periph_ADC1;
	adc_clock( usbhs, usbhs ? 31 : pre );   // USBHS: calibrate at /36 = 13.3 MHz, then switch (as WCH ADC_DMA)
	RCC->HB2PRSTR |= RCC_HB2Periph_ADC1;
	RCC->HB2PRSTR &= ~RCC_HB2Periph_ADC1;
	ADC1->CTLR2 = 0x000e0000 | ( lp ? 0x80 : 0 );
	ADC1->RSQR1 = 0;
	ADC1->CTLR2 |= 1;
	Delay_Us( 50 );
	ADC1->SAMPTR1 = 0x3fffffff; ADC1->SAMPTR2 = 0x3fffffff;   // longest sample time for calibration (>= 1 us)
	ADC1->CTLR2 |= 8; while( ADC1->CTLR2 & 8 ) ;
	ADC1->CTLR2 |= 4; while( ADC1->CTLR2 & 4 ) ;
	ADC1->CTLR1 |= ADC_BUFEN;
	if( usbhs ) adc_clock( 1, pre );
	if( ch > 9 ) ADC1->SAMPTR1 = (uint32_t)( smp & 7 ) << ( 3 * ( ch - 10 ) );
	else ADC1->SAMPTR2 = (uint32_t)( smp & 7 ) << ( 3 * ch );
	ADC1->RSQR3 = ch;
}

// E12 (D89): dual-ADC fast alternating mode (RM V1.8 §11.2.7, ADC1 CTLR1 DUALMOD = 0111): ADC2 converts on the trigger,
// ADC1 7 ADC clocks later; with CONT both repeat every T_conv = smp + 12.5 cycles. ADC1's DMA moves 32-bit words
// (ADC2 in bits 31:16 = the earlier sample, ADC1 in 15:0). T_conv = 14 (smp 1.5) gives even 7-clock spacing:
// 80 MHz / 7 = 11.43 MS/s. flags: 2 = input buffers off, 4 = AUX fast sample times, 8 = USBHS PLL clock (pre = code).
static void adc_cal_one( ADC_TypeDef *a, int ch, int smp, int flags )
{
	a->CTLR1 = 0;
	a->CTLR2 = 0x000e0000;   // EXTSEL = SWSTART, EXTTRIG off for now
	a->RSQR1 = 0;
	a->CTLR2 |= 1;
	Delay_Us( 50 );
	a->SAMPTR1 = 0x3fffffff; a->SAMPTR2 = 0x3fffffff;
	a->CTLR2 |= 8; while( a->CTLR2 & 8 ) ;
	a->CTLR2 |= 4; while( a->CTLR2 & 4 ) ;
	a->CTLR1 |= ADC_BUFEN;
	if( flags & 2 ) a->CTLR1 &= ~ADC_BUFEN;
	if( flags & 4 ) a->AUX |= 1u << ch; else a->AUX &= ~( 1u << ch );
	a->SAMPTR1 = 0; a->SAMPTR2 = 0;
	if( ch > 9 ) a->SAMPTR1 = (uint32_t)( smp & 7 ) << ( 3 * ( ch - 10 ) );
	else a->SAMPTR2 = (uint32_t)( smp & 7 ) << ( 3 * ch );
	a->RSQR3 = ch;
}

static void cmd_adcdual( int ch, int pre, int smp, uint32_t n, int flags )
{
	if( n > 16384 ) n = 16384;
	n &= ~1u;
	if( ch == 4 || ch == 5 ) funPinMode( ch == 4 ? PA4 : PA5, GPIO_CNF_IN_ANALOG, GPIO_Speed_10MHz );
	RCC->HB2PCENR |= RCC_HB2Periph_ADC1 | RCC_HB2Periph_ADC2;
	adc_clock( flags & 8, ( flags & 8 ) ? 31 : pre );
	RCC->HB2PRSTR |= RCC_HB2Periph_ADC1 | RCC_HB2Periph_ADC2;
	RCC->HB2PRSTR &= ~( RCC_HB2Periph_ADC1 | RCC_HB2Periph_ADC2 );
	adc_cal_one( ADC1, ch, smp, flags );
	adc_cal_one( ADC2, ch, smp, flags );
	if( flags & 8 ) adc_clock( 1, pre );
	ADC1->CTLR1 = ( ADC1->CTLR1 & ~( 0xfu << 16 ) ) | ( 7u << 16 );   // DUALMOD = fast alternating
	RCC->HBPCENR |= RCC_HBPeriph_DMA1;
	DMA1_Channel1->CFGR = 0;
	DMAMUX->CFGR0_3 = ( DMAMUX->CFGR0_3 & ~0x7fu ) | ( 0x78u - 1 );
	DMA1_Channel1->PADDR = (uint32_t)&ADC1->RDATAR;
	DMA1_Channel1->MADDR = (uint32_t)adc_buf;
	DMA1_Channel1->CNTR = n / 2;
	DMA1->INTFCR = 0xf;
	DMA1_Channel1->CFGR = 0x3000 | 0x0800 | 0x0200 | 0x0080 | 1;   // very high, 32/32 bit, MINC, EN
	ADC2->CTLR2 |= 2 | 0x00100000;   // CONT, EXTTRIG (software trigger) on the slave
	ADC1->CTLR2 |= 0x100 | 2 | 0x00100000;   // DMA, CONT, EXTTRIG
	ADC1->STATR = 0; ADC2->STATR = 0;
	uint32_t t0 = SysTick->CNT;
	ADC1->CTLR2 |= 0x00400000;   // SWSTART
	while( !( DMA1->INTFR & 2 ) ) if( SysTick->CNT - t0 > 500 * DELAY_MS_TIME ) { printf( "dma timeout cntr %lu\n", (unsigned long)DMA1_Channel1->CNTR ); break; }
	uint32_t ticks = SysTick->CNT - t0;
	ADC1->CTLR2 &= ~( 0x100 | 2 ); ADC2->CTLR2 &= ~2;
	DMA1_Channel1->CFGR = 0;
	ADC1->CTLR1 &= ~( 0xfu << 16 );
	// word i = [ADC2 | ADC1] -> samples 2i (ADC2, earlier) and 2i+1 (ADC1): swap the halfwords in place
	uint32_t s1 = 0, s2 = 0;
	for( uint32_t i = 0; i < n; i += 2 ) { uint16_t lo = adc_buf[i]; adc_buf[i] = adc_buf[i + 1]; adc_buf[i + 1] = lo; s2 += adc_buf[i]; s1 += lo; }
	adc_n = n;
	uint32_t mn = 0xffff, mx = 0;
	for( uint32_t i = 0; i < n; i++ ) { uint16_t v = adc_buf[i]; if( v < mn ) mn = v; if( v > mx ) mx = v; }
	uint32_t thr = ( mn + mx ) / 2, rises = 0, first = 0, last = 0;
	for( uint32_t i = 1; i < n; i++ )
		if( adc_buf[i - 1] < thr && adc_buf[i] >= thr ) { if( !rises ) first = i; last = i; rises++; }
	uint32_t us100 = ticks * 100 * 1000ull / DELAY_MS_TIME;
	printf( "adcdual ch %d pre /%d%s smp %d fl %d n %lu: %lu.%02lu us -> %lu S/s; min %lu max %lu mean adc1 %lu adc2 %lu; rises %lu, "
	        "samples/period x100 %lu\n", ch, ( flags & 8 ) ? pre + 5 : 2 * ( pre + 1 ), ( flags & 8 ) ? " usbhs" : "", smp, flags,
	        (unsigned long)n, (unsigned long)( us100 / 100 ), (unsigned long)( us100 % 100 ),
	        (unsigned long)( us100 ? (uint64_t)n * 100000000ull / us100 : 0 ), (unsigned long)mn, (unsigned long)mx,
	        (unsigned long)( s1 / ( n / 2 ) ), (unsigned long)( s2 / ( n / 2 ) ), (unsigned long)rises,
	        (unsigned long)( rises > 1 ? ( last - first ) * 100 / ( rises - 1 ) : 0 ) );
}

// CPU polling of ADC1 in continuous mode (E16: RAMFN = from RAM unless RP417_RAMLOOPS=0). Returns SysTick ticks for
// n samples; *ovr counts samples where the next EOC was already set when the loop came back (the CPU is the limit).
RAMFN static uint32_t adc_poll( uint32_t n, uint32_t *ovr )
{
	volatile uint32_t *st = &ADC1->STATR, *dr = &ADC1->RDATAR;
	uint32_t o = 0;
	ADC1->CTLR2 |= 2;   // CONT
	ADC1->STATR = 0;
	ADC1->CTLR2 |= 0x00500000;
	while( !( *st & 2 ) ) ;
	(void)*dr;
	uint32_t t0 = SysTick->CNT;
	for( uint32_t i = 0; i < n; i++ )
	{
		while( !( *st & 2 ) ) ;
		adc_buf[i] = *dr;   // reading RDATAR clears EOC
		if( *st & 2 ) o++;
	}
	uint32_t ticks = SysTick->CNT - t0;
	ADC1->CTLR2 &= ~2;
	*ovr = o;
	return ticks;
}

// flags: bit0 = DMA (else CPU polling), bit1 = input buffer off (WCH ADC_DMA example: off for speed),
//        bit2 = AUX fast sample times (ADC_SMP_SEL: smp 4..7 -> 2.5/3.5/... cycles, RM V1.8 SAMPTR)
//        bit3 = ADC clock from the USBHS PLL: pre = code, 480 MHz / (code + 5) (D87; 1 -> 80 MHz)
static void cmd_adcrun( int ch, int pre, int smp, uint32_t n, int lp, int flags )
{
	if( n > 16384 ) n = 16384;
	if( ch == 4 || ch == 5 ) funPinMode( ch == 4 ? PA4 : PA5, GPIO_CNF_IN_ANALOG, GPIO_Speed_10MHz );
	adc_setup( pre, smp, lp, ch, flags & 8 );
	if( flags & 2 ) ADC1->CTLR1 &= ~ADC_BUFEN;
	if( flags & 4 ) ADC1->AUX |= 1u << ch; else ADC1->AUX &= ~( 1u << ch );
	uint32_t ovr = 0, t0, ticks;
	if( flags & 1 )
	{
		RCC->HBPCENR |= RCC_HBPeriph_DMA1;
		DMA1_Channel1->CFGR = 0;
		DMAMUX->CFGR0_3 = ( DMAMUX->CFGR0_3 & ~0x7fu ) | ( 0x78u - 1 );   // DMA1 ch1 <- request 120 = ADC1 (RM V1.8 DMAMUX table; field 0 = channel 1)
		DMA1_Channel1->PADDR = (uint32_t)&ADC1->RDATAR;
		DMA1_Channel1->MADDR = (uint32_t)adc_buf;
		DMA1_Channel1->CNTR = n;
		DMA1->INTFCR = 0xf;
		DMA1_Channel1->CFGR = 0x3000 | 0x0400 | 0x0100 | 0x0080 | 1;   // very high, 16/16 bit, MINC, EN
		ADC1->CTLR2 |= 0x100 | 2;   // DMA, CONT
		ADC1->STATR = 0;
		t0 = SysTick->CNT;
		ADC1->CTLR2 |= 0x00500000;
		while( !( DMA1->INTFR & 2 ) ) if( SysTick->CNT - t0 > 500 * DELAY_MS_TIME ) { printf( "dma timeout cntr %lu\n", (unsigned long)DMA1_Channel1->CNTR ); break; }
		ticks = SysTick->CNT - t0;
		ADC1->CTLR2 &= ~( 0x100 | 2 );
		DMA1_Channel1->CFGR = 0;
		ovr = ( ADC1->STATR >> 5 ) & 1;   // OVR flag if the H417 has one (bit 5 on V30x-style STATR? to verify)
	}
	else
	{
		ticks = adc_poll( n, &ovr );
	}
	adc_n = n;
	uint32_t mn = 0xffff, mx = 0, sum = 0;
	for( uint32_t i = 0; i < n; i++ ) { uint16_t v = adc_buf[i]; sum += v; if( v < mn ) mn = v; if( v > mx ) mx = v; }
	uint32_t thr = ( mn + mx ) / 2, rises = 0, first = 0, last = 0;
	for( uint32_t i = 1; i < n; i++ )
		if( adc_buf[i - 1] < thr && adc_buf[i] >= thr ) { if( !rises ) first = i; last = i; rises++; }
	uint32_t us100 = ticks * 100 * 1000ull / DELAY_MS_TIME;   // 0.01 us
	printf( "adcrun ch %d pre /%d%s smp %d lp %d fl %d n %lu: %lu.%02lu us -> %lu S/s; min %lu max %lu mean %lu; rises %lu, "
	        "samples/period x100 %lu; late %lu\n", ch, ( flags & 8 ) ? pre + 5 : 2 * ( pre + 1 ), ( flags & 8 ) ? " usbhs" : "",
	        smp, lp, flags, (unsigned long)n,
	        (unsigned long)( us100 / 100 ), (unsigned long)( us100 % 100 ),
	        (unsigned long)( us100 ? (uint64_t)n * 100000000ull / us100 : 0 ), (unsigned long)mn, (unsigned long)mx,
	        (unsigned long)( sum / n ), (unsigned long)rises,
	        (unsigned long)( rises > 1 ? ( last - first ) * 100 / ( rises - 1 ) : 0 ), (unsigned long)ovr );
}

// HSADC (RM V1.8 ch. 12): clock = PLL_CLK / (div + 1) (HSADCSRC = PLL_CLK = 192 MHz on rev A), T_conv = 5 clocks,
// 10-bit result, DMA straight into memory (ADDR0, DMA_LEN samples, 16-bit). Channels 0..3 = PC0..PC3 on QFN88.
// Max clock 100 MHz / 20 MS/s (DS V1.9): div 1 = 96 MHz is the fastest in-spec setting; div 0 = 192 MHz is out of spec.
static void cmd_hsrun( int ch, int div, uint32_t n )
{
	if( n > 16384 ) n = 16384;
	if( ch <= 3 && ch != 2 ) funPinMode( PC0 + ch, GPIO_CNF_IN_ANALOG, GPIO_Speed_10MHz );   // PC2 = LED: leave as is
	RCC->HB2PCENR |= 0x00000002;   // RCC_HB2Periph_HSADC
	RCC->CFGR2 &= ~( 3u << 28 );   // HSADCSRC = PLL_CLK
	HSADC->CFGR = 0;
	Delay_Us( 20 );
	HSADC->ADDR0 = (uint32_t)adc_buf;
	HSADC->CTLR2 = 0;
	HSADC->STATR = 0xffffffff & ~0u;   // clear flags (write-0-to-clear per lib: STATR = ~flag)
	HSADC->STATR = 0;
	HSADC->CFGR = ( (uint32_t)( n - 1 ) << 16 ) | ( (uint32_t)( div & 0x3f ) << 8 ) | ( (uint32_t)( ch & 7 ) << 2 ) |
	              HSADC_DMAEN | HSADC_EN;   // 16-bit data, first conversion 8 cycles, no burst, no ping-pong
	Delay_Us( 20 );   // t_STAB
	uint32_t t0 = SysTick->CNT, to = 0;
	HSADC->CTLR1 = HSADC_START;
	while( !( HSADC->STATR & HSADC_DMAIF ) ) if( SysTick->CNT - t0 > 200 * DELAY_MS_TIME ) { to = 1; break; }
	uint32_t ticks = SysTick->CNT - t0, st = HSADC->STATR;
	HSADC->CTLR1 = 0;
	HSADC->CFGR = 0;
	adc_n = n;
	uint32_t mn = 0xffff, mx = 0, sum = 0, got = 0;
	for( uint32_t i = 0; i < n; i++ ) { uint16_t v = adc_buf[i] & 0x3ff; adc_buf[i] = v; sum += v; if( v < mn ) mn = v; if( v > mx ) mx = v; got++; }
	uint32_t us100 = ticks * 100 * 1000ull / DELAY_MS_TIME;
	printf( "hsrun ch %d div %d (%lu MHz) n %lu: %s%lu.%02lu us -> %lu S/s; min %lu max %lu mean %lu; statr %03lx\n", ch, div,
	        (unsigned long)( RP417_PLL_HZ / 1000000 / ( div + 1 ) ), (unsigned long)n, to ? "TIMEOUT " : "", (unsigned long)( us100 / 100 ),
	        (unsigned long)( us100 % 100 ), (unsigned long)( us100 ? (uint64_t)n * 100000000ull / us100 : 0 ), (unsigned long)mn,
	        (unsigned long)mx, (unsigned long)( sum / n ), (unsigned long)st );
}

// E1: capture nchunks x chunk samples from the DVP and check the counter sequence (+1 mod 1024 every sample).
static void cmd_dvpcap( uint32_t chunk, uint32_t nchunks, uint32_t tmo )
{
	for( uint32_t i = 0; i < DVP_BUF_SAMPLES; i++ ) dvp_buf[i] = 0xffff;   // sentinel: never a 10-bit value
	uint32_t ev = 0, fl = 0, us = 0;
	int r = dvp_capture( chunk, nchunks, tmo, &ev, &fl, &us );
	uint32_t n = chunk * nchunks, bad = 0, sent = 0, hi = 0, first = 0xffffffff, bnd = 0;
	for( uint32_t i = 0; i < n; i++ )
	{
		uint16_t v = dvp_buf[i];
		if( v == 0xffff ) { sent++; continue; }
		if( v > 0x3ff ) hi++;
		if( i && dvp_buf[i - 1] != 0xffff && ( ( v - dvp_buf[i - 1] ) & 0x3ff ) != 1 )
		{
			bad++;
			if( first == 0xffffffff ) first = i;
			if( i % chunk == 0 ) bnd++;
		}
	}
	printf( "dvpcap %s chunk %lu x %lu: events %lu ifr|st %04lx; %lu samples in %lu us (%lu chunks) = %lu S/s; "
	        "steps!=1: %lu (at chunk boundaries %lu), first at %ld; unwritten %lu; >10bit %lu\n",
	        r ? "TIMEOUT" : "ok", (unsigned long)chunk, (unsigned long)nchunks, (unsigned long)ev, (unsigned long)fl,
	        (unsigned long)n, (unsigned long)us, (unsigned long)( ev ? ev - 1 : 0 ),
	        (unsigned long)( us ? (uint64_t)( ev - 1 ) * chunk * 1000000ull / us : 0 ), (unsigned long)bad,
	        (unsigned long)bnd, (long)( first == 0xffffffff ? -1 : (long)first ), (unsigned long)sent, (unsigned long)hi );
	adc_n = 0;
}

static uint16_t adc_read_raw( int ch )   // no sample-time change
{
	ADC1->RSQR3 = ch;
	ADC1->STATR = 0;
	ADC1->CTLR2 |= 0x00500000;
	uint32_t t0 = SysTick->CNT;
	while( !( ADC1->STATR & 2 ) ) if( SysTick->CNT - t0 > 10 * DELAY_MS_TIME ) return 0xffff;
	return ADC1->RDATAR;
}

static uint16_t adc_read( int ch )
{
	if( ch > 9 ) ADC1->SAMPTR1 = ( ADC1->SAMPTR1 & ~( 7u << ( 3 * ( ch - 10 ) ) ) ) | ( 5u << ( 3 * ( ch - 10 ) ) );
	else ADC1->SAMPTR2 = ( ADC1->SAMPTR2 & ~( 7u << ( 3 * ch ) ) ) | ( 5u << ( 3 * ch ) );
	ADC1->RSQR3 = ch;
	ADC1->STATR = 0;
	ADC1->CTLR2 |= 0x00500000;   // EXTTRIG | SWSTART
	uint32_t t0 = SysTick->CNT;
	while( !( ADC1->STATR & 2 ) ) if( SysTick->CNT - t0 > 10 * DELAY_MS_TIME ) return 0xffff;   // EOC
	return ADC1->RDATAR;
}

// ---- E3: DAC1 (PA4) / DAC2 (PA5) -> ADC_IN4 / ADC_IN5 loopback (DS V1.9 Table 2-2-3). The RP HSYNC/VSYNC lines on
// the same nets must be high-Z (RP `hv off`). Software trigger off: the output follows DHR one APB clock later.
static void dac_set( int ch, uint16_t code, int boff )
{
	RCC->HB1PCENR |= RCC_HB1Periph_DAC;
	funPinMode( ch == 1 ? PA4 : PA5, GPIO_CNF_IN_ANALOG, GPIO_Speed_10MHz );
	uint32_t sh = ch == 1 ? 0 : 16;
	DAC->CTLR = ( DAC->CTLR & ~( 0xffffu << sh ) ) | ( ( 1u | ( boff ? 2u : 0 ) ) << sh );
	if( ch == 1 ) DAC->R12BDHR1 = code & 0xfff; else DAC->R12BDHR2 = code & 0xfff;
}

static void dac_off( void )
{
	DAC->CTLR = 0;
	funPinMode( PA4, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	funPinMode( PA5, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
}

// Ramp DAC ch over 0..4095 in steps of step, read the paired ADC channel avg times after settle_us; the sums go to
// adc_buf (adcdump), the other DAC channel is off. Returns the number of points.
static uint32_t dac_ramp( int ch, uint32_t step, uint32_t avg, int boff, uint32_t settle_us, int smp )
{
	adc_init();
	int ach = ch == 1 ? 4 : 5;
	ADC1->SAMPTR2 = ( ADC1->SAMPTR2 & ~( 7u << ( 3 * ach ) ) ) | ( (uint32_t)smp << ( 3 * ach ) );
	uint32_t n = 0;
	for( uint32_t code = 0; code < 4096 && n < 16384; code += step )
	{
		dac_set( ch, code, boff );
		Delay_Us( settle_us );
		uint32_t s = 0;
		for( uint32_t i = 0; i < avg; i++ )
		{
			ADC1->RSQR3 = ach;
			ADC1->STATR = 0;
			ADC1->CTLR2 |= 0x00500000;
			while( !( ADC1->STATR & 2 ) ) ;
			s += ADC1->RDATAR;
		}
		adc_buf[n++] = s > 0xffff ? 0xffff : s;
	}
	adc_n = n;
	return n;
}

// ---- E4: internal temperature sensor (ADC_IN16) and VREFINT (ADC_IN17), TSVREFE = CTLR2 bit 23 (RM V1.8 §11.2.6).
// DS V1.9: V25 1.34/1.40/1.46 V, Avg_Slope 3.8/4.3/4.8 mV/°C (negative), ±12 °C; VREFINT 1.17/1.21/1.24 V (Table 3-5).
// Sampling >= 17.1 us recommended: 239.5 cycles at 6 MHz = 40 us. Returns sums of n samples.
static void ts_read( uint32_t n, uint32_t *ts, uint32_t *vr )
{
	adc_init();
	ADC1->CTLR2 |= 1u << 23;
	Delay_Us( 100 );
	ADC1->SAMPTR1 |= ( 7u << 18 ) | ( 7u << 21 );   // ch16, ch17: 239.5 cycles
	*ts = *vr = 0;
	for( uint32_t i = 0; i < n; i++ )
	{
		*ts += adc_read_raw( 16 );
		*vr += adc_read_raw( 17 );
	}
}

// ---------------------------------------------------------------- commands (fw/PROTOCOL.md)
static void cmd_help( void )
{
	printf( "ping | ver | clk | rcc | led <0-7|hb> | mco <off|sys|hsi|hse|pll2> |\n"
	        "lin | lout <hex> | lz | sync | mark <0|1|z> | sd | help |\n"
	        "sdinit | sdcid | sdrd <lba> | sdcheck <lba> <n> [chunk] | sdbench <lba> <n> [chunk] | sdwtest <lba> <n> [chunk] | sdclk <hi|lo> <div> | sdcmd | sdctl   (hex)\n" );
}

static void handle_line( char *line )
{
	char *cmd = next_word( &line );
	char *arg = next_word( &line );
	if( !cmd ) return;

	if( !strcmp( cmd, "ping" ) ) printf( "pong\n" );
	else if( !strcmp( cmd, "ver" ) ) printf( "rp417-ch32 " FW_VERSION " " __DATE__ " " __TIME__ " hse %lu pll x%d = %lu hpre %d v5f %lu fpre %d hclk %lu flash actlr %lx ramloops %d sys_cfgr0 %lx\n",
	                                          (unsigned long)RP417_HSE_HZ, RP417_PLL_MUL, (unsigned long)RP417_PLL_HZ, RP417_HPRE,
	                                          (unsigned long)RP417_V5F_HZ, RP417_FPRE, (unsigned long)FUNCONF_SYSTEM_CORE_CLOCK,
	                                          (unsigned long)FLASH->ACTLR, RP417_RAMLOOPS, (unsigned long)*(volatile uint32_t *)0x5003C000 );
	else if( !strcmp( cmd, "clk" ) )
		printf( "sysclk %lu hse %lu cfgr0 %08lx\n", (unsigned long)FUNCONF_SYSTEM_CORE_CLOCK,
		        (unsigned long)HSE_VALUE, (unsigned long)RCC->CFGR0 );
	else if( !strcmp( cmd, "led" ) )
	{
		if( !arg ) { printf( "err arg\n" ); return; }
		led_override = strcmp( arg, "hb" ) ? ( parse_hex( arg ) & 7 ) : 0xff;
		if( led_override != 0xff ) led_set( led_override );
	}
	else if( !strcmp( cmd, "mco" ) )
	{
		if( !arg || mco_set( arg ) ) { printf( "err arg\n" ); return; }
	}
	else if( !strcmp( cmd, "usbsspll" ) )
	{
		// E7a: USBSS_PLL off, or on with RCC_PLLCFGR2 USBSSPLL_REFSEL = <0..7> (20/24/25/30/32/40/60/80 MHz, RM V1.8; the
		// reference is HSE). Lock flag reported; measure the output with `mco ss2` + RP `freq 34` (= USBSS_PLL / 2).
		if( !arg ) { printf( "err arg\n" ); return; }
		RCC->CTLR &= ~RCC_USBSS_PLLON;
		for( volatile int i = 0; i < 1000; i++ );
		if( !strcmp( arg, "off" ) ) { printf( "usbsspll off\n" ); return; }
		uint32_t r = parse_hex( arg ) & 7, n = 0;
		RCC->PLLCFGR2 = ( RCC->PLLCFGR2 & ~RCC_USBSSPLL_REFSEL ) | ( r << 4 );
		RCC->CTLR |= RCC_USBSS_PLLON;
		while( !( RCC->CTLR & RCC_USBSS_PLLRDY ) && ++n < 20000000u );
		printf( "usbsspll refsel %lu: %s after %lu polls, pllcfgr2 %08lx\n", (unsigned long)r,
		        ( RCC->CTLR & RCC_USBSS_PLLRDY ) ? "locked" : "no lock", (unsigned long)n, (unsigned long)RCC->PLLCFGR2 );
	}
	else if( !strcmp( cmd, "lin" ) ) printf( "logic %02x\n", logic_in() );
	else if( !strcmp( cmd, "lout" ) )
	{
		if( !arg ) { printf( "err arg\n" ); return; }
		logic_out( parse_hex( arg ) );
	}
	else if( !strcmp( cmd, "lz" ) ) logic_hiz();
	else if( !strcmp( cmd, "sync" ) )
		printf( "hsync %d vsync %d\n", funDigitalRead( PIN_HSYNC ), funDigitalRead( PIN_VSYNC ) );
	else if( !strcmp( cmd, "mark" ) )
	{
		if( !arg ) { printf( "err arg\n" ); return; }
		if( arg[0] == 'z' ) funPinMode( PIN_MARK, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
		else
		{
			funDigitalWrite( PIN_MARK, arg[0] == '1' );
			funPinMode( PIN_MARK, GPIO_CNF_OUT_PP, GPIO_Speed_50MHz );
		}
	}
	else if( !strcmp( cmd, "sd" ) ) printf( "sd_cd %d\n", funDigitalRead( PIN_SD_CD ) );
	else if( !strcmp( cmd, "rcc" ) )
		printf( "ctlr %08lx cfgr0 %08lx pllcfgr %08lx cfgr2 %08lx pllcfgr2 %08lx\n", (unsigned long)RCC->CTLR,
		        (unsigned long)RCC->CFGR0, (unsigned long)RCC->PLLCFGR, (unsigned long)RCC->CFGR2,
		        (unsigned long)RCC->PLLCFGR2 );
	else if( !strcmp( cmd, "sdinit" ) )
	{
		// SD_CD (PD0, 47 k pull-up): 0 = card in, 1 = no card (measured on board #1, 2026-12-02)
		// sdinit [flush]: flush 0 skips the throw-away read at the end of sd_init (E18), any later sdinit keeps the last value
		if( arg ) sd_init_flush = parse_hex( arg ) != 0;
		if( funDigitalRead( PIN_SD_CD ) ) printf( "sd no card (sd_cd 1)\n" );
		else sd_print_init( sd_init() );
	}
	else if( !strcmp( cmd, "sdcid" ) )
		printf( "cid %08lx %08lx %08lx %08lx\ncsd %08lx %08lx %08lx %08lx\n", (unsigned long)sd.cid[3],
		        (unsigned long)sd.cid[2], (unsigned long)sd.cid[1], (unsigned long)sd.cid[0], (unsigned long)sd.csd[3],
		        (unsigned long)sd.csd[2], (unsigned long)sd.csd[1], (unsigned long)sd.csd[0] );
	else if( !strcmp( cmd, "dvpv5frun" ) )
	{
		// dvpv5frun <chunk> <ms> (hex), E23 (D102): the V5F re-arms the DVP ring and checks every chunk; the V3F is free and
		// runs its RAM ALU loop meanwhile: v3f free % = loops done during the stream vs the same loops with no stream.
		char *a2 = next_word( &line );
		uint32_t chunk = arg ? parse_hex( arg ) : 0x400, ms = a2 ? parse_hex( a2 ) : 0x3e8, w, loops, stuck;
		if( v5f_mb.magic != V5F_MAGIC ) { printf( "err v5f not started\n" ); return; }
		uint32_t t0 = SysTick->CNT;
		static volatile uint32_t sink, n2000 = 0x2000;
		// volatile argument: with a constant one GCC merged the 16 calls into one (pure function), E23b
		for( int i = 0; i < 16; i++ ) sink += v5f_bench_alu_ram( n2000 );
		uint32_t ref_us = (uint32_t)( (uint64_t)( SysTick->CNT - t0 ) * 1000ull / DELAY_MS_TIME );   // 16 loops, no stream
		uint32_t k = dvp_ring_v5f( chunk, ms, &w, &loops, &stuck );
		uint64_t span = v5f_mb.dvp_span, hz = RP417_V5F_HZ;
		uint32_t free10 = ref_us ? (uint32_t)( (uint64_t)loops * ref_us * 1000ull / 16u / ( (uint64_t)ms * 1000u ) ) : 0;
		printf( "dvpv5frun chunk %lu %lu ms: chunks %lu = %lu samples (%lu S/s), ifr %02lx, waited %lu ms; v5f %s bad samples %lu (first %ld), "
		        "busy %lu.%lu %%; v3f free %lu.%lu %% (%lu loops, ref %lu us per 16)\n",
		        (unsigned long)chunk, (unsigned long)ms, (unsigned long)k, (unsigned long)( k * chunk ),
		        (unsigned long)( span ? (uint64_t)( k - 1 ) * chunk * hz / span : 0 ), (unsigned long)v5f_mb.result, (unsigned long)w,
		        stuck ? "STUCK" : "done", (unsigned long)v5f_mb.chk_bad,
		        (long)( v5f_mb.chk_first == 0xffffffffu ? -1 : (long)v5f_mb.chk_first ),
		        (unsigned long)( span ? (uint64_t)v5f_mb.chk_busy * 1000u / span / 10u : 0 ), (unsigned long)( span ? (uint64_t)v5f_mb.chk_busy * 1000u / span % 10u : 0 ),
		        (unsigned long)( free10 / 10u ), (unsigned long)( free10 % 10u ), (unsigned long)loops, (unsigned long)ref_us );
	}
	else if( !strcmp( cmd, "sdfirst" ) )
	{
		// sdfirst <lba> <d1 us> <d2 us> [rounds] (hex), E24 (D101): per round sd_init without the throw-away read, then
		// the first read with delay knobs (d1 before CMD17 with the DMA armed, d2 after its response) into sd_buf+64,
		// guards of 64 bytes 0xEE on both sides; second read (no delays) into sd_buf+1024 as reference. Read-only.
		// E24b: optional <pos> <d3 us>: delay at a position before BLOCK_CFG (sd.c SD_DBG: 1..4)
		char *a2 = next_word( &line ), *a3 = next_word( &line ), *a4 = next_word( &line ), *a5 = next_word( &line ), *a6 = next_word( &line );
		uint32_t lba = arg ? parse_hex( arg ) : 0, rounds = a4 ? parse_hex( a4 ) : 1, nbad = 0;
		uint8_t *g = sd_buf, *b1 = sd_buf + 64, *b2 = sd_buf + 1024;
		for( uint32_t r = 0; r < rounds; r++ )
		{
			int fl = sd_init_flush; sd_init_flush = 0; int ie = sd_init(); sd_init_flush = fl;
			if( ie ) { printf( "init failed %d\n", ie ); return; }
			uint32_t p3 = a5 ? parse_hex( a5 ) : 0, d3 = a6 ? parse_hex( a6 ) : 0;   // E24c: 5 = before the prefill, 6 = after it
			// E24d: 7 / 8 = read SDMMC CLK_DIV / STATUS once right after sd_init, 9 = print a line (as `sdinit` does), then d3 us
			static volatile uint32_t rd;
			if( p3 == 7 ) rd = SDMMC->CLK_DIV;
			if( p3 == 8 ) rd = SDMMC->STATUS;
			if( p3 == 9 ) printf( "init done\n" );
			if( p3 >= 5 && p3 != 6 ) Delay_Us( d3 );
			memset( g, 0xee, 64 + 512 + 64 ); memset( b2, 0x55, 512 );
			if( p3 == 6 ) Delay_Us( d3 );
			sd_dbg_d1 = a2 ? parse_hex( a2 ) : 0; sd_dbg_d2 = a3 ? parse_hex( a3 ) : 0;
			sd_dbg_p3 = p3; sd_dbg_d3 = d3;
			int e1 = sd_read( lba, 1, b1 );
			sd_dbg_d1 = sd_dbg_d2 = sd_dbg_d3 = sd_dbg_p3 = 0;
			int e2 = sd_read( lba, 1, b2 );
			uint32_t nd = 0, f0 = 0xffff, l0 = 0, gb = 0, ga = 0, gfirst = 0xffff;
			for( uint32_t i = 0; i < 512; i++ ) if( b1[i] != b2[i] ) { if( !nd ) f0 = i; l0 = i; nd++; }
			for( uint32_t i = 0; i < 64; i++ ) { if( g[i] != 0xee ) { gb++; if( gfirst == 0xffff ) gfirst = i; } if( b1[512 + i] != 0xee ) ga++; }
			if( nd || gb || ga || e1 || e2 ) nbad++;
			if( nd || gb || ga || e1 || e2 || r == 0 )
				printf( "round %lu: e %d/%d, %lu bytes differ (%lx..%lx), guard before %lu (first at -%lu), after %lu; first word read %02x%02x%02x%02x ref %02x%02x%02x%02x\n",
				        (unsigned long)r, e1, e2, (unsigned long)nd, (unsigned long)f0, (unsigned long)l0, (unsigned long)gb,
				        (unsigned long)( gfirst == 0xffff ? 0 : 64 - gfirst ), (unsigned long)ga, b1[0], b1[1], b1[2], b1[3], b2[0], b2[1], b2[2], b2[3] );
		}
		printf( "sdfirst lba %lu d1 %lu us d2 %lu us pos %lu d3 %lu us: %lu of %lu first reads wrong\n", (unsigned long)lba,
		        (unsigned long)( a2 ? parse_hex( a2 ) : 0 ), (unsigned long)( a3 ? parse_hex( a3 ) : 0 ),
		        (unsigned long)( a5 ? parse_hex( a5 ) : 0 ), (unsigned long)( a6 ? parse_hex( a6 ) : 0 ), (unsigned long)nbad, (unsigned long)rounds );
		sd_init();   // leave the card initialised the normal way (with the throw-away read)
	}
	else if( !strcmp( cmd, "sdwfirst" ) )
	{
		// sdwfirst <lba> [rounds] [nblk] (hex): per round save the blocks, sd_init without the throw-away read, then a
		// pattern write of nblk blocks as the FIRST transfer after init, read back and compare, write the original
		// back and verify. Refuses anything outside the scratch window LBA 0x400..0x7ff (the card's FAT32 starts at 0x800).
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		uint32_t lba = arg ? parse_hex( arg ) : 0x400, rounds = a2 ? parse_hex( a2 ) : 1, nb = a3 ? parse_hex( a3 ) : 1;
		if( lba < 0x400 || !nb || nb > SD_BUF_BLOCKS || lba + nb > 0x800 ) { printf( "err lba/n outside 0x400..0x7ff\n" ); return; }
		uint32_t nbad = 0, words = 0, f0 = 0xffff, nrest = 0;
		for( uint32_t r = 0; r < rounds; r++ )
		{
			int ie = sd_init(), e;
			if( ie ) { printf( "init failed %d\n", ie ); return; }
			if( ( e = sd_read( lba, nb, sd_save ) ) ) { printf( "save failed %d\n", e ); return; }
			int fl = sd_init_flush; sd_init_flush = 0; ie = sd_init(); sd_init_flush = fl;
			if( ie ) { printf( "init failed %d (original saved, not written)\n", ie ); return; }
			uint32_t seed = 0x9e3779b9u * ( r + 1 );
			for( uint32_t i = 0; i < nb * 512; i += 4 ) { uint32_t v = ( i * 0x01000193u ) ^ seed; memcpy( sd_buf + i, &v, 4 ); }
			if( ( e = sd_write( lba, nb, sd_buf ) ) ) { printf( "first write failed %d flags %08lx\n", e, (unsigned long)sd.last_flags ); }
			memset( sd_buf, 0x5a, nb * 512 );
			int e2 = sd_read( lba, nb, sd_buf );
			uint32_t w = 0, fw = 0xffff;
			for( uint32_t i = 0; i < nb * 512; i += 4 )
			{ uint32_t v = ( i * 0x01000193u ) ^ seed, g; memcpy( &g, sd_buf + i, 4 ); if( v != g ) { if( fw == 0xffff ) fw = i; w++; } }
			if( w || e || e2 ) { nbad++; words += w; if( f0 == 0xffff ) f0 = fw; }
			if( w || e || e2 || r == 0 )
				printf( "round %lu: write %d readback %d, %lu words wrong (first at byte %lx)\n", (unsigned long)r, e, e2, (unsigned long)w, (unsigned long)fw );
			if( ( e = sd_write( lba, nb, sd_save ) ) ) { printf( "RESTORE failed %d: block %lx holds the test pattern\n", e, (unsigned long)lba ); return; }
			memset( sd_buf, 0xa5, nb * 512 );
			if( sd_read( lba, nb, sd_buf ) || memcmp( sd_buf, sd_save, nb * 512 ) ) nrest++;
		}
		printf( "sdwfirst lba %lx n %lu worder %d: %lu of %lu first writes wrong (%lu words, first at byte %lx), %lu not restored\n",
		        (unsigned long)lba, (unsigned long)nb, RP417_SD_WORDER, (unsigned long)nbad, (unsigned long)rounds,
		        (unsigned long)words, (unsigned long)f0, (unsigned long)nrest );
		sd_init();
	}
	else if( !strcmp( cmd, "sdrd" ) ) cmd_sdrd( arg ? parse_hex( arg ) : 0 );
	else if( !strcmp( cmd, "sdbench" ) )
	{
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		cmd_sdbench( arg ? parse_hex( arg ) : 0, a2 ? parse_hex( a2 ) : 0x800, a3 ? parse_hex( a3 ) : SD_BUF_BLOCKS );
	}
	else if( !strcmp( cmd, "sdcmd" ) )
	{
		// sdcmd <idx> <arg> <flags>: flags = CMD_SET high bits, e.g. 0e00 = R1 with CRC+index check, 0200 = R3, 0100 = R2
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		if( !arg ) { printf( "err arg\n" ); return; }
		uint32_t e = sd_cmd( parse_hex( arg ) & 0x3f, a2 ? parse_hex( a2 ) : 0, a3 ? parse_hex( a3 ) : 0x0e00 );
		printf( "e %04lx r3 %08lx r2 %08lx r1 %08lx r0 %08lx st %08lx\n", (unsigned long)e, (unsigned long)SDMMC->RESPONSE3,
		        (unsigned long)SDMMC->RESPONSE2, (unsigned long)SDMMC->RESPONSE1, (unsigned long)SDMMC->RESPONSE0,
		        (unsigned long)SDMMC->STATUS );
	}
	else if( !strcmp( cmd, "sdctl" ) )
	{
		if( arg ) SDMMC->CONTROL = parse_hex( arg );
		printf( "control %04x clkdiv %04x timeout %02x\n", SDMMC->CONTROL, SDMMC->CLK_DIV, SDMMC->TIMEOUT );
	}
	else if( !strcmp( cmd, "sdcheck" ) )
	{
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		cmd_sdcheck( arg ? parse_hex( arg ) : 0, a2 ? parse_hex( a2 ) : 0x100, a3 ? parse_hex( a3 ) : 1 );
	}
	else if( !strcmp( cmd, "sdstream" ) )
	{
		// sdstream <lba> <window <= 100> <chunk <= 40> <total blocks> (hex)
		char *a2 = next_word( &line ), *a3 = next_word( &line ), *a4 = next_word( &line );
		if( !arg ) { printf( "err arg\n" ); return; }
		cmd_sdstream( parse_hex( arg ), a2 ? parse_hex( a2 ) : 0x100, a3 ? parse_hex( a3 ) : 0x40, a4 ? parse_hex( a4 ) : 0x1000 );
	}
	else if( !strcmp( cmd, "sdhs" ) )
	{
		// sdhs [div]: CMD6 check + switch to high speed (group 1 fn 1), then SDCLK = SYSPLL/div (default 4 = 48 MHz)
		static uint8_t st[64] __attribute__( ( aligned( 16 ) ) );
		int r = sd_cmd6( 0, 1, st );
		printf( "cmd6 check %d: max current %u mA, group1 support %02x%02x, fn sel %x\n", r, ( st[0] << 8 ) | st[1], st[12], st[13], st[16] & 0xf );
		if( r ) return;
		memset( st, 0xee, sizeof st );
		r = sd_cmd6( 1, 1, st );
		printf( "cmd6 switch %d flags %08lx: fn sel %x (1 = high speed), st[0..17] ", r, (unsigned long)sd.last_flags, st[16] & 0xf );
		for( int i = 0; i < 18; i++ ) printf( "%02x", st[i] );
		printf( "\n" );
		char *a2 = next_word( &line );
		// Board #1: the switch status block always ends with TRANERR (CRC) but its content is valid: the card changes
		// its output timing while sending it. Accept that case when the status says function 1 is selected.
		int ok = ( !r || ( r == -4 && sd.last_flags == SDMMC_IF_TRANERR ) ) && st[0] != 0xee && ( st[16] & 0xf ) == 1;
		if( !ok && !( a2 && a2[0] == 'f' ) ) return;
		Delay_Us( 10 );
		sd_set_clock( 1, arg ? (int)parse_hex( arg ) : sd_div_for( 48000000 ) );
		// D86: high-speed mode = card drives data on the rising edge (tODLY <= 14 ns): sample on the next rising edge
		// (NEGSMP = 0). Falling-edge sampling (the init/default-speed setting) works at PLL x16 but fails at x32/x40.
		SDMMC->CONTROL &= ~SDMMC_NEGSMP;
		sd_read( 0, 1, sd_buf );   // throw-away after the clock change (see sd_init)
		printf( "sd clkdiv %04x\n", sd_clkdiv() );
	}
	else if( !strcmp( cmd, "sdwtest" ) )
	{
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		if( !arg ) { printf( "err arg\n" ); return; }
		cmd_sdwtest( parse_hex( arg ), a2 ? parse_hex( a2 ) : 0x10, a3 ? parse_hex( a3 ) : 1 );
	}
	else if( !strcmp( cmd, "cap" ) ) printf( "cap %03x\n", cap_read() );   // D0..D9 = bits 0..9, PCLK = bit 10
	else if( !strcmp( cmd, "capstat" ) )
	{
		// sample the bus n times: which bits were ever 1 / ever 0
		uint32_t n = arg ? parse_hex( arg ) : 0x2000;   // ~0.3 s: the RP bridge waits 1 s
		uint16_t any1 = 0, all1 = 0x7ff;
		for( uint32_t i = 0; i < n; i++ ) { uint16_t v = cap_read(); any1 |= v; all1 &= v; }
		printf( "cap ever1 %03x ever0 %03x toggling %03x\n", any1, (uint16_t)( ~all1 & 0x7ff ), (uint16_t)( any1 & ~all1 ) );
	}
	else if( !strcmp( cmd, "fcnt" ) )
	{
		uint32_t ms = arg ? parse_hex( arg ) : 0x64;
		uint32_t c = fcnt( ms );
		printf( "fcnt %lu edges in %lu ms = %lu Hz\n", (unsigned long)c, (unsigned long)ms, (unsigned long)( (uint64_t)c * 1000 / ms ) );
	}
	else if( !strcmp( cmd, "adc" ) )
	{
		// adc <ch> [n]: average of n conversions, 12-bit, AVDD = +3V3A_CH
		static int inited;
		if( !inited ) { adc_init(); inited = 1; }
		int ch = arg ? parse_hex( arg ) : 10;
		char *a2 = next_word( &line );
		uint32_t n = a2 ? parse_hex( a2 ) : 0x40, sum = 0, mn = 0xffff, mx = 0;
		for( uint32_t i = 0; i < n; i++ ) { uint16_t v = adc_read( ch ); sum += v; if( v < mn ) mn = v; if( v > mx ) mx = v; }
		printf( "adc ch %d avg %lu min %lu max %lu (n %lu) = %lu mV at 3300\n", ch, (unsigned long)( sum / n ), (unsigned long)mn,
		        (unsigned long)mx, (unsigned long)n, (unsigned long)( sum / n * 3300 / 4095 ) );
	}
	else if( !strcmp( cmd, "adcrun" ) )
	{
		// adcrun <ch> <pre> <smp 0-7> [n] [lp] [flags: 1 dma, 2 buffer off, 4 aux fast smp, 8 USBHS PLL clock (pre = code, /(code+5))]
		char *a2 = next_word( &line ), *a3 = next_word( &line ), *a4 = next_word( &line ), *a5 = next_word( &line ),
		     *a6 = next_word( &line );
		cmd_adcrun( arg ? parse_hex( arg ) : 5, a2 ? parse_hex( a2 ) : 0, a3 ? parse_hex( a3 ) : 0,
		            a4 ? parse_hex( a4 ) : 0x1000, a5 ? parse_hex( a5 ) : 0, a6 ? parse_hex( a6 ) : 1 );
	}
	else if( !strcmp( cmd, "peek" ) )
	{
		// peek <addr hex> [words hex, <= 32]: dump 32-bit words (debug, D90)
		char *a2 = next_word( &line );
		if( !arg ) { printf( "err arg\n" ); return; }
		uint32_t a = parse_hex( arg ) & ~3u, n = a2 ? parse_hex( a2 ) : 8;
		if( n > 32 ) n = 32;
		printf( "peek %08lx:", (unsigned long)a );
		for( uint32_t i = 0; i < n; i++ ) printf( " %08lx", (unsigned long)( (volatile uint32_t *)a )[i] );
		printf( "\n" );
	}
	else if( !strcmp( cmd, "bc0" ) )
	{
		// bc0 [hex]: V3F core configuration CSR 0xBC0 ("Configure Prefetch" in WCH startup_ch32h417_v3f.S: 0x123703E1;
		// ch32fun SystemInit writes 0x12370303). D90.
		if( arg ) { uint32_t v = parse_hex( arg ); __asm volatile( "csrw 0xbc0, %0" ::"r"( v ) ); __asm volatile( "fence.i" ); }
		uint32_t r; __asm volatile( "csrr %0, 0xbc0" : "=r"( r ) );
		printf( "bc0 %08lx\n", (unsigned long)r );
	}
	else if( !strcmp( cmd, "flashsum" ) )
	{
		// flashsum <len> [reps] (hex), E21 (D99): FNV-1a over 32-bit words of flash from 0 (data reads through the flash
		// interface at the current SCK_CFG); the host compares with the .bin. Loop in RAM so only the data path is tested.
		char *a2 = next_word( &line );
		uint32_t len = arg ? parse_hex( arg ) & ~3u : 0x8000, reps = a2 ? parse_hex( a2 ) : 1, h0 = 0, diff = 0, t0 = SysTick->CNT;
		for( uint32_t r = 0; r < reps; r++ )
		{
			uint32_t h = flash_fnv( len );
			if( r == 0 ) h0 = h; else if( h != h0 ) diff++;
		}
		uint32_t us = (uint32_t)( (uint64_t)( SysTick->CNT - t0 ) * 1000ull / DELAY_MS_TIME );
		printf( "flashsum len %lu reps %lu: fnv %08lx, reps differing %lu, %lu us (%lu KB/s), actlr %04lx\n", (unsigned long)len,
		        (unsigned long)reps, (unsigned long)h0, (unsigned long)diff, (unsigned long)us,
		        (unsigned long)( us ? (uint64_t)len * reps * 1000000u / 1024u / us : 0 ), (unsigned long)FLASH->ACTLR );
	}
	else if( !strcmp( cmd, "flashcfg" ) )
	{
		// flashcfg [ehmod 0|1] [sck 0-2]: FLASH_ACTLR (RM V1.8 46.4.1). EHMOD (bit 7) = enhanced read mode, needs the
		// FPEC unlock keys; exit = clear EHMOD then CTLR bit 22 (RSENACT), as WCH FLASH_Enhance_Mode. E13 follow-up.
		char *a2 = next_word( &line ), *a3 = next_word( &line ), *a4 = next_word( &line );
		FLASH->KEYR = 0x45670123; FLASH->KEYR = 0xCDEF89AB;
		for( char *k = arg, *v = a2; k && v; k = a3, v = a4, a3 = 0, a4 = 0 )
		{
			uint32_t x = parse_hex( v );
			if( !strcmp( k, "ehmod" ) )
			{
				if( x ) FLASH->ACTLR |= 1u << 7;
				else { FLASH->ACTLR &= ~( 1u << 7 ); FLASH->CTLR |= 1u << 22; }
			}
			else if( !strcmp( k, "sck" ) ) FLASH->ACTLR = ( FLASH->ACTLR & ~3u ) | ( x & 3 );
		}
		Delay_Us( 10 );
		printf( "flash actlr %04lx (ehmod %lu, enhance_status %lu, sck %lu) ctlr %08lx\n", (unsigned long)FLASH->ACTLR,
		        (unsigned long)( ( FLASH->ACTLR >> 7 ) & 1 ), (unsigned long)( ( FLASH->ACTLR >> 6 ) & 1 ),
		        (unsigned long)( FLASH->ACTLR & 3 ), (unsigned long)FLASH->CTLR );
	}
	else if( !strcmp( cmd, "v5f" ) )
	{
		// E13 (D90): v5f start | stat | bench <alu|itcm|mem> <n hex>  (mem: n words of adc_buf, 16 rounds)
		static uint8_t started;
		if( arg && !strcmp( arg, "start" ) )
		{
			if( !started ) { v5f_start(); started = 1; }
			uint32_t t0 = SysTick->CNT;
			while( v5f_mb.magic != V5F_MAGIC && SysTick->CNT - t0 < 100 * DELAY_MS_TIME ) ;
			printf( "v5f start: magic %08lx after %lu us, hart %lu sp %08lx\n", (unsigned long)v5f_mb.magic,
			        (unsigned long)( ( SysTick->CNT - t0 ) * 1000ull / DELAY_MS_TIME ), (unsigned long)v5f_mb.hart, (unsigned long)v5f_mb.sp );
		}
		else if( arg && !strcmp( arg, "chk" ) )   // debug: start the DVP checker with nothing to check, then stop it
		{
			v5f_mb.dvp_k = 0; v5f_mb.dvp_stop = 0; v5f_mb.chk_k = 0;
			v5f_mb.arg0 = (uint32_t)dvp_buf; v5f_mb.arg1 = 1024; v5f_mb.arg2 = 64;
			v5f_mb.cmd = V5F_CMD_DVPCHECK;
			uint32_t t0 = SysTick->CNT;
			while( SysTick->CNT - t0 < 10 * DELAY_MS_TIME ) ;
			printf( "chk: cmd %lu loops %lu\n", (unsigned long)v5f_mb.cmd, (unsigned long)v5f_mb.loops );
			v5f_mb.dvp_stop = 1;
			t0 = SysTick->CNT;
			while( v5f_mb.cmd && SysTick->CNT - t0 < 100 * DELAY_MS_TIME ) ;
			printf( "chk: cmd %lu after stop, done %lu\n", (unsigned long)v5f_mb.cmd, (unsigned long)v5f_mb.done );
		}
		else if( arg && !strcmp( arg, "idle" ) )
		{
			char *a2 = next_word( &line );
			char *a3 = next_word( &line );
			v5f_mb.idle_nops = a2 ? parse_hex( a2 ) : 0;
			if( a3 ) v5f_mb.chk_idle = parse_hex( a3 );   // v5f idle <mailbox nops> [checker nops] (E17)
			printf( "v5f idle nops %lu chk %lu\n", (unsigned long)v5f_mb.idle_nops, (unsigned long)v5f_mb.chk_idle );
		}
		else if( arg && !strcmp( arg, "bench" ) )
		{
			char *a2 = next_word( &line ), *a3 = next_word( &line );
			uint32_t n = a3 ? parse_hex( a3 ) : 0x100000, kind = !a2 ? 1 : !strcmp( a2, "itcm" ) ? 2 : !strcmp( a2, "mem" ) ? 3 : !strcmp( a2, "ram" ) ? 4 : 1;
			if( kind == 3 && n > 8192 ) n = 8192;
			// V3F run first (alu: flash; mem: same buffer), timed with SysTick
			uint32_t t0 = SysTick->CNT;
			uint32_t r3 = ( kind == 3 ) ? v5f_bench_mem( (const volatile uint32_t *)adc_buf, n, 16 ) : ( kind == 4 ) ? v5f_bench_alu_ram( n ) : v5f_bench_alu( n );
			uint32_t t3 = SysTick->CNT - t0;
			if( v5f_mb.magic != V5F_MAGIC ) { printf( "v5f bench %lu n %lu: v3f %lu us result %08lx | v5f not running\n", (unsigned long)kind, (unsigned long)n, (unsigned long)( t3 * 1000ull / DELAY_MS_TIME ), (unsigned long)r3 ); return; }
			uint32_t d0 = v5f_mb.done;
			v5f_mb.arg0 = n; v5f_mb.arg1 = (uint32_t)adc_buf; v5f_mb.arg2 = 16;
			t0 = SysTick->CNT;
			v5f_mb.cmd = kind;
			while( v5f_mb.done == d0 && SysTick->CNT - t0 < 900 * DELAY_MS_TIME ) ;
			uint32_t t5 = SysTick->CNT - t0;
			printf( "v5f bench %lu n %lu: v3f %lu us result %08lx | v5f %lu us (mailbox) %lu cycles result %08lx %s\n",
			        (unsigned long)kind, (unsigned long)n, (unsigned long)( t3 * 1000ull / DELAY_MS_TIME ), (unsigned long)r3,
			        (unsigned long)( t5 * 1000ull / DELAY_MS_TIME ), (unsigned long)v5f_mb.cycles, (unsigned long)v5f_mb.result,
			        v5f_mb.done == d0 ? "TIMEOUT" : ( v5f_mb.result == r3 ? "match" : "MISMATCH" ) );
		}
		else
		{
			// stat: loop counter and mcycle over a 100 ms SysTick gate -> V5F clock
			uint32_t l0 = v5f_mb.loops, m0 = v5f_mb.mcycle, t0 = SysTick->CNT;
			while( SysTick->CNT - t0 < 100 * DELAY_MS_TIME ) ;
			uint32_t l1 = v5f_mb.loops, m1 = v5f_mb.mcycle, t1 = SysTick->CNT;
			uint32_t us = ( t1 - t0 ) * 1000ull / DELAY_MS_TIME;
			printf( "v5f magic %08lx hart %lu: loops +%lu, mcycle +%lu in %lu us -> %lu Hz\n", (unsigned long)v5f_mb.magic,
			        (unsigned long)v5f_mb.hart, (unsigned long)( l1 - l0 ), (unsigned long)( m1 - m0 ), (unsigned long)us,
			        (unsigned long)( (uint64_t)( m1 - m0 ) * 1000000ull / us ) );
		}
	}
	else if( !strcmp( cmd, "adcdual" ) )
	{
		// adcdual <ch> <pre> <smp> [n] [flags: 2 buffers off, 4 aux fast smp, 8 USBHS PLL clock] (E12, D89)
		char *a2 = next_word( &line ), *a3 = next_word( &line ), *a4 = next_word( &line ), *a5 = next_word( &line );
		cmd_adcdual( arg ? parse_hex( arg ) : 5, a2 ? parse_hex( a2 ) : 1, a3 ? parse_hex( a3 ) : 0,
		             a4 ? parse_hex( a4 ) : 0x1000, a5 ? parse_hex( a5 ) : 0xc );
	}
	else if( !strcmp( cmd, "hsrun" ) )
	{
		// hsrun <ch 0-3> <div> [n]
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		cmd_hsrun( arg ? parse_hex( arg ) : 0, a2 ? parse_hex( a2 ) : 1, a3 ? parse_hex( a3 ) : 0x1000 );
	}
	else if( !strcmp( cmd, "dvpcap" ) )
	{
		// dvpcap <chunk> <nchunks> [timeout ms] (hex); chunk <= 0x1000, chunk x nchunks <= 0x10000
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		cmd_dvpcap( arg ? parse_hex( arg ) : 0x400, a2 ? parse_hex( a2 ) : 0x40, a3 ? parse_hex( a3 ) : 0x3e8 );
	}
	else if( !strcmp( cmd, "dac" ) )
	{
		// dac <1|2> <code hex> [boff] | dac off
		if( arg && !strcmp( arg, "off" ) ) { dac_off(); printf( "dac off\n" ); }
		else
		{
			char *a2 = next_word( &line ), *a3 = next_word( &line );
			int ch = arg ? parse_hex( arg ) : 1;
			dac_set( ch, a2 ? parse_hex( a2 ) : 0x800, a3 ? parse_hex( a3 ) : 0 );
			printf( "dac %d ctlr %08lx dor %03lx\n", ch, (unsigned long)DAC->CTLR, (unsigned long)( ch == 1 ? DAC->DOR1 : DAC->DOR2 ) );
		}
	}
	else if( !strcmp( cmd, "dacramp" ) )
	{
		// dacramp <ch> <step> <avg> [boff] [settle_us] [smp] (hex): ADC sums per code in adc_buf, see adcdump
		char *a2 = next_word( &line ), *a3 = next_word( &line ), *a4 = next_word( &line ), *a5 = next_word( &line ), *a6 = next_word( &line );
		uint32_t t0 = SysTick->CNT, av = a3 ? parse_hex( a3 ) : 0x10;
		if( av > 0x10 ) av = 0x10;   // sums are uint16: 16 x 4095 max
		uint32_t n = dac_ramp( arg ? parse_hex( arg ) : 1, a2 ? parse_hex( a2 ) : 1, av,
		                       a4 ? parse_hex( a4 ) : 0, a5 ? parse_hex( a5 ) : 0x14, a6 ? parse_hex( a6 ) : 5 );
		printf( "dacramp points %lu in %lu ms\n", (unsigned long)n, (unsigned long)( ( SysTick->CNT - t0 ) / DELAY_MS_TIME ) );
	}
	else if( !strcmp( cmd, "adccal" ) )
	{
		// adccal: re-run adc_init (reset + calibration), print the calibration result register
		adc_cal_bufen = arg ? parse_hex( arg ) : 0;
		adc_init();
		printf( "adccal bufen-before-cal %d rdatar after cal %lu\n", adc_cal_bufen, (unsigned long)ADC1->RDATAR );
	}
	else if( !strcmp( cmd, "ts" ) )
	{
		// ts [n]: temperature sensor + VREFINT, sums -> mV at AVDD 3300 and deg C with the DS typical V25 / slope
		uint32_t n = arg ? parse_hex( arg ) : 0x100, ts, vr;
		ts_read( n, &ts, &vr );
		uint32_t tmv = (uint32_t)( (uint64_t)ts * 3300 * 100 / 4095 / n ), vmv = (uint32_t)( (uint64_t)vr * 3300 * 100 / 4095 / n );
		int32_t t10 = 250 + ( 140000 - (int32_t)tmv ) * 10 / 430;   // 0.1 degC: (V25 1400 mV - V) / 4.3 mV + 25
		int32_t avdd = (int32_t)( (uint64_t)1210 * 4095 * n / ( vr ? vr : 1 ) );   // AVDD from VREFINT typ 1.21 V
		printf( "ts n %lu: vsense %lu.%02lu mV, vrefint %lu.%02lu mV (codes %lu/%lu x100: %lu %lu); T = %ld.%ld C (DS typ); AVDD from vrefint %ld mV\n",
		        (unsigned long)n, (unsigned long)( tmv / 100 ), (unsigned long)( tmv % 100 ), (unsigned long)( vmv / 100 ),
		        (unsigned long)( vmv % 100 ), (unsigned long)ts, (unsigned long)vr, (unsigned long)( ts * 100 / n ),
		        (unsigned long)( vr * 100 / n ), (long)( t10 / 10 ), (long)( t10 < 0 ? -t10 % 10 : t10 % 10 ), (long)avdd );
	}
	else if( !strcmp( cmd, "dvpstream" ) )
	{
		// dvpstream <chunk> <ms> (hex): sustained ping-pong stream, per-chunk continuity check
		char *a2 = next_word( &line );
		uint32_t chunk = arg ? parse_hex( arg ) : 0x400, ms = a2 ? parse_hex( a2 ) : 0x3e8, bad, fl, w;
		uint32_t k = dvp_stream( chunk, ms, &bad, &fl, &w );
		printf( "dvpstream chunk %lu %lu ms: chunks %lu = %lu samples (%lu S/s), bad chunks %lu, ifr|st %04lx, waited %lu ms\n",
		        (unsigned long)chunk, (unsigned long)ms, (unsigned long)k, (unsigned long)( k * chunk ),
		        (unsigned long)( (uint64_t)k * chunk * 1000u / ( ms ? ms : 1 ) ), (unsigned long)bad, (unsigned long)fl,
		        (unsigned long)w );
	}
	else if( !strcmp( cmd, "dvpv5f" ) )
	{
		// dvpv5f <chunk> <ms> [base1] (hex), E17 (D95): ring stream, every sample checked live by the V5F (needs `v5f start`).
		// E22 (D100): base1 = address of a 64 KB area in another SRAM block for the odd slots (0 = linear ring in dvp_buf).
		// Allowed: 0x20140000 (block 2: overwrites the sdcheck/sdstream scratch buffers) or 0x20164000 (block 3, free).
		char *a2 = next_word( &line ), *a3 = next_word( &line );
		uint32_t base1 = a3 ? parse_hex( a3 ) : 0;
		if( base1 && base1 != 0x20140000u && base1 != 0x20164000u ) { printf( "err base1\n" ); return; }
		uint32_t chunk = arg ? parse_hex( arg ) : 0x400, ms = a2 ? parse_hex( a2 ) : 0x3e8, fl, w, us, cu;
		if( v5f_mb.magic != V5F_MAGIC ) { printf( "err v5f not started\n" ); return; }
		uint32_t k = dvp_ring( chunk, ms, base1, &fl, &w, &us, &cu );
		uint64_t cyc = (uint64_t)us * ( RP417_V5F_HZ / 1000000u );   // V5F clock = PLL / HPRE (E13, E21)
		printf( "dvpv5f chunk %lu %lu ms: chunks %lu = %lu samples (%lu S/s), ifr|st %04lx, waited %lu ms; v5f %s checked %lu chunks, "
		        "bad samples %lu (first %ld), lag max %lu of %lu slots, overrun %lu, busy %lu.%lu %% of the stream time, caught up %lu ms after\n",
		        (unsigned long)chunk, (unsigned long)ms, (unsigned long)k, (unsigned long)( k * chunk ),
		        (unsigned long)( us ? (uint64_t)( k - 1 ) * chunk * 1000000u / us : 0 ), (unsigned long)fl, (unsigned long)w,
		        v5f_mb.cmd ? "STUCK" : "done", (unsigned long)v5f_mb.chk_k, (unsigned long)v5f_mb.chk_bad,
		        (long)( v5f_mb.chk_first == 0xffffffffu ? -1 : (long)v5f_mb.chk_first ), (unsigned long)v5f_mb.chk_lagmax,
		        (unsigned long)( DVP_BUF_SAMPLES / chunk ), (unsigned long)v5f_mb.chk_over,
		        (unsigned long)( cyc ? v5f_mb.chk_busy * 1000ull / cyc / 10 : 0 ), (unsigned long)( cyc ? v5f_mb.chk_busy * 1000ull / cyc % 10 : 0 ), (unsigned long)cu );
	}
	else if( !strcmp( cmd, "dvppol" ) )
	{
		dvp_cr0_extra = arg ? parse_hex( arg ) : 0;
		printf( "dvppol %02x\n", dvp_cr0_extra );
	}
	else if( !strcmp( cmd, "dvpreg" ) )
	{
		// dvpreg: DVP registers (after a dvpcap, the DVP is left configured but disabled; "dvpreg 1" re-enables it)
		if( arg && parse_hex( arg ) ) { DVP->CR1 = RB_DVP_DMA_EN; DVP->CR0 |= RB_DVP_ENABLE; Delay_Ms( 5 ); }
		printf( "cr0 %02x cr1 %02x ier %02x row %04x col %04x b0 %08lx b1 %08lx ifr %02x st %02x rowcnt %04x dr %08lx\n",
		        DVP->CR0, DVP->CR1, DVP->IER, DVP->ROW_NUM, DVP->COL_NUM, (unsigned long)DVP->DMA_BUF0,
		        (unsigned long)DVP->DMA_BUF1, DVP->IFR, DVP->STATUS, DVP->ROW_CNT, (unsigned long)DVP->DR );
		printf( "gpio PE in %04lx PB in %04lx PF in %04lx PA in %04lx\n", (unsigned long)GPIOE->INDR,
		        (unsigned long)GPIOB->INDR, (unsigned long)GPIOF->INDR, (unsigned long)GPIOA->INDR );
	}
	else if( !strcmp( cmd, "dvpdump" ) )
	{
		// dvpdump <start> [count]: raw dvp_buf samples, hex
		char *a2 = next_word( &line );
		uint32_t s0 = arg ? parse_hex( arg ) : 0, k = a2 ? parse_hex( a2 ) : 0x40;
		if( k > 0x80 ) k = 0x80;
		for( uint32_t i = 0; i < k && s0 + i < DVP_BUF_SAMPLES; i++ ) printf( "%04x%c", dvp_buf[s0 + i], ( i % 16 ) == 15 ? '\n' : ' ' );
		printf( "\n" );
	}
	else if( !strcmp( cmd, "adcdump" ) )
	{
		// adcdump <start> <count>: samples of the last adcrun, hex, 16 per line (count <= 0x80 per call)
		char *a2 = next_word( &line );
		uint32_t s0 = arg ? parse_hex( arg ) : 0, k = a2 ? parse_hex( a2 ) : 0x40;
		if( k > 0x80 ) k = 0x80;
		for( uint32_t i = 0; i < k && s0 + i < adc_n; i++ ) printf( "%x%c", adc_buf[s0 + i], ( i % 16 ) == 15 ? '\n' : ' ' );   // also dacramp sums
		printf( "\n" );
	}
	else if( !strcmp( cmd, "usbfs" ) )
	{
		// E9 (D85): USBFS CDC device on J2 (usbfs_test.c). usbfs on | off | stat
		if( arg && !strcmp( arg, "on" ) ) printf( "usbfs on: %d\n", usbfs_start() );
		else if( arg && !strcmp( arg, "off" ) ) { usbfs_stop(); printf( "usbfs off\n" ); }
		else
			printf( "usbfs addr %u mis %02x setups %lu stream %u in_pkts %lu out_pkts %lu out_bytes %lu out_errs %lu\n",
			        usbfs_addr(), usbfs_mis(), (unsigned long)ufs.setups, ufs.streaming, (unsigned long)ufs.in_pkts,
			        (unsigned long)ufs.out_pkts, (unsigned long)ufs.out_bytes, (unsigned long)ufs.out_errs );
		char *a2 = next_word( &line );
		if( a2 && !strcmp( a2, "timing" ) )
		{
			uint32_t n = ufs.in_timed ? ufs.in_timed : 1;
			printf( "usbfs in timed %lu wait avg_ns %lu max_us %lu dev avg_ns %lu max_ns %lu hist",
			        (unsigned long)ufs.in_timed, (unsigned long)( (uint64_t)ufs.in_wait_sum * 1000 * 1000ull / DELAY_MS_TIME / n ),
			        (unsigned long)( ufs.in_wait_max * 1000ull / DELAY_MS_TIME ),
			        (unsigned long)( (uint64_t)ufs.in_dev_sum * 1000 * 1000ull / DELAY_MS_TIME / ( ufs.in_pkts ? ufs.in_pkts : 1 ) ),
			        (unsigned long)( (uint64_t)ufs.in_dev_max * 1000 * 1000ull / DELAY_MS_TIME ) );
			for( int i = 0; i < 12; i++ ) printf( " %lu", (unsigned long)ufs.in_hist[i] );
			printf( "\n" );
		}
	}
	else if( !strcmp( cmd, "usbpll" ) )
	{
		// usbpll [src div ref] (hex): USBHS 480 MHz PLL. src 0 HSE, 1 HSI, 2 ETH 20M, 3 PLLCLK; div = input divider
		// (1..32); ref 0 25 MHz, 1 20, 2 24, 3 32. Default 3 8 2: PLLCLK / 8 = 24 MHz (12 MHz HSE x 16 = 192 MHz). E2.
		// "usbpll off" stops it. Enables the UTMI clock (MCO "utmi" shows it).
		if( arg && !strcmp( arg, "off" ) ) { RCC->CFGR0 &= ~RCC_UTMION; RCC->CTLR &= ~RCC_USBHS_PLLON; printf( "usbpll off\n" ); }
		else
		{
			char *a2 = next_word( &line ), *a3 = next_word( &line );
			uint32_t src = arg ? parse_hex( arg ) : 3, div = a2 ? parse_hex( a2 ) : 8, ref = a3 ? parse_hex( a3 ) : 2;
			RCC->CFGR0 &= ~RCC_UTMION;
			RCC->CTLR &= ~RCC_USBHS_PLLON;
			Delay_Us( 10 );
			RCC->PLLCFGR2 = ( RCC->PLLCFGR2 & ~( RCC_USBHSPLLSRC | RCC_USBHSPLL_REFSEL | RCC_USBHSPLL_IN_DIV ) ) |
			                ( src & 3 ) | ( ( ref & 3 ) << 2 ) | ( ( ( div - 1 ) & 0x1f ) << 8 );
			RCC->CTLR |= RCC_USBHS_PLLON;
			uint32_t t0 = SysTick->CNT, ok = 0;
			while( SysTick->CNT - t0 < 10 * DELAY_MS_TIME ) if( RCC->CTLR & RCC_USBHS_PLLRDY ) { ok = 1; break; }
			uint32_t us = ( SysTick->CNT - t0 ) * 1000ull / DELAY_MS_TIME;
			if( ok ) RCC->CFGR0 |= RCC_UTMION;
			printf( "usbpll src %lu div %lu ref %lu: %s after %lu us, pllcfgr2 %08lx ctlr %08lx\n", (unsigned long)src,
			        (unsigned long)div, (unsigned long)ref, ok ? "LOCKED" : "no lock", (unsigned long)us,
			        (unsigned long)RCC->PLLCFGR2, (unsigned long)RCC->CTLR );
		}
	}
	else if( !strcmp( cmd, "sdtune" ) )
	{
		// sdtune [dato dati clkcmd] (hex): SDMMC TUNE_DATO / TUNE_DATI (4 bits per data line, 0.1 ns steps per RM 33.3.14
		// for DATO) / TUNE_CLK_CMD (CMD_I 23:20, CMD_O 19:16, CLK_O 3:0, 0.2 ns steps, RM 33.3.16). E5/E6 follow-up.
		if( arg )
		{
			char *a2 = next_word( &line ), *a3 = next_word( &line );
			SDMMC->TUNE_DATO = parse_hex( arg );
			if( a2 ) SDMMC->TUNE_DATI = parse_hex( a2 );
			if( a3 ) SDMMC->TUNE_CLK_CMD = parse_hex( a3 );
		}
		printf( "tune dato %08lx dati %08lx clkcmd %08lx\n", (unsigned long)SDMMC->TUNE_DATO, (unsigned long)SDMMC->TUNE_DATI,
		        (unsigned long)SDMMC->TUNE_CLK_CMD );
	}
	else if( !strcmp( cmd, "sdclkraw" ) )
	{
		// sdclkraw <hex>: write SDMMC CLK_DIV directly (bit 10 PHASEINV, 9 high-speed mode, 8 CLKOE, 4:0 divider)
		if( arg ) SDMMC->CLK_DIV = parse_hex( arg );
		printf( "clkdiv %04x\n", sd_clkdiv() );
	}
	else if( !strcmp( cmd, "sdclk" ) )
	{
		char *a2 = next_word( &line );
		if( !arg || !a2 ) { printf( "clkdiv %04x\n", sd_clkdiv() ); }
		else { sd_set_clock( arg[0] == 'h', parse_hex( a2 ) ); printf( "clkdiv %04x\n", sd_clkdiv() ); }
	}
	else if( !strcmp( cmd, "help" ) ) cmd_help();
	else if( links_cmd( cmd, arg, line ) ) { }   // E29–E34 (links.c)
	else { printf( "err unknown %s\n", cmd ); return; }
	printf( "ok\n" );
}

// ---------------------------------------------------------------- main
int main( void )
{
#if RP417_VDDK
	// E35: core LDO first, on the reset clock (HSI), then wait as WCH's EVT does (200 us) before the PLL comes up
	{
		volatile uint32_t *sys_cfgr0 = (volatile uint32_t *)0x5003C000;
		*sys_cfgr0 = ( *sys_cfgr0 & ~0x70u ) | ( (uint32_t)RP417_VDDK << 4 );
		for( volatile uint32_t i = 0; i < 100; i++ );   // >= 200 us: ~3.3 us per pass from flash on HSI (E35, measured)
	}
#endif
	// E37: flash interface clock BEFORE SystemInit. SCK_CFG resets to 0 (flash at HCLK/1, RM V1.8 46.4.1: reads <= 75 MHz),
	// and ch32fun's SystemInit switches to the PLL (HCLK = PLL/4 = 96 / 120 MHz) without touching it, so the code
	// between that switch and the old ACTLR write below ran from flash out of spec. At x40 (120 MHz) that hung some
	// code layouts before the first print (E35). Set here, on HSI, it is in range at every later clock.
	FLASH->ACTLR = ( FLASH->ACTLR & ~3u ) | RP417_FLASH_SCK;
	SystemInit();
	memset( (void *)&v5f_mb, 0, sizeof v5f_mb );   // E20: block 3 is not zeroed by the startup code (NOLOAD)
	// E21 (D99): flash interface clock first (SystemInit ran at HCLK = PLL/4 with ch32fun's setting), then HPRE, then FPRE:
	// every step only lowers a clock or raises HCLK to its final value with the final flash setting already in place.
	FLASH->ACTLR = ( FLASH->ACTLR & ~3u ) | RP417_FLASH_SCK;
#if RP417_HPRE == 2
	RCC->CFGR0 = ( RCC->CFGR0 & ~RCC_HPRE ) | RCC_HPRE_DIV2;   // V5F = SYSCLK / 2
#endif
#if RP417_FPRE == 2
	RCC->CFGR0 = ( RCC->CFGR0 & ~RCC_FPRE ) | RCC_FPRE_DIV2;   // E19 (D97): V3F = HCLK = V5F clock / 2
#endif
	// D90: FLASH enhanced read mode (RM V1.8 46.3, ACTLR EHMOD bit 7, needs the FPEC keys): V3F code from flash +17 %.
	// The firmware never erases/programs flash (UART ISP runs in the bootloader after a reset, which exits the mode).
	FLASH->KEYR = 0x45670123; FLASH->KEYR = 0xCDEF89AB;
	FLASH->ACTLR |= 1u << 7;
	funGpioInitAll();

	// Safe defaults: every RP-facing line is an input (D29) until the RP asks otherwise.
	led_set( 0 );
	funPinMode( PIN_LED_R, GPIO_CNF_OUT_PP, GPIO_Speed_10MHz );
	funPinMode( PIN_LED_G, GPIO_CNF_OUT_PP, GPIO_Speed_10MHz );
	funPinMode( PIN_LED_B, GPIO_CNF_OUT_PP, GPIO_Speed_10MHz );
	logic_hiz();
	funPinMode( PIN_HSYNC, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	funPinMode( PIN_VSYNC, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	funPinMode( PIN_MARK, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	funPinMode( PIN_SD_CD, GPIO_CNF_IN_PUPD, GPIO_Speed_10MHz );
	funDigitalWrite( PIN_SD_CD, FUN_HIGH );   // pull-up

	// MCO = HSE (RP417_HSE_HZ) on PB0 so the RP can check the crystal and that we run.
	funPinAF( PIN_MCO, 0 );
	funPinMode( PIN_MCO, GPIO_CNF_OUT_PP_AF, GPIO_Speed_100MHz );
	mco_set( "hse" );

	uart_init();
	printf( "\n# rp417-ch32 " FW_VERSION " boot\n" );

	char line[64];
	int len = 0;
	uint32_t last = millis();
	int hb = 0;

	while( 1 )
	{
		int c = uart_getc();
		if( c >= 0 )
		{
			if( c == '\r' || c == '\n' )
			{
				line[len] = 0;
				if( len ) handle_line( line );
				len = 0;
			}
			else if( len < (int)sizeof( line ) - 1 ) line[len++] = c;
		}

		uint32_t now = millis();
		if( now - last >= 500 )
		{
			last = now;
			hb = !hb;
			if( led_override == 0xff ) led_set( hb ? 2 : 0 );   // green heartbeat
		}
	}
}
