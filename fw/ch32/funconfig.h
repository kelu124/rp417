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

// E6 (D83): PLL multiplier. PLL = HSE x MUL feeds SYSPLL (SDMMC, HSADC) and the cores: V3F = HCLK = PLL / 4 (FPRE /4).
// 16 -> PLL 192 MHz, HCLK 48 MHz; 32 -> 384 / 96 MHz (default, D87); 40 -> 480 / 120 MHz (WCH EVT 480 MHz option).
// Build: make RP417_PLL_MUL=32. Allowed values: RCC_PLLMULx list (RM / ch32h41xhw.h).
// Default x32 since D87 (user, 2026-12-02); x16 was the default of every archived test up to fw/tests/2026-12-02-8.
#ifndef RP417_PLL_MUL
#define RP417_PLL_MUL 32
#endif
#define FUNCONF_PLL_MULTIPLIER RP417_PLL_MUL
#define RP417_PLL_HZ ( (uint32_t)RP417_HSE_HZ * RP417_PLL_MUL )
#define FUNCONF_USE_HSE 1
#define FUNCONF_USE_HSI 0

// NOT ch32fun's UART printf: on H41x it also turns PA12 into a USART6 TX output, and PA12 is
// J2_DP (USBFS / USB ISP). We run our own USART1 driver on PA9/PA10 (uart.c) instead.
#define FUNCONF_USE_UARTPRINTF 0
#define FUNCONF_USE_DEBUGPRINTF 0

// The V5F core is not started in this first firmware (V3F only, no StartV5F call).

#endif
