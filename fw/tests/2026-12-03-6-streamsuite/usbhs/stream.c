/* rp417 E28: DVP -> USB2 high-speed stream (replaces the CH372Device example's hardware.c when built with
 * APP=stream, fw/usbhs/build.sh). Uses the WCH USBHS device stack as is (enumeration, EP1 OUT ring buffer), EP1 IN in
 * burst mode (RM V1.8 25.2.1.17/18: one DMA set-up sends up to 64 KB as 512-byte packets, no zero-length packet; the
 * pattern of the OpenSourceLogic CH32H417 logic analyzer).
 *
 * Commands: one EP1 OUT packet, little-endian u32 fields after a command byte; bytes 13..16 = run id (echoed as
 * "id N" in every report line, so the host can tell a reply to this command from a late one).
 *   'D' chunk n burst  DVP stream: the RP counter (or ADC10065) on DVP D0..D9 + PCLK, 10-bit JPEG mode, chunk samples
 *                      per DMA "row" (DVP BUF0/BUF1 ping-pong re-pointed along a ring of RING_BYTES), n chunks; EP1 IN
 *                      sends finished ring data in bursts of <= burst bytes. Stops at the end, or on overrun (the DVP
 *                      would write into a slot not sent yet). The host then starts the frame (VSYNC, HSYNC on the RP).
 *   'G' len n          generator: EP1 IN sends a RAM buffer of 10-bit counter samples (len bytes, a multiple of 2048,
 *                      so repeats continue the count) n times: the USB ceiling without the DVP.
 * Every run ends with one UART line "rp417 stream ...".
 * DVP pins (DS V1.9 Table 2-2-23, the QFN88 set used by rp417, D55, same as fw/ch32/dvp.c). */
#include "hardware.h"
#include "ch32h417_usbhs_device.h"
#include <string.h>

#ifndef RING_BYTES
#define RING_BYTES  ( 384 * 1024 )   /* E28 suite: 20 MS/s for 30 s needs it (256 KB overran after ~20 s); 448 KB RAM */
#endif
#define BURST_MAX   65024u                     /* 127 x 512: largest multiple of 512 in the 16-bit T_LEN */

/* 32-byte aligned (E28): the DMA bus is 256 bits (RM V1.8 31.6.3); with the ring only 16-byte aligned, the last 16 bytes
 * of the ring were never written by the DVP (a slot ending mid-word gets its tail with the next contiguous chunk, and
 * after the last slot the next chunk goes back to slot 0). RP417_RING_OFS (bytes, build option) reproduces it. */
#ifndef RP417_RING_OFS
#define RP417_RING_OFS 0
#endif
static uint8_t ring_mem[RING_BYTES + RP417_RING_OFS] __attribute__( ( aligned( 256 ) ) );
#define ring ( (uint16_t *)( ring_mem + RP417_RING_OFS ) )

static GPIO_TypeDef *const port[13] = { GPIOE, GPIOE, GPIOB, GPIOE, GPIOE, GPIOF, GPIOE, GPIOE, GPIOF, GPIOF, GPIOB, GPIOA, GPIOA };
static const uint8_t pinn[13] = { 0, 1, 13, 3, 4, 14, 5, 6, 4, 3, 12, 4, 5 };
static const uint8_t af[13] = { GPIO_AF11, GPIO_AF11, GPIO_AF13, GPIO_AF13, GPIO_AF13, GPIO_AF11, GPIO_AF13, GPIO_AF13,
                                GPIO_AF11, GPIO_AF11, GPIO_AF15, GPIO_AF13, GPIO_AF11 };

static void dvp_pins( void )
{
    RCC_HB2PeriphClockCmd( RCC_HB2Periph_AFIO | RCC_HB2Periph_GPIOA | RCC_HB2Periph_GPIOB | RCC_HB2Periph_GPIOE |
                           RCC_HB2Periph_GPIOF, ENABLE );
    for( int i = 0; i < 13; i++ )
    {
        GPIO_InitTypeDef g = { 0 };
        g.GPIO_Pin = 1u << pinn[i];
        g.GPIO_Mode = GPIO_Mode_IN_FLOATING;
        g.GPIO_Speed = GPIO_Speed_Very_High;
        GPIO_Init( port[i], &g );
        GPIO_PinAFConfig( port[i], pinn[i], af[i] );
    }
}

static uint32_t run_id;   /* echoed in every report line ("id N"): the host matches replies to its command */

static uint32_t rd32( const uint8_t *p ) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

static int ep1_idle( void ) { return ( USBHSD->UEP1_TX_CTRL & USBHS_UEP_T_RES_MASK ) == USBHS_UEP_T_RES_NAK; }

static void ep1_send( const void *p, uint32_t len )
{
    USBHSD->UEP1_TX_DMA = (uint32_t)p;
    USBHSD->UEP1_TX_LEN = len;
    USBHSD->UEP1_TX_CTRL = ( USBHSD->UEP1_TX_CTRL & ~USBHS_UEP_T_RES_MASK ) | USBHS_UEP_T_RES_ACK;
}

static int host_gone( void ) { return !USBHS_DevEnumStatus; }

static void gen( uint32_t len, uint32_t n )
{
    if( !len || len > BURST_MAX || ( len & 2047 ) ) { printf( "rp417 stream err gen len %lu id %lu\r\n", len, run_id ); return; }
    for( uint32_t i = 0; i < len / 2; i++ ) ring[i] = i & 0x3ff;
    __asm volatile( "fence" );
    uint32_t k = 0;
    while( k < n && !host_gone() )
    {
        if( ep1_idle() ) { ep1_send( ring, len ); k++; }
    }
    while( !ep1_idle() && !host_gone() );
    printf( "rp417 stream gen len %lu n %lu sent %lu id %lu\r\n", len, n, k, run_id );
}

/* Ring of R = RING_BYTES / (2 chunk) slots. done = chunks the DVP finished, sent = chunks whose burst completed. Chunk
 * k is written to slot k % R by buffer k & 1; after ROW_DONE of chunk k that buffer is re-pointed to slot (k + 2) % R,
 * which must be free: k + 2 - sent < R, else overrun (stop). */
static void dvp_usb( uint32_t chunk, uint32_t n, uint32_t burst )
{
    uint32_t cb = chunk * 2, R = RING_BYTES / cb;
    if( chunk < 256 || chunk > 4096 || ( cb & 511 ) || R < 4 || R * cb != RING_BYTES || !n )
    { printf( "rp417 stream err chunk %lu id %lu\r\n", chunk, run_id ); return; }
    if( burst < cb ) burst = cb;
    if( burst > BURST_MAX ) burst = BURST_MAX;
    uint32_t per = burst / cb;                       /* chunks per burst at most */
    RCC_HBPeriphClockCmd( RCC_HBPeriph_DVP, ENABLE );
    dvp_pins();
    DVP->CR0 = 0;
    DVP->CR1 = RB_DVP_ALL_CLR | RB_DVP_RCV_CLR;
    DVP->CR1 = 0;
    DVP->CR0 = RB_DVP_D10_MOD | RB_DVP_JPEG;         /* PCLK rising, HSYNC high, VSYNC low valid (D81) */
    DVP->COL_NUM = chunk;
    DVP->ROW_NUM = 0xffff;
    DVP->IFR = 0xff;
    DVP->DMA_BUF0 = (uint32_t)&ring[0];
    DVP->DMA_BUF1 = (uint32_t)&ring[chunk];
    DVP->CR1 = RB_DVP_DMA_EN;
    DVP->CR0 |= RB_DVP_ENABLE;
    printf( "rp417 stream armed chunk %lu n %lu ring %lu slots burst %lu id %lu\r\n", chunk, n, R, per * cb, run_id );
    uint32_t done = 0, sent = 0, infl = 0, f = 0, maxback = 0, bursts = 0, over = 0;
    while( sent < n && !host_gone() )
    {
        uint8_t i = DVP->IFR;
        if( i ) { DVP->IFR = i; f |= i; }
        if( ( i & RB_DVP_IF_ROW_DONE ) && done < n )
        {
            uint32_t nxt = done + 2;
            if( nxt - sent >= R ) { over = 1; break; }   /* the next-but-one slot is still waiting for USB */
            uint32_t a = (uint32_t)&ring[( nxt % R ) * chunk];
            if( done & 1 ) DVP->DMA_BUF1 = a; else DVP->DMA_BUF0 = a;
            done++;
            if( done - sent > maxback ) maxback = done - sent;
        }
        if( ep1_idle() )
        {
            sent += infl; infl = 0;
            uint32_t s = sent % R, m = done - sent;
            if( m > per ) m = per;
            if( m > R - s ) m = R - s;                   /* a burst does not wrap */
            if( m ) { ep1_send( &ring[s * chunk], m * cb ); infl = m; bursts++; }
        }
    }
    DVP->CR0 &= ~RB_DVP_ENABLE;
    DVP->CR1 = 0;
    printf( "rp417 stream dvp chunk %lu n %lu done %lu sent %lu bursts %lu maxbacklog %lu/%lu %s flags %02lx status %02x id %lu\r\n",
            chunk, n, done, sent, bursts, maxback, R, over ? "OVERRUN" : ( host_gone() ? "HOSTGONE" : "OK" ), f,
            DVP->STATUS, run_id );
}

void Hardware( void )
{
    printf( "rp417 E28 DVP->USBHS stream, build %s %s\r\n", __DATE__, __TIME__ );
    RCC_HB2PeriphClockCmd( RCC_HB2Periph_AFIO | RCC_HB2Periph_GPIOB, ENABLE );
    GPIO_PinRemapConfig( GPIO_Remap_SWJ_Disable, ENABLE );   /* PB8/PB9 = USBHS */
    USBHS_Device_Init( ENABLE );
    for( ;; )
    {
        if( !USBHS_DevEnumStatus || !RingBuffer_Comm.RemainPack ) continue;
        uint8_t c[20] = { 0 };
        uint32_t len = RingBuffer_Comm.PackLen[RingBuffer_Comm.DealPtr];
        memcpy( c, &Data_Buffer[RingBuffer_Comm.DealPtr * DEF_USBD_HS_PACK_SIZE], len < 20 ? len : 20 );
        NVIC_DisableIRQ( USBHS_IRQn );
        RingBuffer_Comm.RemainPack--;
        if( ++RingBuffer_Comm.DealPtr == DEF_Ring_Buffer_Max_Blks ) RingBuffer_Comm.DealPtr = 0;
        NVIC_EnableIRQ( USBHS_IRQn );
        if( RingBuffer_Comm.StopFlag )
        {
            RingBuffer_Comm.StopFlag = 0;
            USBHSD->UEP1_RX_CTRL = ( USBHSD->UEP1_RX_CTRL & ~USBHS_UEP_R_RES_MASK ) | USBHS_UEP_R_RES_ACK;
        }
        run_id = rd32( c + 13 );
        if( c[0] == 'G' ) gen( rd32( c + 1 ), rd32( c + 5 ) );
        else if( c[0] == 'D' ) dvp_usb( rd32( c + 1 ), rd32( c + 5 ), rd32( c + 9 ) );
        else printf( "rp417 stream err cmd %02x len %lu id %lu\r\n", c[0], len, run_id );
    }
}
