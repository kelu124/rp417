// rp417 — E13 (D90): start the V5F core (ch32fun StartV5F) and talk to it through a shared-RAM mailbox.
// The V5F must not print: our _write drives USART1 for the V3F console (ch32fun's own putchar would send hart 1 to
// USART6 on PA12 = J2 D+). The V3F times everything with SysTick.
#include "ch32fun.h"
#include "v5f.h"

// E19/E20 (D97, D98): keep the mailbox out of the 128 KB shared-SRAM block that holds the V3F's RAM code: there, a
// polling V5F slowed V3F RAM code 2.1x. Split layout: block 3 (zeroed in main()); unsplit: .bss, a later block.
// Defaults are set in v5f_start(): an initializer would move it into .data, next to the code.
SRAM_BLK( 3 ) volatile v5f_mbox_t v5f_mb __attribute__( ( aligned( 64 ) ) );   // block 3 (E20), zeroed in main()

static inline uint32_t rd_mcycle( void ) { uint32_t v; __asm volatile( "csrr %0, mcycle" : "=r"( v ) ); return v; }

// Same ALU benchmark on both cores: xorshift32 over n iterations (no memory traffic).
uint32_t v5f_bench_alu( uint32_t n )
{
	uint32_t x = 0x12345678u, s = 0;
	for( uint32_t i = 0; i < n; i++ ) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; s += x; }
	return s;
}
__ITCM uint32_t v5f_bench_alu_itcm( uint32_t n )
{
	uint32_t x = 0x12345678u, s = 0;
	for( uint32_t i = 0; i < n; i++ ) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; s += x; }
	return s;
}
// Same loop placed in shared RAM (.data is copied from flash at reset): V3F fetch from RAM vs flash.
__attribute__( ( section( ".data.ramcode" ), noinline ) ) uint32_t v5f_bench_alu_ram( uint32_t n )
{
	uint32_t x = 0x12345678u, s = 0;
	for( uint32_t i = 0; i < n; i++ ) { x ^= x << 13; x ^= x >> 17; x ^= x << 5; s += x; }
	return s;
}
// Memory benchmark: sum of 32-bit words of a shared-RAM buffer, `rounds` times.
uint32_t v5f_bench_mem( const volatile uint32_t *p, uint32_t words, uint32_t rounds )
{
	uint32_t s = 0;
	for( uint32_t r = 0; r < rounds; r++ ) for( uint32_t i = 0; i < words; i++ ) s += p[i];
	return s;
}

// E17 (D95): check every sample of a DVP stream living in a ring of R slots x chunk samples (dvp_buf), following the
// V3F's chunk counter. Chunk k is safe to read while the DMA has not come back to its slot: the DVP writes chunk dvp_k
// and has chunk dvp_k + 1 armed, so k must stay > dvp_k + 1 - R; dvp_k is read again after the check and a chunk is
// counted in chk_over if it could have been overwritten meanwhile. Two 10-bit samples per 32-bit word (low = earlier).
// Runs from flash (V5F I-cache), data from shared RAM (no V5F D-cache: RM V1.8 §1, I-cache only, CSR 0xBC2).
__attribute__( ( optimize( "O2" ) ) ) static void v5f_dvp_check( void )
{
	const uint16_t *base = (const uint16_t *)v5f_mb.arg0, *base1 = (const uint16_t *)v5f_mb.dvp_base1;
	uint32_t chunk = v5f_mb.arg1, R = v5f_mb.arg2, k = 0, bad = 0, first = 0xffffffffu, lagmax = 0, over = 0, busy = 0;
	uint32_t e = 0xffffffffu;   // expected next sample; unknown before the first one
	v5f_mb.chk_bad = 0; v5f_mb.chk_first = first; v5f_mb.chk_lagmax = 0; v5f_mb.chk_over = 0; v5f_mb.chk_busy = 0;
	while( 1 )
	{
		uint32_t kk = v5f_mb.dvp_k;
		if( k >= kk )
		{
			if( v5f_mb.dvp_stop && k >= v5f_mb.dvp_k ) break;
			for( uint32_t j = v5f_mb.chk_idle; j; j-- ) __asm volatile( "nop" );   // E17: never spin on shared RAM (see v5f.h)
			continue;
		}
		if( kk - k > lagmax ) lagmax = kk - k;
		uint32_t c0 = rd_mcycle();
		uint32_t s = k % R;
		const uint32_t *p = (const uint32_t *)( base1 ? ( ( s & 1 ) ? base1 : base ) + ( s >> 1 ) * chunk : base + s * chunk );
		uint32_t nb = 0, n = chunk / 2;
		if( e == 0xffffffffu ) e = p[0] & 0x3ff;
		// expected word: samples e (low) and e + 1 (high), mod 1024; next word = + 0x00020002, masked
		uint32_t x = e | ( ( ( e + 1 ) & 0x3ff ) << 16 );
#define CHK1( w ) do { uint32_t w_ = ( w ); \
			if( __builtin_expect( w_ != x, 0 ) ) { \
				if( first == 0xffffffffu ) first = k * chunk + 2 * ( i + j_ ); \
				nb += ( ( w_ & 0xffff ) != ( x & 0xffff ) ) + ( ( w_ >> 16 ) != ( x >> 16 ) ); \
				uint32_t h_ = w_ >> 16; x = ( ( h_ + 1 ) & 0x3ff ) | ( ( ( h_ + 2 ) & 0x3ff ) << 16 ); \
			} else x = ( x + 0x00020002u ) & 0x03ff03ffu; } while( 0 )
		uint32_t i = 0;
		for( ; i + 4 <= n; i += 4 )
		{
			uint32_t w0 = p[i], w1 = p[i + 1], w2 = p[i + 2], w3 = p[i + 3], j_;
			j_ = 0; CHK1( w0 ); j_ = 1; CHK1( w1 ); j_ = 2; CHK1( w2 ); j_ = 3; CHK1( w3 );
		}
		for( uint32_t j_ = 0; i < n; i++ ) CHK1( p[i] );
#undef CHK1
		e = x & 0x3ff;
		if( v5f_mb.dvp_k - k >= R - 1 ) over++;
		bad += nb;
		busy += rd_mcycle() - c0;
		k++;
		v5f_mb.chk_k = k; v5f_mb.chk_bad = bad; v5f_mb.chk_first = first;   // live, so a lagging run still reports
		v5f_mb.chk_lagmax = lagmax; v5f_mb.chk_over = over; v5f_mb.chk_busy = busy;
	}
	v5f_mb.chk_bad = bad; v5f_mb.chk_first = first; v5f_mb.chk_lagmax = lagmax; v5f_mb.chk_over = over; v5f_mb.chk_busy = busy;
}

// E23 (D102): V5F owns the DVP ring (peripheral access from hart 1). Re-arm first (deadline: one chunk time), then check
// the finished chunk; a chunk whose ROW_DONE was missed is overwritten and shows up as bad samples.
__attribute__( ( optimize( "O2" ) ) ) static void v5f_dvp_run( void )
{
	uint32_t base = v5f_mb.arg0, chunk = v5f_mb.arg1, R = v5f_mb.arg2, k = 0, bad = 0, first = 0xffffffffu, busy = 0, f = 0;
	uint32_t e = 0xffffffffu, c_first = 0, c_last = 0;
	v5f_mb.chk_bad = 0; v5f_mb.chk_first = first; v5f_mb.chk_busy = 0; v5f_mb.dvp_span = 0;
	uint32_t pause = v5f_mb.chk_idle;   // E23b: nops between two polls of DVP->IFR (0 = back-to-back)
	while( !v5f_mb.dvp_stop )
	{
		uint32_t i = DVP->IFR;
		if( !i ) { for( uint32_t j = pause; j; j-- ) __asm volatile( "nop" ); continue; }
		DVP->IFR = i; f |= i;
		if( !( i & RB_DVP_IF_ROW_DONE ) ) continue;
		uint32_t c0 = rd_mcycle();
		if( !k ) c_first = c0;
		c_last = c0;
		uint32_t a = base + ( ( k + 2 ) % R ) * chunk * 2u;
		if( k & 1 ) DVP->DMA_BUF1 = a; else DVP->DMA_BUF0 = a;
		const uint32_t *p = (const uint32_t *)( base + ( k % R ) * chunk * 2u );
		uint32_t nb = 0, n = chunk / 2;
		if( e == 0xffffffffu ) e = p[0] & 0x3ff;
		uint32_t x = e | ( ( ( e + 1 ) & 0x3ff ) << 16 );
		for( uint32_t j = 0; j < n; j++ )
		{
			uint32_t w = p[j];
			if( __builtin_expect( w != x, 0 ) )
			{
				if( first == 0xffffffffu ) first = k * chunk + 2 * j;
				nb += ( ( w & 0xffff ) != ( x & 0xffff ) ) + ( ( w >> 16 ) != ( x >> 16 ) );
				uint32_t h = w >> 16; x = ( ( h + 1 ) & 0x3ff ) | ( ( ( h + 2 ) & 0x3ff ) << 16 );
			}
			else x = ( x + 0x00020002u ) & 0x03ff03ffu;
		}
		e = x & 0x3ff;
		bad += nb;
		k++;
		busy += rd_mcycle() - c0;
		v5f_mb.dvp_k = k;
	}
	v5f_mb.dvp_k = k; v5f_mb.chk_k = k; v5f_mb.chk_bad = bad; v5f_mb.chk_first = first; v5f_mb.chk_busy = busy;
	v5f_mb.dvp_span = c_last - c_first; v5f_mb.result = f;
}

static int v5f_entry( void )
{
	v5f_mb.hart = __get_MHARTID();
	v5f_mb.sp = __get_SP();
	v5f_mb.magic = V5F_MAGIC;
	while( 1 )
	{
		v5f_mb.loops++;
		v5f_mb.mcycle = rd_mcycle();
		for( uint32_t k = v5f_mb.idle_nops; k; k-- ) __asm volatile( "nop" );   // pace the mailbox polling (shared-bus load)
		uint32_t c = v5f_mb.cmd;
		if( !c ) continue;
		uint32_t c0 = rd_mcycle(), r = 0;
		if( c == 1 ) r = v5f_bench_alu( v5f_mb.arg0 );
		else if( c == 2 ) r = v5f_bench_alu_itcm( v5f_mb.arg0 );
		else if( c == 4 ) r = v5f_bench_alu_ram( v5f_mb.arg0 );
		else if( c == V5F_CMD_DVPCHECK ) v5f_dvp_check();
		else if( c == V5F_CMD_DVPRUN ) { v5f_dvp_run(); v5f_mb.cmd = 0; v5f_mb.done++; continue; }   // keeps result = flags
		else if( c == 3 ) r = v5f_bench_mem( (const volatile uint32_t *)v5f_mb.arg1, v5f_mb.arg0, v5f_mb.arg2 );
		v5f_mb.cycles = rd_mcycle() - c0;
		v5f_mb.result = r;
		v5f_mb.cmd = 0;
		v5f_mb.done++;
	}
	return 0;
}

void v5f_start( void )
{
	if( v5f_mb.magic != V5F_MAGIC ) { v5f_mb.idle_nops = V5F_IDLE_DEFAULT; v5f_mb.chk_idle = V5F_CHK_IDLE_DEFAULT; }
	StartV5F( v5f_entry );
}
