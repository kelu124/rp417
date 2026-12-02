// rp417 — E13 (D90): start the V5F core (ch32fun StartV5F) and talk to it through a shared-RAM mailbox.
// The V5F must not print: our _write drives USART1 for the V3F console (ch32fun's own putchar would send hart 1 to
// USART6 on PA12 = J2 D+). The V3F times everything with SysTick.
#include "ch32fun.h"
#include "v5f.h"

volatile v5f_mbox_t v5f_mb __attribute__( ( aligned( 64 ) ) );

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
		else if( c == 3 ) r = v5f_bench_mem( (const volatile uint32_t *)v5f_mb.arg1, v5f_mb.arg0, v5f_mb.arg2 );
		v5f_mb.cycles = rd_mcycle() - c0;
		v5f_mb.result = r;
		v5f_mb.cmd = 0;
		v5f_mb.done++;
	}
	return 0;
}

void v5f_start( void ) { StartV5F( v5f_entry ); }
