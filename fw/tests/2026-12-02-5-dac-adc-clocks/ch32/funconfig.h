#ifndef _FUNCONFIG_H
#define _FUNCONFIG_H

// rp417 CH32H417MEU6 — ch32fun configuration
//
// HSE crystal Y2 on XI/XO. Design value 25 MHz (hw/gen/build.py, C9006), but rev A boards were assembled with
// the 12 MHz part C50430 on Y2 (production bom.csv error, measured on board #1: MCO=HSE 12.000 MHz, D72).
// ch32fun H41x: SYSCLK = HSE/4 x 16 -> 48 MHz with 12 MHz, 100 MHz with 25 MHz.
// Build for a reworked/fixed board (25 MHz on Y2) with: make RP417_HSE_HZ=25000000
#ifndef RP417_HSE_HZ
#define RP417_HSE_HZ 12000000
#endif
#define HSE_VALUE RP417_HSE_HZ
#define FUNCONF_USE_HSE 1
#define FUNCONF_USE_HSI 0

// NOT ch32fun's UART printf: on H41x it also turns PA12 into a USART6 TX output, and PA12 is
// J2_DP (USBFS / USB ISP). We run our own USART1 driver on PA9/PA10 (uart.c) instead.
#define FUNCONF_USE_UARTPRINTF 0
#define FUNCONF_USE_DEBUGPRINTF 0

// The V5F core is not started in this first firmware (V3F only, no StartV5F call).

#endif
