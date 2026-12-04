// rp417 — E29–E34 (2026-12-04): RP <-> CH32 link tests and on-chip blocks, CH32 side.
//   E29 QSPI2 master (PE10..PE15, AF7) -> RP PIO slave         qspiw / qspir
//   E30 LOGIC0..7 at speed (PD12 PD13 PD14 PD15 PD10 PD11 PC6 PC7)  lgray / lskew / lcap / lpwm
//   E31 I2C2 slave 0x42 on PB10/PB11 (AF4), interrupt driven      i2cs
//   E32 LOGIC4 (PD10) edge -> MARK (PB14) latency: irq / poll / sleep / stop   lat
//   E34 CRC, ECDC (AES-128, SM4), RNG                            crc / aes / sm4 / rng
// Host scripts: fw/tools/bringup/links_*.py. Pattern shared with the RP (fw/rp/src/links.c): byte i = low byte of
// the i-th xorshift32 output.
#include "ch32fun.h"
#include <stdio.h>
#include <string.h>
#include "links.h"

#ifndef LBUF_BYTES
#define LBUF_BYTES 57344
#endif
// two buffers + the V5F mailbox in SRAM block 3
SRAM_BLK( 3 ) static uint32_t lbuf[LBUF_BYTES / 4] __attribute__( ( aligned( 32 ) ) );
SRAM_BLK( 3 ) static uint32_t lbuf2[LBUF_BYTES / 4] __attribute__( ( aligned( 32 ) ) );

static uint32_t xs32( uint32_t *s )
{
	uint32_t x = *s;
	x ^= x << 13; x ^= x >> 17; x ^= x << 5;
	return *s = x;
}

static void fill_pattern( uint8_t *p, uint32_t n, uint32_t seed )
{
	uint32_t s = seed;
	for( uint32_t i = 0; i < n; i++ ) p[i] = xs32( &s ) & 0xff;
}

static uint32_t ticks( void ) { return SysTick->CNT; }
static uint32_t t_us( uint32_t dt ) { return (uint32_t)( (uint64_t)dt * 1000 / DELAY_MS_TIME ); }

static uint32_t parse_u( const char *s, uint32_t def )
{
	if( !s ) return def;
	uint32_t v = 0;
	if( s[0] == '0' && ( s[1] == 'x' || s[1] == 'X' ) )
	{
		for( s += 2; *s; s++ )
		{
			char c = *s | 0x20;
			if( c >= '0' && c <= '9' ) v = v * 16 + ( c - '0' );
			else if( c >= 'a' && c <= 'f' ) v = v * 16 + ( c - 'a' + 10 );
			else break;
		}
		return v;
	}
	for( ; *s >= '0' && *s <= '9'; s++ ) v = v * 10 + ( *s - '0' );
	return v;
}

static char *word( char **p )
{
	char *s = *p;
	while( *s == ' ' ) s++;
	if( !*s ) { *p = s; return NULL; }
	char *w = s;
	while( *s && *s != ' ' ) s++;
	if( *s ) *s++ = 0;
	*p = s;
	return w;
}

// ---------------------------------------------------------------- E29 QSPI2
static uint32_t qspi_siox = 1;
static void qspi_setup( uint32_t pre )
{
	RCC->HB2PCENR |= RCC_HB2Periph_GPIOE | RCC_HB2Periph_AFIO;
	RCC->HB1PCENR |= RCC_QSPI2EN;
	static const uint8_t pins[6] = { PE10, PE11, PE12, PE13, PE14, PE15 };   // SCK nCS IO0 IO1 IO2 IO3
	for( int i = 0; i < 6; i++ )
	{
		funPinAF( pins[i], 7 );
		funPinMode( pins[i], GPIO_CNF_OUT_PP_AF, GPIO_Speed_100MHz );
	}
	// E29: reset the block every time: a failed transfer (SCK = HCLK/1) leaves it BUSY, and waiting for BUSY to
	// clear then hangs forever.
	RCC->HB1PRSTR |= RCC_QSPI2EN;
	RCC->HB1PRSTR &= ~RCC_QSPI2EN;
	QSPI2->FCR = 0x1b;
	QSPI2->DCR = ( 31u << 16 ) | ( 1u << 8 );     // FSIZE max, CSHT 2 cycles, CKMODE 0
	// E29: SIOXEN (CR bit 13, "enable 4-wire IO output") must be set or SIO2/SIO3 are never driven in quad mode
	// (with it clear, only IO0/IO1 carried data). qspi_siox = 0 reproduces that.
	QSPI2->CR = ( ( pre & 0xff ) << 24 ) | ( qspi_siox ? ( 1u << 13 ) : 0 ) | ( 3u << 8 ) | QSPI_CR_EN;   // FTHRES 4 bytes
}

static void qspi_release( void )
{
	QSPI2->CR = 0;
	static const uint8_t pins[6] = { PE10, PE11, PE12, PE13, PE14, PE15 };
	for( int i = 0; i < 6; i++ ) funPinMode( pins[i], GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	// E29: keep nCS high and SCK low between transfers (pull-up / pull-down): a floating nCS read as low started the
	// RP's next armed transfer early (first read after a failed write was all wrong).
	funPinMode( PE11, GPIO_CNF_IN_PUPD, GPIO_Speed_10MHz ); funDigitalWrite( PE11, FUN_HIGH );
	funPinMode( PE10, GPIO_CNF_IN_PUPD, GPIO_Speed_10MHz ); funDigitalWrite( PE10, FUN_LOW );
}

static uint32_t qspi_rd_got, qspi_rd_sr;
static void qspi_abort( void )
{
	QSPI2->CR |= QSPI_CR_ABORT;
	for( uint32_t g = 0; ( QSPI2->CR & QSPI_CR_ABORT ) && g < 1000000; g++ );
}
static void qspi_wait_idle( void )
{
	for( uint32_t g = 0; QSPI2->SR & QSPI_SR_BUSY; g++ ) if( g > 1000000 ) { qspi_abort(); break; }
}

// Indirect write, quad data phase only (no instruction/address/dummy). Returns us, or 0 on timeout.
RAMFN static uint32_t qspi_write( const uint32_t *p, uint32_t n )
{
	QSPI2->DLR = n - 1;
	QSPI2->CCR = ( 3u << 24 );   // DMODE quad, FMODE 00 indirect write
	uint32_t words = n / 4, i = 0, t0 = ticks(), guard = 0;
	while( i < words && i < 8 ) QSPI2->DR = p[i++];   // prefill the 32-byte FIFO
	QSPI2->CR |= QSPI_CR_START;
	while( i < words )
	{
		if( QSPI2->SR & QSPI_SR_FTF ) { QSPI2->DR = p[i++]; guard = 0; }
		else if( ++guard > 1000000 ) { qspi_abort(); return 0; }
	}
	guard = 0;
	while( !( QSPI2->SR & QSPI_SR_TCF ) ) if( ++guard > 1000000 ) { qspi_abort(); return 0; }
	uint32_t t1 = ticks();
	QSPI2->FCR = QSPI_FCR_CTCF;
	qspi_wait_idle();
	return t_us( t1 - t0 ) | 1;   // never 0 on success
}

RAMFN static uint32_t qspi_read( uint32_t *p, uint32_t n, uint32_t dcyc )
{
	QSPI2->DLR = n - 1;
	uint32_t t0 = ticks();
	QSPI2->CCR = ( 1u << 26 ) | ( 3u << 24 ) | ( ( dcyc & 31 ) << 18 );   // FMODE 01 indirect read, DMODE quad
	QSPI2->CR |= QSPI_CR_START;
	uint32_t words = n / 4, i = 0, guard = 0;
	while( i < words )
	{
		if( QSPI2->SR & QSPI_SR_FTF ) { p[i++] = QSPI2->DR; guard = 0; }
		else if( ++guard > 1000000 ) { qspi_rd_got = i; qspi_rd_sr = QSPI2->SR; qspi_abort(); return 0; }
	}
	qspi_rd_got = i;
	uint32_t t1 = ticks();
	guard = 0;
	while( !( QSPI2->SR & QSPI_SR_TCF ) ) if( ++guard > 1000000 ) break;
	QSPI2->FCR = QSPI_FCR_CTCF;
	qspi_wait_idle();
	return t_us( t1 - t0 ) | 1;
}

static void cmd_qspi( int rd, char *line )
{
	uint32_t n = parse_u( word( &line ), 4096 ), pre = parse_u( word( &line ), 7 ), seed = parse_u( word( &line ), 1 );
	uint32_t dcyc = parse_u( word( &line ), 0 );
	char *sx = word( &line );
	qspi_siox = sx ? parse_u( sx, 1 ) : 1;
	if( n > LBUF_BYTES ) n = LBUF_BYTES;
	n &= ~3u;
	qspi_setup( pre );
	uint32_t sck = FUNCONF_SYSTEM_CORE_CLOCK / ( pre + 1 );
	if( !rd )
	{
		fill_pattern( (uint8_t *)lbuf, n, seed );
		uint32_t us = qspi_write( lbuf, n );
		printf( "qspiw n %lu pre %lu sck %lu us %lu MBps %lu.%02lu sr %08lx\n", (unsigned long)n, (unsigned long)pre,
		        (unsigned long)sck, (unsigned long)us, (unsigned long)( us ? n / us : 0 ),
		        (unsigned long)( us ? ( n * 100 / us ) % 100 : 0 ), (unsigned long)QSPI2->SR );
	}
	else
	{
		memset( lbuf2, 0xa5, n );
		uint32_t us = qspi_read( lbuf2, n, dcyc );
		fill_pattern( (uint8_t *)lbuf, n, seed );
		const uint8_t *g = (const uint8_t *)lbuf2, *e = (const uint8_t *)lbuf;
		uint32_t bad = 0, first = 0xffffffff;
		for( uint32_t i = 0; i < n; i++ ) if( g[i] != e[i] ) { if( !bad ) first = i; bad++; }
		if( !us ) printf( "qspir timeout got %lu words sr %08lx\n", (unsigned long)qspi_rd_got, (unsigned long)qspi_rd_sr );
		printf( "qspir n %lu pre %lu sck %lu dcyc %lu us %lu MBps %lu.%02lu bad %lu first %ld got %02x exp %02x\n",
		        (unsigned long)n, (unsigned long)pre, (unsigned long)sck, (unsigned long)dcyc, (unsigned long)us,
		        (unsigned long)( us ? n / us : 0 ), (unsigned long)( us ? ( n * 100 / us ) % 100 : 0 ),
		        (unsigned long)bad, (long)first, bad ? g[first] : 0, bad ? e[first] : 0 );
	}
	qspi_release();
}

// ---------------------------------------------------------------- E30 LOGIC bus
// bit i of the LOGIC byte -> port pin: 0..3 PD12..15, 4 PD10, 5 PD11, 6 PC6, 7 PC7
static const uint8_t lpins[8] = { PD12, PD13, PD14, PD15, PD10, PD11, PC6, PC7 };
static uint32_t bshr_d( uint8_t v )
{
	uint32_t set = 0, clr = 0;
	static const uint8_t pd[6] = { 12, 13, 14, 15, 10, 11 };
	for( int i = 0; i < 6; i++ ) { if( ( v >> i ) & 1 ) set |= 1u << pd[i]; else clr |= 1u << pd[i]; }
	return set | ( clr << 16 );
}
static uint32_t bshr_c( uint8_t v )
{
	uint32_t set = 0, clr = 0;
	for( int i = 6; i < 8; i++ ) { if( ( v >> i ) & 1 ) set |= 1u << i; else clr |= 1u << i; }
	return set | ( clr << 16 );
}
static void lbus_out( void )
{
	for( int i = 0; i < 8; i++ ) funPinMode( lpins[i], GPIO_CNF_OUT_PP, GPIO_Speed_100MHz );
}
static void lbus_in( void )
{
	for( int i = 0; i < 8; i++ ) funPinMode( lpins[i], GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
}

// Gray sequence, one step per table entry: each step writes both ports (only one actually changes).
RAMFN static void lgray_run( const uint32_t *td, const uint32_t *tc, uint32_t steps, uint32_t dly )
{
	for( uint32_t k = 0; k < steps; k++ )
	{
		uint32_t i = k & 255;
		GPIOD->BSHR = td[i];
		GPIOC->BSHR = tc[i];
		for( volatile uint32_t d = 0; d < dly; d++ );
	}
}

RAMFN static void lskew_run( uint32_t n, uint32_t both, uint32_t dly )
{
	uint32_t d1 = bshr_d( 0xff ), d0 = bshr_d( 0 ), c1 = bshr_c( 0xff ), c0 = bshr_c( 0 );
	for( uint32_t k = 0; k < n; k++ )
	{
		GPIOD->BSHR = d1; if( both ) GPIOC->BSHR = c1;
		for( volatile uint32_t d = 0; d < dly; d++ );
		GPIOD->BSHR = d0; if( both ) GPIOC->BSHR = c0;
		for( volatile uint32_t d = 0; d < dly; d++ );
	}
}

// Sample PD and PC input registers n times (RP drives a Gray sequence). Stores the two 16-bit halves per sample.
RAMFN static void lcap_run( uint32_t *p, uint32_t n )
{
	for( uint32_t i = 0; i < n; i++ ) p[i] = ( GPIOD->INDR & 0xfc00 ) | ( GPIOC->INDR & 0xc0 );
}

static uint8_t lcap_byte( uint32_t w )
{
	return ( ( w >> 12 ) & 0xf ) | ( ( ( w >> 10 ) & 3 ) << 4 ) | ( ( ( w >> 6 ) & 3 ) << 6 );
}

static uint8_t gray_dec( uint8_t g )
{
	uint8_t b = g;
	for( int k = 1; k < 8; k++ ) b ^= g >> k;
	return b;
}

static uint32_t lpwm_div;
static void lpwm( uint32_t div )
{
	// TIM3_CH1 on PC6 (LOGIC6 -> RP GPIO18) AF2, f = timer clock / div; div 0 = off
	if( !div )
	{
		TIM3->CTLR1 = 0;
		funPinMode( PC6, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
		lpwm_div = 0;
		return;
	}
	RCC->HB1PCENR |= RCC_TIM3EN;
	TIM3->CTLR1 = 0;
	TIM3->PSC = 0;
	TIM3->ATRLR = div - 1;
	TIM3->CH1CVR = div / 2;
	TIM3->CHCTLR1 = 0x68;   // OC1M PWM1, preload
	TIM3->CCER = 1;
	TIM3->SWEVGR = 1;
	TIM3->CTLR1 = 0x81;     // ARPE, CEN
	funPinAF( PC6, 2 );
	funPinMode( PC6, GPIO_CNF_OUT_PP_AF, GPIO_Speed_100MHz );
	lpwm_div = div;
}

static void cmd_logic( const char *cmd, char *line )
{
	if( !strcmp( cmd, "lgray" ) )
	{
		// lgray <steps> [dly]: start at 0, hold, then step the Gray sequence (LOGIC0 goes high on step 1)
		uint32_t steps = parse_u( word( &line ), 20000 ), dly = parse_u( word( &line ), 0 );
		uint32_t *td = lbuf, *tc = lbuf + 256;
		for( int i = 0; i < 256; i++ ) { uint8_t g = i ^ ( i >> 1 ); td[i] = bshr_d( g ); tc[i] = bshr_c( g ); }
		GPIOD->BSHR = td[0]; GPIOC->BSHR = tc[0];
		lbus_out();
		Delay_Us( 50 );
		uint32_t t0 = ticks();
		lgray_run( td, tc, steps, dly );
		uint32_t us = t_us( ticks() - t0 );
		Delay_Us( 50 );
		lbus_in();
		printf( "lgray steps %lu dly %lu us %lu steps_per_us %lu.%02lu\n", (unsigned long)steps, (unsigned long)dly,
		        (unsigned long)us, (unsigned long)( us ? steps / us : 0 ), (unsigned long)( us ? ( steps * 100 / us ) % 100 : 0 ) );
	}
	else if( !strcmp( cmd, "lskew" ) )
	{
		// lskew <n> <both 0|1> [dly]: toggle LOGIC0..5 (one PD write) [+ LOGIC6..7 (PC write)] n times
		uint32_t n = parse_u( word( &line ), 2000 ), both = parse_u( word( &line ), 0 ), dly = parse_u( word( &line ), 20 );
		GPIOD->BSHR = bshr_d( 0 ); GPIOC->BSHR = bshr_c( 0 );
		lbus_out();
		Delay_Us( 50 );
		uint32_t t0 = ticks();
		lskew_run( n, both, dly );
		uint32_t us = t_us( ticks() - t0 );
		lbus_in();
		printf( "lskew n %lu both %lu dly %lu us %lu\n", (unsigned long)n, (unsigned long)both, (unsigned long)dly, (unsigned long)us );
	}
	else if( !strcmp( cmd, "lcap" ) )
	{
		// lcap <n>: sample the LOGIC inputs n times (RP drives `ldrv gray`), check the Gray steps are 0 or +1
		uint32_t n = parse_u( word( &line ), 16384 );
		if( n > LBUF_BYTES / 4 ) n = LBUF_BYTES / 4;
		lbus_in();
		uint32_t t0 = ticks();
		lcap_run( lbuf, n );
		uint32_t us = t_us( ticks() - t0 );
		uint32_t steps = 0, bad = 0, firstbad = 0xffffffff;
		uint8_t prev = gray_dec( lcap_byte( lbuf[0] ) );
		for( uint32_t i = 1; i < n; i++ )
		{
			uint8_t x = gray_dec( lcap_byte( lbuf[i] ) );
			uint8_t d = x - prev;
			if( !d ) continue;
			if( d != 1 ) { if( !bad ) firstbad = i; bad++; }
			steps++;
			prev = x;
		}
		printf( "lcap n %lu us %lu ksps %lu steps %lu bad %lu firstbad %ld\n", (unsigned long)n, (unsigned long)us,
		        (unsigned long)( us ? (uint64_t)n * 1000 / us : 0 ), (unsigned long)steps, (unsigned long)bad, (long)firstbad );
	}
	else if( !strcmp( cmd, "lpwm" ) )
	{
		lpwm( parse_u( word( &line ), 0 ) );
		printf( "lpwm div %lu hclk %lu\n", (unsigned long)lpwm_div, (unsigned long)FUNCONF_SYSTEM_CORE_CLOCK );
	}
}

// ---------------------------------------------------------------- E31 I2C2 slave
static volatile uint8_t i2c_reg[256];
static volatile uint8_t i2c_ptr, i2c_first;
static volatile uint32_t i2c_nev, i2c_nrx, i2c_ntx, i2c_nerr, i2c_nstop, i2c_naddr, i2c_var, i2c_nbadptr, i2c_lastptr;

void I2C2_EV_IRQHandler( void ) RAMFN __attribute__( ( interrupt ) );
void I2C2_EV_IRQHandler( void )
{
	// E31: variant 0 = read STAR2 on every event (as ch32fun's i2c_slave example), 1 = only when STAR1 shows ADDR.
	uint16_t s1 = I2C2->STAR1;
	i2c_nev++;
	// variant 2: a received byte still in DATAR belongs to the transaction before this ADDR: consume it first.
	if( i2c_var == 2 && ( s1 & I2C_STAR1_RXNE ) )
	{
		uint8_t b = I2C2->DATAR;
		if( i2c_first ) { i2c_ptr = b; i2c_first = 0; }
		else { i2c_reg[i2c_ptr++] = b; i2c_nrx++; }
		s1 &= ~I2C_STAR1_RXNE;
	}
	if( i2c_var != 1 ) { (void)I2C2->STAR2; if( s1 & I2C_STAR1_ADDR ) { i2c_first = 1; i2c_naddr++; } }
	else if( s1 & I2C_STAR1_ADDR ) { (void)I2C2->STAR2; i2c_first = 1; i2c_naddr++; }
	if( s1 & I2C_STAR1_RXNE )
	{
		uint8_t b = I2C2->DATAR;
		if( i2c_first ) { i2c_ptr = b; i2c_first = 0; }
		else { i2c_reg[i2c_ptr++] = b; i2c_nrx++; }
	}
	if( s1 & I2C_STAR1_TXE )
	{
		if( i2c_first ) { i2c_first = 0; if( i2c_ptr ) { i2c_nbadptr++; i2c_lastptr = i2c_ptr; } }   // first byte of a read
		I2C2->DATAR = i2c_reg[i2c_ptr++];
		i2c_ntx++;
	}
	if( s1 & I2C_STAR1_STOPF ) { I2C2->CTLR1 &= ~I2C_CTLR1_STOP; i2c_nstop++; }
}

void I2C2_ER_IRQHandler( void ) RAMFN __attribute__( ( interrupt ) );
void I2C2_ER_IRQHandler( void )
{
	uint16_t s1 = I2C2->STAR1;
	i2c_nerr++;
	I2C2->STAR1 = s1 & ~( I2C_STAR1_BERR | I2C_STAR1_ARLO | I2C_STAR1_AF | I2C_STAR1_OVR );
}

static void i2cs( int on )
{
	if( !on )
	{
		NVIC_DisableIRQ( I2C2_EV_IRQn );
		NVIC_DisableIRQ( I2C2_ER_IRQn );
		I2C2->CTLR1 = 0;
		funPinMode( PB10, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
		funPinMode( PB11, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
		return;
	}
	RCC->HB2PCENR |= RCC_HB2Periph_GPIOB | RCC_HB2Periph_AFIO;
	RCC->HB1PCENR |= RCC_I2C2EN;
	RCC->HB1PRSTR |= RCC_I2C2EN;
	RCC->HB1PRSTR &= ~RCC_I2C2EN;
	funPinAF( PB10, 4 );
	funPinAF( PB11, 4 );
	funPinMode( PB10, GPIO_CNF_OUT_OD_AF, GPIO_Speed_50MHz );
	funPinMode( PB11, GPIO_CNF_OUT_OD_AF, GPIO_Speed_50MHz );
	i2c_nev = i2c_nrx = i2c_ntx = i2c_nerr = i2c_nstop = i2c_naddr = i2c_nbadptr = i2c_lastptr = 0;
	memset( (void *)i2c_reg, 0, sizeof i2c_reg );
	I2C2->CTLR1 = I2C_CTLR1_SWRST;
	I2C2->CTLR1 = 0;
	I2C2->CTLR2 = 48 | I2C_CTLR2_ITBUFEN | I2C_CTLR2_ITEVTEN | I2C_CTLR2_ITERREN;   // FREQ field max 60 (RM); HCLK 96 MHz
	I2C2->OADDR1 = 0x42 << 1;
	I2C2->OADDR2 = 0;
	NVIC_EnableIRQ( I2C2_EV_IRQn );
	NVIC_EnableIRQ( I2C2_ER_IRQn );
	I2C2->CTLR1 = I2C_CTLR1_PE;
	I2C2->CTLR1 |= I2C_CTLR1_ACK;
}

// ---------------------------------------------------------------- E32 latency
static volatile uint32_t lat_cnt;

void EXTI15_8_IRQHandler( void ) RAMFN __attribute__( ( interrupt ) );
void EXTI15_8_IRQHandler( void )
{
	GPIOB->BSHR = ( GPIOD->INDR & ( 1u << 10 ) ) ? ( 1u << 14 ) : ( 1u << ( 14 + 16 ) );
	EXTI->INTFR = 1u << 10;
	lat_cnt++;
}

RAMFN static uint32_t lat_poll( uint32_t edges, uint32_t tmo_ticks )
{
	uint32_t last = GPIOD->INDR & ( 1u << 10 ), n = 0, t0 = SysTick->CNT;
	while( n < edges )
	{
		uint32_t v = GPIOD->INDR & ( 1u << 10 );
		GPIOB->BSHR = v ? ( 1u << 14 ) : ( 1u << ( 14 + 16 ) );
		if( v != last ) { n++; last = v; t0 = SysTick->CNT; }
		else if( SysTick->CNT - t0 > tmo_ticks ) break;
	}
	return n;
}

static void lat_exti( int on )
{
	if( on )
	{
		RCC->HB2PCENR |= RCC_HB2Periph_AFIO;
		AFIO->EXTICR2 = ( AFIO->EXTICR2 & ~0xf00u ) | 0x300u;   // EXTI10 = PD10
		EXTI->RTENR |= 1u << 10;
		EXTI->FTENR |= 1u << 10;
		EXTI->INTFR = 1u << 10;
		EXTI->INTENR |= 1u << 10;
		NVIC_EnableIRQ( EXTI15_8_IRQn );
	}
	else
	{
		NVIC_DisableIRQ( EXTI15_8_IRQn );
		EXTI->INTENR &= ~( 1u << 10 );
		EXTI->RTENR &= ~( 1u << 10 );
		EXTI->FTENR &= ~( 1u << 10 );
	}
}

static void cmd_lat( char *line )
{
	// lat <irq|poll|sleep|stop|stoplp> <edges>: answer each LOGIC4 (PD10) edge on MARK (PB14), return after <edges>
	// edges or ~5 s without an edge (irq/poll). The RP measures with `lat`. stop/stoplp: Stop mode (LPDS 0/1),
	// clocks rebuilt by SystemInit() after each wake-up.
	char *mode = word( &line );
	uint32_t edges = parse_u( word( &line ), 200 );
	if( !mode ) { printf( "err arg\n" ); return; }
	RCC->HB2PCENR |= RCC_HB2Periph_GPIOB | RCC_HB2Periph_GPIOD;
	funPinMode( PD10, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	GPIOB->BSHR = 1u << ( 14 + 16 );
	funPinMode( PB14, GPIO_CNF_OUT_PP, GPIO_Speed_100MHz );
	lat_cnt = 0;
	uint32_t got = 0, sws = 0, cst0 = 0, cst1 = 0;
	uint32_t t0 = SysTick->CNT;
	if( !strcmp( mode, "poll" ) ) got = lat_poll( edges, DELAY_MS_TIME * 5000 );
	else if( !strcmp( mode, "irq" ) )
	{
		lat_exti( 1 );
		uint32_t last = 0, tl = SysTick->CNT;
		while( lat_cnt < edges )
		{
			if( lat_cnt != last ) { last = lat_cnt; tl = SysTick->CNT; }
			else if( SysTick->CNT - tl > DELAY_MS_TIME * 5000 ) break;
		}
		got = lat_cnt;
		lat_exti( 0 );
	}
	else if( !strcmp( mode, "sleep" ) )
	{
		lat_exti( 1 );
		PFIC->SCTLR &= ~( 1u << 2 );
		while( lat_cnt < edges ) __WFI();
		got = lat_cnt;
		lat_exti( 0 );
	}
	else if( !strcmp( mode, "stop" ) || !strcmp( mode, "stoplp" ) )
	{
		RCC->HB1PCENR |= RCC_PWREN;
		if( mode[4] ) PWR->CTLR |= 1u; else PWR->CTLR &= ~1u;   // LPDS
		cst0 = *(volatile uint32_t *)0xE000E780;
		cst1 = *(volatile uint32_t *)0xE000E784;
		lat_exti( 1 );
		while( lat_cnt < edges )
		{
			PFIC->SCTLR |= 1u << 2;
			__WFI();
			PFIC->SCTLR &= ~( 1u << 2 );
			sws |= RCC->CFGR0 & RCC_SWS;   // clock in use right after the wake-up (HSI if Stop happened)
			SystemInit();
			FLASH->ACTLR = ( FLASH->ACTLR & ~3u ) | RP417_FLASH_SCK;
		}
		got = lat_cnt;
		lat_exti( 0 );
		PWR->CTLR &= ~1u;
	}
	else { printf( "err mode\n" ); funPinMode( PB14, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz ); return; }
	uint32_t ms = t_us( SysTick->CNT - t0 ) / 1000;
	Delay_Ms( 100 );   // the RP is still in its measuring loop (its UART FIFO is only 32 bytes)
	funPinMode( PB14, GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );
	printf( "lat %s edges %lu got %lu ms %lu sws_or %lx cstar0 %08lx cstar1 %08lx\n", mode, (unsigned long)edges,
	        (unsigned long)got, (unsigned long)ms, (unsigned long)sws, (unsigned long)cst0, (unsigned long)cst1 );
}

// ---------------------------------------------------------------- E34 CRC / ECDC / RNG
static uint32_t sw_crc( const uint32_t *p, uint32_t n )
{
	uint32_t c = 0xffffffff;
	for( uint32_t i = 0; i < n; i++ )
	{
		c ^= p[i];
		for( int b = 0; b < 32; b++ ) c = ( c & 0x80000000u ) ? ( c << 1 ) ^ 0x04C11DB7u : c << 1;
	}
	return c;
}

RAMFN static uint32_t hw_crc( const uint32_t *p, uint32_t n )
{
	CRC->CTLR = 1;
	for( uint32_t i = 0; i < n; i++ ) CRC->DATAR = p[i];
	return CRC->DATAR;
}

static void cmd_crc( char *line )
{
	uint32_t n = parse_u( word( &line ), 16384 ), seed = parse_u( word( &line ), 1 );
	if( n > LBUF_BYTES / 4 ) n = LBUF_BYTES / 4;
	RCC->HBPCENR |= RCC_CRCEN;
	uint32_t v[32];
	for( int i = 0; i < 32; i++ ) v[i] = ( ( 4 * i + 1 ) << 24 ) | ( ( 4 * i + 2 ) << 16 ) | ( ( 4 * i + 3 ) << 8 ) | ( 4 * i + 4 );
	uint32_t hv = hw_crc( v, 32 ), sv = sw_crc( v, 32 );
	fill_pattern( (uint8_t *)lbuf, n * 4, seed );
	uint32_t t0 = ticks();
	__asm__ volatile( "" ::: "memory" );
	uint32_t h = hw_crc( lbuf, n );
	__asm__ volatile( "" : "+r"( h ) :: "memory" );
	uint32_t th = ticks() - t0;
	t0 = ticks();
	__asm__ volatile( "" ::: "memory" );
	uint32_t s = sw_crc( lbuf, n );   // bitwise, from flash (reference only)
	__asm__ volatile( "" : "+r"( s ) :: "memory" );
	uint32_t ts = ticks() - t0;
	printf( "crc vec %08lx sw %08lx (exp 199ac3ca) buf %lu words hw %08lx sw %08lx hw_us %lu sw_us %lu\n", (unsigned long)hv,
	        (unsigned long)sv, (unsigned long)n, (unsigned long)h, (unsigned long)s, (unsigned long)t_us( th ),
	        (unsigned long)t_us( ts ) );
}

static void ecdc_init( int aes, uint32_t clkcfg )
{
	RCC->HB2PCENR |= RCC_ECDCEN;
	ECDC->CTRL |= ECDC_ECDC_SM4_CLOCK_EN;
	// clkcfg: 0 = PLLCLK direct (CLOCK_SELECT), else CLKDIV = clkcfg (PLLCLK / div; must give >= HCLK)
	uint32_t c = ECDC->CTRL & ~( ECDC_CLKDIV_MASK | ECDC_CLOCK_SELECT );
	c |= clkcfg ? ( ( clkcfg & 7 ) << 4 ) : ECDC_CLOCK_SELECT;
	ECDC->CTRL = c;
	ECDC->INT_FG = 0xff;
	ECDC->CTRL &= ~( ECDC_WRSRAM_EN | ECDC_ALGRM_MOD | ECDC_CIPHER_MOD | ECDC_KLEN_MASK | ECDC_DAT_MOD | ECDC_KEYEX_EN |
	                 ECDC_MODE_SEL | ECDC_NORMAL_EN );
	ECDC->CTRL |= ( aes ? ECDC_ALGRM_MOD : 0 ) | ECDC_DAT_MOD;   // ECB, 128-bit key, big-endian
}

static void ecdc_key( const uint32_t k[4] )   // k[0] = first 4 key bytes (big-endian word)
{
	ECDC->KEY_127T96 = k[0]; ECDC->KEY_95T64 = k[1]; ECDC->KEY_63T32 = k[2]; ECDC->KEY_31T0 = k[3];
	ECDC->CTRL |= ECDC_KEYEX_EN;
	for( volatile int i = 0; i < 2000; i++ );
	ECDC->CTRL &= ~ECDC_KEYEX_EN;
}

static inline uint32_t bswap( uint32_t x ) { return ( x >> 24 ) | ( ( x >> 8 ) & 0xff00 ) | ( ( x << 8 ) & 0xff0000 ) | ( x << 24 ); }

RAMFN static int ecdc_block( const uint32_t in[4], uint32_t out[4], int dec )
{
	if( dec ) ECDC->CTRL |= ECDC_MODE_SEL; else ECDC->CTRL &= ~ECDC_MODE_SEL;
	ECDC->CTRL |= ECDC_NORMAL_EN;
	// E34: the single-block data input is taken fully byte-reversed (unlike the key and the result registers):
	// FIPS-197 C.1 only comes out with the block written reversed, word order and bytes (checked against Python).
	ECDC->SGSD_127T96 = bswap( in[3] ); ECDC->SGSD_95T64 = bswap( in[2] );
	ECDC->SGSD_63T32 = bswap( in[1] ); ECDC->SGSD_31T0 = bswap( in[0] );
	uint32_t g = 0;
	while( !( ECDC->INT_FG & ECDC_IF_SINGLE ) ) if( ++g > 100000 ) return -1;
	ECDC->INT_FG = ECDC_IF_SINGLE;
	out[0] = ECDC->SGRT_127T96; out[1] = ECDC->SGRT_95T64; out[2] = ECDC->SGRT_63T32; out[3] = ECDC->SGRT_31T0;
	return 0;
}

// RAM block mode: n16 blocks of 16 bytes from src to dst (32-byte aligned SRAM). Returns us or 0.
static uint32_t ecdc_ram( const uint32_t *src, uint32_t *dst, uint32_t n16, int dec )
{
	ECDC->CTRL &= ~( ECDC_DAT_MOD | ECDC_NORMAL_EN );
	if( dec ) ECDC->CTRL |= ECDC_MODE_SEL; else ECDC->CTRL &= ~ECDC_MODE_SEL;
	ECDC->CTRL |= ECDC_WRSRAM_EN | ECDC_NORMAL_EN;
	ECDC->INT_FG = 0xff;
	ECDC->DST_ADDR = (uint32_t)dst;
	ECDC->SRC_ADDR = (uint32_t)src;
	uint32_t t0 = ticks(), g = 0;
	ECDC->SRAM_LEN = n16;
	while( !( ECDC->INT_FG & ECDC_IF_WRSRAM ) ) if( ++g > 10000000 ) return 0;
	uint32_t t1 = ticks();
	ECDC->INT_FG = ECDC_IF_WRSRAM;
	ECDC->CTRL &= ~( ECDC_WRSRAM_EN | ECDC_NORMAL_EN );
	ECDC->CTRL |= ECDC_DAT_MOD;
	return t_us( t1 - t0 ) | 1;
}

static void cmd_ecdc( int aes, char *line )
{
	// aes|sm4 [clkcfg] [nblocks] [seed]: standard test vector (one block), block-mode throughput, RAM mode
	// throughput + CRC of the ciphertext of the xorshift pattern (host recomputes it), decrypt round trip.
	uint32_t clk = parse_u( word( &line ), 2 ), nb = parse_u( word( &line ), 1024 ), seed = parse_u( word( &line ), 1 );
	if( nb > LBUF_BYTES / 16 ) nb = LBUF_BYTES / 16;
	static const uint32_t aes_k[4] = { 0x00010203, 0x04050607, 0x08090a0b, 0x0c0d0e0f };
	static const uint32_t aes_p[4] = { 0x00112233, 0x44556677, 0x8899aabb, 0xccddeeff };   // FIPS-197 C.1
	static const uint32_t sm4_k[4] = { 0x01234567, 0x89abcdef, 0xfedcba98, 0x76543210 };   // GB/T 32907 A.1
	const uint32_t *k = aes ? aes_k : sm4_k, *p = aes ? aes_p : sm4_k;
	ecdc_init( aes, clk );
	ecdc_key( k );
	uint32_t c[4] = { 0 }, d[4] = { 0 };
	int r = ecdc_block( p, c, 0 );
	r |= ecdc_block( c, d, 1 );
	printf( "%s vec ct %08lx%08lx%08lx%08lx dec_ok %d r %d\n", aes ? "aes" : "sm4", (unsigned long)c[0], (unsigned long)c[1],
	        (unsigned long)c[2], (unsigned long)c[3], !memcmp( d, p, 16 ), r );
	// single-block throughput (CPU writes/reads registers)
	uint32_t t0 = ticks();
	for( uint32_t i = 0; i < nb; i++ ) ecdc_block( p, c, 0 );
	uint32_t us1 = t_us( ticks() - t0 );
	// RAM mode on the xorshift pattern (key = the test key), CRC of the ciphertext, round trip
	RCC->HBPCENR |= RCC_CRCEN;
	fill_pattern( (uint8_t *)lbuf, nb * 16, seed );
	uint32_t us2 = ecdc_ram( lbuf, lbuf2, nb, 0 );
	uint32_t crc_ct = hw_crc( lbuf2, nb * 4 );
	uint32_t w0 = lbuf2[0], w1 = lbuf2[1], w2 = lbuf2[2], w3 = lbuf2[3];
	memset( lbuf, 0, nb * 16 );
	uint32_t us3 = ecdc_ram( lbuf2, lbuf, nb, 1 );
	uint32_t s = seed, bad = 0;
	const uint8_t *q = (const uint8_t *)lbuf;
	for( uint32_t i = 0; i < nb * 16; i++ ) if( q[i] != ( xs32( &s ) & 0xff ) ) bad++;
	printf( "%s clk %lu blocks %lu single_us %lu ram_enc_us %lu ram_dec_us %lu ct0 %08lx %08lx %08lx %08lx crc_ct %08lx rt_bad %lu\n",
	        aes ? "aes" : "sm4", (unsigned long)clk, (unsigned long)nb, (unsigned long)us1, (unsigned long)us2,
	        (unsigned long)us3, (unsigned long)w0, (unsigned long)w1, (unsigned long)w2, (unsigned long)w3,
	        (unsigned long)crc_ct, (unsigned long)bad );
}

static void cmd_rng( char *line )
{
	// rng [words] [src 0 sysclk|1 pll]: throughput, monobit, byte chi-square (x100), longest run of equal bits
	uint32_t n = parse_u( word( &line ), 16384 ), src = parse_u( word( &line ), 0 );
	if( n > LBUF_BYTES / 4 ) n = LBUF_BYTES / 4;
	RCC->HBPCENR |= RCC_RNGEN;
	if( src ) RCC->CFGR2 |= RCC_RNGSRC; else RCC->CFGR2 &= ~RCC_RNGSRC;
	RNG->CR = 0;
	RNG->SR = 0;
	RNG->CR = RNG_CR_RNGEN;
	char *dump = word( &line );
	uint32_t dly = parse_u( word( &line ), 0 );   // us between reads (more seeds per word)
	uint32_t errs = 0, t0 = ticks();
	for( uint32_t i = 0; i < n; i++ )
	{
		uint32_t g = 0;
		if( dly ) Delay_Us( dly );
		while( !( RNG->SR & RNG_SR_DRDY ) ) if( ++g > 1000000 ) { printf( "err rng timeout sr %08lx\n", (unsigned long)RNG->SR ); return; }
		if( RNG->SR & ( RNG_SR_SEIS | RNG_SR_CEIS ) ) { errs++; RNG->SR = 0; }
		lbuf[i] = RNG->DR;
	}
	uint32_t us = t_us( ticks() - t0 );
	if( dump )   // rng <n> <src> <k>: print the first k words (hex) for host-side analysis
	{
		uint32_t k = parse_u( dump, 0 );
		for( uint32_t i = 0; i < k && i < n; i++ ) printf( "%08lx%c", (unsigned long)lbuf[i], ( i % 8 == 7 ) ? '\n' : ' ' );
		printf( "\n" );
	}
	uint32_t ones = 0, hist[256], run = 0, maxrun = 0, last = 2, eq = 0;
	memset( hist, 0, sizeof hist );
	const uint8_t *b = (const uint8_t *)lbuf;
	for( uint32_t i = 0; i < n * 4; i++ )
	{
		hist[b[i]]++;
		for( int k = 0; k < 8; k++ )
		{
			uint32_t bit = ( b[i] >> k ) & 1;
			ones += bit;
			if( bit == last ) { if( ++run > maxrun ) maxrun = run; }
			else { run = 1; last = bit; }
		}
	}
	for( uint32_t i = 1; i < n; i++ ) if( lbuf[i] == lbuf[i - 1] ) eq++;
	uint64_t exp100 = (uint64_t)n * 4 * 100 / 256, chi = 0;   // x100 fixed point
	for( int i = 0; i < 256; i++ )
	{
		int64_t dd = (int64_t)hist[i] * 100 - (int64_t)exp100;
		chi += (uint64_t)( dd * dd ) / exp100;
	}
	printf( "rng words %lu src %lu us %lu ones %lu of %lu chi2 %lu.%02lu (255 dof) maxrun %lu eqwords %lu errs %lu sr %08lx\n",
	        (unsigned long)n, (unsigned long)src, (unsigned long)us, (unsigned long)ones, (unsigned long)( n * 32 ),
	        (unsigned long)( chi / 100 ), (unsigned long)( chi % 100 ), (unsigned long)maxrun, (unsigned long)eq,
	        (unsigned long)errs, (unsigned long)RNG->SR );
	RNG->CR = 0;
}

// ---------------------------------------------------------------- dispatcher
int links_cmd( const char *cmd, char *arg, char *line )
{
	// arg = first word (already split by the caller), line = the rest. Rebuild "arg rest" for our own parser.
	static char buf[64];
	snprintf( buf, sizeof buf, "%s %s", arg ? arg : "", line ? line : "" );
	char *l = buf;
	if( !strcmp( cmd, "qspiw" ) ) cmd_qspi( 0, l );
	else if( !strcmp( cmd, "qspir" ) ) cmd_qspi( 1, l );
	else if( !strcmp( cmd, "lgray" ) || !strcmp( cmd, "lskew" ) || !strcmp( cmd, "lcap" ) || !strcmp( cmd, "lpwm" ) ) cmd_logic( cmd, l );
	else if( !strcmp( cmd, "i2cs" ) )
	{
		char *a = word( &l );
		if( a && !strcmp( a, "on" ) ) { i2c_var = parse_u( word( &l ), 0 ); i2cs( 1 ); }
		else if( a && !strcmp( a, "off" ) ) i2cs( 0 );
		printf( "i2cs badptr %lu last %lu var %lu cr1 %04x sr1 %04x sr2 %04x addr %lu ev %lu rx %lu tx %lu stop %lu err %lu\n", (unsigned long)i2c_nbadptr, (unsigned long)i2c_lastptr,
		        (unsigned long)i2c_var, I2C2->CTLR1, I2C2->STAR1, I2C2->STAR2, (unsigned long)i2c_naddr, (unsigned long)i2c_nev, (unsigned long)i2c_nrx, (unsigned long)i2c_ntx, (unsigned long)i2c_nstop,
		        (unsigned long)i2c_nerr );
	}
	else if( !strcmp( cmd, "lat" ) ) cmd_lat( l );
	else if( !strcmp( cmd, "crc" ) ) cmd_crc( l );
	else if( !strcmp( cmd, "aes" ) ) cmd_ecdc( 1, l );
	else if( !strcmp( cmd, "sm4" ) ) cmd_ecdc( 0, l );
	else if( !strcmp( cmd, "rng" ) ) cmd_rng( l );
	else return 0;
	return 1;
}
