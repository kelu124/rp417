// rp417 — DVP capture test (E1): the RP counter (or the ADC10065) on DVP D0..D9 + PCLK, CH32H417 DVP in 10-bit JPEG
// mode, DMA ping-pong (BUF0/BUF1) re-pointed after each buffer into one linear buffer so a long stream can be checked
// for gaps. RM V1.8 ch. 29: in JPEG mode COL_NUM is the DMA length, HSYNC may be static, BUF0/BUF1 alternate.
// Pins (DS V1.9 Table 2-2-23, the QFN88 set used by rp417, D55): D0 PE0 AF11, D1 PE1 AF11, D2 PB13 AF13,
// D3 PE3 AF13, D4 PE4 AF13, D5 PF14 AF11, D6 PE5 AF13, D7 PE6 AF13, D8 PF4 AF11, D9 PF3 AF11, PCLK PB12 AF15,
// HSYNC PA4 AF13, VSYNC PA5 AF11.
#include "ch32fun.h"
#include "dvp.h"
#include "v5f.h"

uint8_t dvp_cr0_extra = 0;
SRAM_BLK( 1 ) uint16_t dvp_buf[DVP_BUF_SAMPLES] __attribute__( ( aligned( 16 ) ) );   // exactly block 1 (E20)

static const uint8_t pin[13] = { PE0, PE1, PB13, PE3, PE4, PF14, PE5, PE6, PF4, PF3, PB12, PA4, PA5 };
static const uint8_t af[13] = { 11, 11, 13, 13, 13, 11, 13, 13, 11, 11, 15, 13, 11 };

SRAM_BLK( 3 ) static uint16_t dummy[4096] __attribute__( ( aligned( 16 ) ) );

void dvp_pins( void )
{
	for( int i = 0; i < 13; i++ )
	{
		funPinAF( pin[i], af[i] );
		funPinMode( pin[i], GPIO_CNF_IN_FLOATING, GPIO_Speed_10MHz );   // AF input: mode bits = input, AF selects the DVP
	}
}

// Reset the DVP and program it for chunk-sample "lines": 10-bit, JPEG mode (COL_NUM = DMA length), continuous,
// PCLK rising edge, HSYNC high valid, VSYNC low valid (dvp_cr0_extra overrides). Storing starts at the first HSYNC
// rising edge after the VSYNC frame-start edge (measured on rev A, E1). Leaves DMA and the DVP disabled.
static void dvp_setup( uint32_t chunk )
{
	RCC->HBPCENR |= RCC_HBPeriph_DVP;
	dvp_pins();
	DVP->CR0 = 0;
	DVP->CR1 = RB_DVP_ALL_CLR | RB_DVP_RCV_CLR;
	DVP->CR1 = 0;
	DVP->CR0 = RB_DVP_D10_MOD | ( ( dvp_cr0_extra & 0x80 ) ? 0 : RB_DVP_JPEG ) | ( dvp_cr0_extra & 0x0e );
	DVP->COL_NUM = chunk;
	DVP->ROW_NUM = 0xffff;
	DVP->IFR = 0xff;
}

static void dvp_start( uint16_t *b0, uint16_t *b1 )
{
	DVP->DMA_BUF0 = (uint32_t)b0;
	DVP->DMA_BUF1 = (uint32_t)b1;
	DVP->CR1 = RB_DVP_DMA_EN;
	DVP->CR0 |= RB_DVP_ENABLE;
}

static void dvp_stop( void )
{
	DVP->CR0 &= ~RB_DVP_ENABLE;
	DVP->CR1 = 0;
}

RAMFN int dvp_capture( uint32_t chunk, uint32_t nchunks, uint32_t timeout_ms, uint32_t *events, uint32_t *flags, uint32_t *us )
{
	if( chunk * nchunks > DVP_BUF_SAMPLES || chunk > 4096 || !chunk || !nchunks ) return -1;
	dvp_setup( chunk );
	uint32_t k = 0, f = 0, t0 = SysTick->CNT, tfirst = 0, tend = 0, lim = timeout_ms * DELAY_MS_TIME;
	dvp_start( &dvp_buf[0], nchunks > 1 ? &dvp_buf[chunk] : dummy );
	while( k < nchunks )
	{
		uint8_t i = DVP->IFR;
		if( i ) { DVP->IFR = i; f |= i; }
		if( i & RB_DVP_IF_ROW_DONE )
		{
			if( !k ) tfirst = SysTick->CNT;
			// chunk k went to buffer k % 2: point that buffer at chunk k + 2 (or the scratch area once we have enough)
			uint32_t nxt = k + 2;
			uint32_t a = ( nxt < nchunks ) ? (uint32_t)&dvp_buf[nxt * chunk] : (uint32_t)dummy;
			if( k & 1 ) DVP->DMA_BUF1 = a; else DVP->DMA_BUF0 = a;
			k++;
			tend = SysTick->CNT;
		}
		if( SysTick->CNT - t0 > lim ) break;
	}
	dvp_stop();
	*events = k;
	*flags = f | ( DVP->STATUS << 8 );
	*us = k > 1 ? ( tend - tfirst ) * 1000ull / DELAY_MS_TIME : 0;   // from the 1st to the last ROW_DONE: (k - 1) chunks
	return k == nchunks ? 0 : -2;
}

RAMFN uint32_t dvp_stream( uint32_t chunk, uint32_t ms, uint32_t *bad, uint32_t *flags, uint32_t *wait_ms )
{
	*bad = 0; *flags = 0; *wait_ms = 0;
	if( chunk > 4096 || chunk < 2 ) return 0;
	uint16_t *b[2] = { &dvp_buf[0], &dvp_buf[4096] };
	dvp_setup( chunk );
	uint32_t k = 0, f = 0, nbad = 0, t0 = SysTick->CNT, tstart = 0, lim = 3000u * DELAY_MS_TIME;
	uint32_t prev = 0;
	dvp_start( b[0], b[1] );
	for( ;; )
	{
		uint8_t i = DVP->IFR;
		if( i ) { DVP->IFR = i; f |= i; }
		if( i & RB_DVP_IF_ROW_DONE )
		{
			if( !k ) { tstart = SysTick->CNT; lim = ms * DELAY_MS_TIME; *wait_ms = ( tstart - t0 ) / DELAY_MS_TIME; }
			const uint16_t *p = b[k & 1];
			uint32_t first = p[0], last = p[chunk - 1];
			if( ( k && ( ( first - prev ) & 0x3ff ) != 1 ) || ( ( last - first ) & 0x3ff ) != ( ( chunk - 1 ) & 0x3ff ) ) nbad++;
			prev = last;
			k++;
		}
		if( SysTick->CNT - ( k ? tstart : t0 ) > lim ) break;   // 3 s to see the first chunk, then ms of streaming
	}
	dvp_stop();
	*bad = nbad;
	*flags = f | ( DVP->STATUS << 8 );
	return k;
}

// E17 (D95): stream into a ring of R = DVP_BUF_SAMPLES / chunk slots (BUF0/BUF1 re-pointed to slot k + 2 after each
// ROW_DONE) and publish the chunk count in the V5F mailbox; the V5F (started, cmd 5) checks every sample. The V3F does
// no data check here. Returns chunks seen; *us = first to last ROW_DONE.
RAMFN uint32_t dvp_ring( uint32_t chunk, uint32_t ms, uint32_t base1, uint32_t *flags, uint32_t *wait_ms, uint32_t *us, uint32_t *catchup_ms )
{
	*flags = 0; *wait_ms = 0; *us = 0; *catchup_ms = 0;
	if( v5f_mb.cmd ) return 0;   // V5F still busy with an earlier command
	if( chunk > 4096 || chunk < 16 || ( chunk & ( chunk - 1 ) ) ) return 0;
	uint32_t R = DVP_BUF_SAMPLES / chunk;
	dvp_setup( chunk );
	v5f_mb.dvp_k = 0; v5f_mb.dvp_stop = 0; v5f_mb.chk_k = 0;
	// E22 (D100): base1 != 0 puts odd slots in another SRAM block (R/2 slots each), so the DMA writing slot k and the V5F
	// reading slot k-1 work in different blocks. Slot s address: linear base0 + s*chunk; split (s&1 ? base1 : base0) + (s>>1)*chunk.
	uint32_t b0 = (uint32_t)dvp_buf, sh = base1 ? 1 : 0;
#define SLOT( s ) ( ( sh && ( ( s ) & 1 ) ? base1 : b0 ) + ( ( ( s ) >> sh ) * chunk ) * 2u )
	v5f_mb.arg0 = b0; v5f_mb.arg1 = chunk; v5f_mb.arg2 = R; v5f_mb.dvp_base1 = base1;
	v5f_mb.cmd = V5F_CMD_DVPCHECK;
	uint32_t k = 0, f = 0, t0 = SysTick->CNT, tstart = 0, tend = 0, lim = 3000u * DELAY_MS_TIME;
	dvp_start( (uint16_t *)SLOT( 0 ), (uint16_t *)SLOT( 1 ) );
	for( ;; )
	{
		uint8_t i = DVP->IFR;
		if( i ) { DVP->IFR = i; f |= i; }
		if( i & RB_DVP_IF_ROW_DONE )
		{
			if( !k ) { tstart = SysTick->CNT; lim = ms * DELAY_MS_TIME; *wait_ms = ( tstart - t0 ) / DELAY_MS_TIME; }
			uint32_t a = SLOT( ( k + 2 ) % R );
			if( k & 1 ) DVP->DMA_BUF1 = a; else DVP->DMA_BUF0 = a;
			k++;
			v5f_mb.dvp_k = k;
			tend = SysTick->CNT;
		}
		if( SysTick->CNT - ( k ? tstart : t0 ) > lim ) break;
	}
	dvp_stop();
	v5f_mb.dvp_stop = 1;
	uint32_t tw = SysTick->CNT;   // let a lagging V5F finish the backlog (up to 10 s), then report
	while( v5f_mb.cmd && SysTick->CNT - tw < 10000u * DELAY_MS_TIME ) ;
	*catchup_ms = ( SysTick->CNT - tw ) / DELAY_MS_TIME;
	*flags = f | ( DVP->STATUS << 8 );
	*us = k > 1 ? ( tend - tstart ) * 1000ull / DELAY_MS_TIME : 0;
	return k;
#undef SLOT
}

// E23 (D102): the V5F runs the ring (v5f.c V5F_CMD_DVPRUN); the V3F sets up the DVP, hands over, and meanwhile runs the
// RAM ALU loop (n = 0x2000 per call) to show what is left for it. Returns chunks; *v3f_loops = ALU calls done in ms.
RAMFN uint32_t dvp_ring_v5f( uint32_t chunk, uint32_t ms, uint32_t *wait_ms, uint32_t *v3f_loops, uint32_t *stuck )
{
	*wait_ms = 0; *v3f_loops = 0; *stuck = 0;
	if( v5f_mb.cmd ) return 0;
	if( chunk > 4096 || chunk < 16 || ( chunk & ( chunk - 1 ) ) ) return 0;
	dvp_setup( chunk );
	v5f_mb.dvp_k = 0; v5f_mb.dvp_stop = 0;
	v5f_mb.arg0 = (uint32_t)dvp_buf; v5f_mb.arg1 = chunk; v5f_mb.arg2 = DVP_BUF_SAMPLES / chunk;
	dvp_start( &dvp_buf[0], &dvp_buf[chunk] );
	v5f_mb.cmd = V5F_CMD_DVPRUN;
	uint32_t t0 = SysTick->CNT;
	while( !v5f_mb.dvp_k && SysTick->CNT - t0 < 3000u * DELAY_MS_TIME ) Delay_Us( 2 );   // stream start (HSYNC)
	*wait_ms = ( SysTick->CNT - t0 ) / DELAY_MS_TIME;
	uint32_t t1 = SysTick->CNT, n = 0;
	static volatile uint32_t sink, n2000 = 0x2000;   // result used and argument volatile, or GCC drops/merges the call (E23)
	if( v5f_mb.dvp_k ) while( SysTick->CNT - t1 < ms * DELAY_MS_TIME ) { sink += v5f_bench_alu_ram( n2000 ); n++; }
	*v3f_loops = n;
	v5f_mb.dvp_stop = 1;
	uint32_t t2 = SysTick->CNT;
	while( v5f_mb.cmd && SysTick->CNT - t2 < 1000u * DELAY_MS_TIME ) Delay_Us( 10 );
	*stuck = v5f_mb.cmd != 0;
	dvp_stop();
	return v5f_mb.dvp_k;
}
