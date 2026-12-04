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
// E19 (D97): V3F prescaler FPRE (RM V1.8 RCC_CFGR0 [17:16]: HCLK = SYSCLK / 1, 2, 4). ch32fun's SystemInit always sets
// /4; with RP417_FPRE=2 main() switches to /2 at boot (flash interface clock HCLK/4 first, as WCH/WeAct's 143.75 MHz V3F
// setup). DS V1.9: V3F <= 160 MHz, V5F <= 400 MHz. x26 + FPRE 2 = PLL 312 MHz, V3F 156 MHz, V5F 312 MHz.
#ifndef RP417_FPRE
#define RP417_FPRE 4
#endif
// E21 (D99): V5F prescaler HPRE (RM V1.8 RCC_CFGR0 [7:4], clock tree §3.3: SYSCLK -> HPRE -> V5F -> FPRE -> V3F/HCLK).
// 1 or 2. x40 needs 2: PLL 480 MHz is over the DS V1.9 400 MHz V5F limit (x40 + HPRE 2 + FPRE 2 = V5F 240, V3F 120 MHz).
#ifndef RP417_HPRE
#define RP417_HPRE 1
#endif
#if RP417_FPRE != 4 || RP417_HPRE != 1
#define FUNCONF_SYSTEM_CORE_CLOCK ( RP417_HSE_HZ * RP417_PLL_MUL / RP417_HPRE / RP417_FPRE )   // no cast: used in #if
#endif
#define RP417_V5F_HZ ( RP417_PLL_HZ / RP417_HPRE )
// E35 (2026-12-04): core LDO setting SYS_CFGR0 (0x5003C000) LDO_VDDK[6:4] (RM V1.8 2.4): 3 = rated (reset value),
// 5 = "performance" (DS V1.9 Table 3-2: V5F <= 500 MHz, HCLK <= 200 MHz; commercial grade, TA <= 70 C, good cooling).
// 0 = leave the reset value. Set in main() before SystemInit, while the chip still runs from HSI.
#ifndef RP417_VDDK
#define RP417_VDDK 0
#endif
#if RP417_VDDK == 5
#define RP417_V5F_MAX 500000000
#else
#define RP417_V5F_MAX 400000000
#endif
#if RP417_HSE_HZ * RP417_PLL_MUL / RP417_HPRE > RP417_V5F_MAX && !defined( RP417_ALLOW_OVERCLOCK )
#error "V5F clock over the DS V1.9 limit (400 MHz, 500 MHz with RP417_VDDK=5): use RP417_HPRE=2"
#endif
// HCLK computed here: FUNCONF_SYSTEM_CORE_CLOCK is only defined above for non-default prescalers (ch32fun defines it
// later otherwise), and an undefined macro reads as 0 in #if (E21 bug: x32 got SCK /1 = flash at 96 MHz).
#define RP417_HCLK_HZ ( RP417_HSE_HZ * RP417_PLL_MUL / RP417_HPRE / RP417_FPRE )
#if RP417_HCLK_HZ > 160000000
#error "V3F/HCLK over the DS V1.9 160 MHz limit"
#endif
// E21 (D99): flash interface clock SCK_CFG (RM V1.8 46.4.1: 0 = HCLK, recommended HCLK <= 75 MHz; 1 = HCLK/2, recommended
// <= 150 MHz; 2 = HCLK/4, HCLK max 150 MHz, "not recommended" for reads). Default from HCLK; override RP417_FLASH_SCK.
#ifndef RP417_FLASH_SCK
#if RP417_HCLK_HZ > 150000000
#define RP417_FLASH_SCK 2   // out of the RM flash range: keep E19's /4
#elif RP417_HCLK_HZ > 75000000
#define RP417_FLASH_SCK 1
#else
#define RP417_FLASH_SCK 0
#endif
#endif
#define FUNCONF_USE_HSE 1
#define FUNCONF_USE_HSI 0

// NOT ch32fun's UART printf: on H41x it also turns PA12 into a USART6 TX output, and PA12 is
// J2_DP (USBFS / USB ISP). We run our own USART1 driver on PA9/PA10 (uart.c) instead.
#define FUNCONF_USE_UARTPRINTF 0
#define FUNCONF_USE_DEBUGPRINTF 0

// E16 (D94): time-critical V3F loops (ADC polling, DVP re-arm, SD command/data waits) run from shared RAM: V3F code
// fetch from flash is ~15x slower (E14). Build with RP417_RAMLOOPS=0 to put them back in flash (A/B measurement).
#ifndef RP417_RAMLOOPS
#define RP417_RAMLOOPS 1
#endif
#if RP417_RAMLOOPS
#define RAMFN __attribute__( ( section( ".data.ramcode" ), noinline ) )
#else
#define RAMFN __attribute__( ( noinline ) )
#endif

// E20 (D98): shared SRAM split by 128 KB block (rp417_sram_split.ld). SRAM_BLK(n) puts a big buffer in block n
// (1 = DVP, 2 = ADC/SD, 3 = V5F mailbox); these sections are NOT zeroed at reset. RP417_SRAM_SPLIT=0 = ch32fun's
// single-region layout (A/B).
#ifndef RP417_SRAM_SPLIT
#define RP417_SRAM_SPLIT 1
#endif
#if RP417_SRAM_SPLIT
#define SRAM_BLK( n ) __attribute__( ( section( ".sram" #n ) ) )
#else
#define SRAM_BLK( n )
#endif

// The V5F core is not started in this first firmware (V3F only, no StartV5F call).

#endif
