# rp417 CH32H417MEU6 firmware (ch32fun, D71)
#
#   make build                 # -> rp417_ch32.elf/.bin/.hex
#   make build                 # default PLL x32: 384 MHz, HCLK 96 MHz (D87)
#   make build RP417_PLL_MUL=16  # PLL 192 MHz, HCLK 48 MHz (default of the tests up to 2026-12-02-8); make clean first
#   make build RP417_RAMLOOPS=0  # E16: polling loops in flash instead of RAM (A/B)
#   make build RP417_PLL_MUL=26 RP417_FPRE=2  # E19: V3F 156 MHz (PLL 312 MHz, V5F 312 MHz)
#   make flash                 # minichlink (RP2350 funprog programmer, D11)
#
# ch32fun comes from the reference clone (projects/clone.sh) unless CH32FUN is given.

all : build

TARGET := rp417_ch32
TARGET_MCU ?= CH32H417
CH32FUN ?= $(abspath ../../projects/tools/ch32fun/ch32fun)

ADDITIONAL_C_FILES := sd.c dvp.c fsusb.c usbfs_test.c v5f.c
EXTRA_CFLAGS := -Wextra -Wno-unused-parameter -Wno-cpp -I$(CH32FUN)/../extralibs
ifdef RP417_HSE_HZ
EXTRA_CFLAGS += -DRP417_HSE_HZ=$(RP417_HSE_HZ)
endif
ifdef RP417_RAMLOOPS
EXTRA_CFLAGS += -DRP417_RAMLOOPS=$(RP417_RAMLOOPS)
endif
ifdef RP417_SD_RSTLGC
EXTRA_CFLAGS += -DRP417_SD_RSTLGC=$(RP417_SD_RSTLGC)
endif
ifdef RP417_FPRE
EXTRA_CFLAGS += -DRP417_FPRE=$(RP417_FPRE)
endif
ifdef RP417_PLL_MUL
EXTRA_CFLAGS += -DRP417_PLL_MUL=$(RP417_PLL_MUL)
endif

include $(CH32FUN)/ch32fun.mk

flash : cv_flash
clean : cv_clean
