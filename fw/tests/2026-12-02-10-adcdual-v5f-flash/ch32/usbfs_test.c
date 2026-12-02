// rp417 — E9 (D85): CH32 USBFS (J2, PA11/PA12) as a CDC ACM device for enumeration and bulk throughput tests.
// Data protocol on the CDC data interface (host side: fw/tools/bringup/usbfs.py):
//   1-byte packet 'S' : start streaming IN (EP3): 64-byte packets of consecutive little-endian uint32 words
//   1-byte packet 'P' : stop streaming
//   1-byte packet 'Z' : zero the counters
//   anything else     : OUT data, counted; consecutive uint32 words are checked (first word of a run sets the start)
// Console: usbfs on | off | stat (rp417_ch32.c).
#include "ch32fun.h"
#include "fsusb.h"
#include "usbfs_test.h"

volatile usbfs_stats_t ufs;
static uint32_t in_word, out_expect;
static uint8_t out_synced;
static const uint8_t line_coding[7] = { 0x00, 0xc2, 0x01, 0x00, 0, 0, 8 };   // 115200 8N1 (ignored)

__attribute__( ( section( ".data" ), noinline ) ) static void fill( uint8_t *b )
{
	uint32_t *w = (uint32_t *)b;
	for( int i = 0; i < 16; i++ ) w[i] = in_word++;
}

__attribute__( ( section( ".data" ), noinline ) ) static void arm_in( void )
{
	fill( USBFSCTX.endpoints[3].in );
	UEP_CTRL_LEN( 3 ) = 64;
	UEP_CTRL_TX( 3 ) = ( UEP_CTRL_TX( 3 ) & ~USBFS_UEP_T_RES_MASK ) | USBFS_UEP_T_RES_ACK;
	USBFSCTX.endpoints[3].busy = 1;
}

int HandleInRequest( struct _USBState *ctx, int endp, uint8_t *data, int len )
{
	if( endp == 0 )
	{
		if( ctx->USBFS_SetupReqCode == CDC_GET_LINE_CODING )
		{
			int n = len < 7 ? len : 7;
			for( int i = 0; i < n; i++ ) data[i] = line_coding[i];
			return n;
		}
		return 0;
	}
	if( endp == 3 )
	{
		ufs.in_pkts++;
		if( !ufs.streaming ) return 0;
		fill( data );
		return 64;
	}
	return 0;
}

void HandleDataOut( struct _USBState *ctx, int endp, uint8_t *data, int len )
{
	if( endp == 0 ) { ctx->USBFS_SetupReqLen = 0; return; }
	if( endp != 2 ) return;
	if( len == 1 && ( data[0] == 'S' || data[0] == 'P' || data[0] == 'Z' ) )
	{
		if( data[0] == 'S' && !ufs.streaming ) { ufs.streaming = 1; if( !USBFSCTX.endpoints[3].busy ) arm_in(); }
		else if( data[0] == 'P' ) ufs.streaming = 0;
		else if( data[0] == 'Z' ) { ufs.in_pkts = ufs.out_bytes = ufs.out_pkts = ufs.out_errs = 0; out_synced = 0; }
		return;
	}
	ufs.out_pkts++;
	ufs.out_bytes += len;
	const uint32_t *w = (const uint32_t *)data;
	for( int i = 0; i < len / 4; i++ )
	{
		if( out_synced && w[i] != out_expect ) ufs.out_errs++;
		out_expect = w[i] + 1;
		out_synced = 1;
	}
}

int HandleSetupCustom( struct _USBState *ctx, int setup_code )
{
	ufs.setups++;
	if( ctx->USBFS_SetupReqType & USB_REQ_TYP_CLASS )
	{
		switch( setup_code )
		{
			case CDC_SET_LINE_CODING:
			case CDC_SET_LINE_CTLSTE:
			case CDC_SEND_BREAK: return ctx->USBFS_SetupReqLen ? ctx->USBFS_SetupReqLen : -1;
			case CDC_GET_LINE_CODING: return ctx->USBFS_SetupReqLen;
			default: return 0;
		}
	}
	return 0;   // STALL
}

int usbfs_start( void )
{
	in_word = 0; out_synced = 0;
	return USBFSSetup();
}

void usbfs_stop( void )
{
	NVIC_DisableIRQ( USBFS_IRQn );
	USBFS->BASE_CTRL = USBFS_UC_RESET_SIE | USBFS_UC_CLR_ALL;   // also drops the D+ pull-up: host sees a disconnect
	Delay_Us( 10 );
	USBFS->BASE_CTRL = 0;
	ufs.streaming = 0;
}

uint8_t usbfs_addr( void ) { return USBFS->DEV_ADDR & 0x7f; }
uint8_t usbfs_mis( void ) { return USBFS->MIS_ST; }
