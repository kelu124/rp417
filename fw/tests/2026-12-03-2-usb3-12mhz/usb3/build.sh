#!/usr/bin/env bash
# E7 USB3 smoke-test firmware: WCH EVT example USBSS/DEVICE/CH372Device (vendor-class bulk device, 1a86:5537), built for
# the V3F only with the stock riscv-none-elf-gcc (ch32fun's toolchain) instead of WCH's GCC fork.
# SuperSpeed: EP1 OUT -> EP2 IN and EP2 OUT -> EP1 IN loopback (16 x 1024 B bursts), EP3 IN = free-running source,
# EP3 OUT = sink. If the SS link does not come up the example falls back to USB2 HS (EP1 OUT -> EP1 IN loopback).
# Sources come from the WCH EVT clone (projects/clone.sh); four mechanical patches, nothing else:
#   1. interrupt("WCH-Interrupt-fast") -> interrupt  (WCH GCC hardware-stacking attribute; stock GCC saves registers)
#   2. Run_Core = Run_Core_V3F                       (do not start the V5F; one image, flashed by wchuart.py)
#   3. USART_Printf_Init(115200)                     (was 921600: the RP's CDC1 bridge default, PA9/PA10)
#   4. -DHSE_VALUE=$HSE_HZ (default 25 MHz)          (the EVT's 400 MHz clock setup and the USBSS_PLL REFSEL reset
#                                                     value 010b both assume 25 MHz, RM V1.8 RCC_PLLCFGR2)
#   5. USBSS_PLL_Init: bounded lock wait that prints the result (was an endless wait), and with USB3_REFSEL=<0..7> set
#      RCC_PLLCFGR2 USBSSPLL_REFSEL before PLLON (000 20, 001 24, 010 25 (reset), 011 30, 100 32, 101 40, 110 60, 111 80 MHz)
#      and show it on the CH32 RGB LED D7 (PC2 R, PF0 G, PF1 B, active low, D62/D63): red = no lock, blue = locked
# Rev A board #1 has a 12 MHz Y2: out of the RM's USBSS_PLL range; E7a tries it anyway (HSE_HZ=12000000 USB3_REFSEL=n).
# Output: fw/usb3/build/$OUT.bin (default usb3_ch372; + .elf, .map, patched sources in build/src).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
EVT=${EVT:-$HERE/../../projects/sdk/ch32h417-evt}
HSE_HZ=${HSE_HZ:-25000000}
USB3_REFSEL=${USB3_REFSEL:-}
OUT=${OUT:-usb3_ch372}
# the example prints __DATE__/__TIME__: pin them to the last commit so the binary is reproducible
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git -C "$HERE" log -1 --format=%ct)}
EX=$EVT/examples/USBSS/DEVICE/CH372Device
B=$HERE/build
S=$B/src
O=$B/obj
[ -d "$EX" ] || { echo "WCH EVT clone missing: $EX (run projects/clone.sh)"; exit 1; }
mkdir -p "$S" "$O"
for d in Core Debug Ld Peripheral Startup; do cp -r "$EVT/wch/$d" "$S/"; done
cp -r "$EX/Common" "$EX/V3F" "$S/"
grep -rl 'WCH-Interrupt-fast' "$S" | xargs -r sed -i 's/interrupt("WCH-Interrupt-fast")/interrupt/g'
sed -i 's|^#define Run_Core   Run_Core_V3FandV5F|#define Run_Core   Run_Core_V3F|' "$S/Debug/debug.h"
grep -q '^#define Run_Core   Run_Core_V3F$' "$S/Debug/debug.h"
sed -i 's/USART_Printf_Init(921600)/USART_Printf_Init(115200)/' "$S/V3F/User/main.c"
grep -q 'USART_Printf_Init(115200)' "$S/V3F/User/main.c"
python3 - "$S/Common/ch32h417_usbss_device.c" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
o = """        RCC->CTLR |= (uint32_t)RCC_USBSS_PLLON;
        /* Wait till USBSS PLL is ready */
        while(( RCC->CTLR & (uint32_t)RCC_USBSS_PLLRDY) != (uint32_t)RCC_USBSS_PLLRDY );"""
n = """#ifdef USB3_REFSEL   /* rp417 E7: force the USBSS_PLL reference selection (RM V1.8 RCC_PLLCFGR2[6:4]) */
        RCC->PLLCFGR2 = ( RCC->PLLCFGR2 & ~RCC_USBSSPLL_REFSEL ) | ( (uint32_t)( USB3_REFSEL ) << 4 );
#endif
        RCC->CTLR |= (uint32_t)RCC_USBSS_PLLON;
        /* rp417 E7: bounded wait, print the result */
        {
            GPIO_InitTypeDef g = { 0 };   /* D7: PC2 R, PF0 G, PF1 B, common anode = active low */
            uint32_t n = 0, ok;
            RCC_HB2PeriphClockCmd( RCC_HB2Periph_GPIOC | RCC_HB2Periph_GPIOF, ENABLE );
            g.GPIO_Speed = GPIO_Speed_Low; g.GPIO_Mode = GPIO_Mode_Out_PP;
            g.GPIO_Pin = GPIO_Pin_2; GPIO_Init( GPIOC, &g );
            g.GPIO_Pin = GPIO_Pin_0 | GPIO_Pin_1; GPIO_Init( GPIOF, &g );
            while( ( ( RCC->CTLR & (uint32_t)RCC_USBSS_PLLRDY ) != (uint32_t)RCC_USBSS_PLLRDY ) && ++n < 20000000u );
            printf( "rp417 USBSS_PLL refsel %lu: %s after %lu polls (PLLCFGR2 %08lx)\\r\\n", ( RCC->PLLCFGR2 >> 4 ) & 7,
                    ( RCC->CTLR & RCC_USBSS_PLLRDY ) ? "LOCKED" : "NO LOCK", n, RCC->PLLCFGR2 );
            ok = ( RCC->CTLR & RCC_USBSS_PLLRDY ) != 0;
            GPIO_WriteBit( GPIOC, GPIO_Pin_2, ok ? Bit_SET : Bit_RESET );   /* red on = no lock */
            GPIO_WriteBit( GPIOF, GPIO_Pin_0, Bit_SET );                    /* green off */
            GPIO_WriteBit( GPIOF, GPIO_Pin_1, ok ? Bit_RESET : Bit_SET );   /* blue on = locked */
        }"""
if o in s: s = s.replace(o, n)
assert "rp417 E7" in s
open(p, "w").write(s)
PY

G=riscv-none-elf-gcc
ARCH="-march=rv32imac_zicsr_zifencei -mabi=ilp32"
CF="$ARCH -msmall-data-limit=8 -Os -g -ffunction-sections -fdata-sections -fno-common -std=gnu99 -DCore_V3F
    -DHSE_VALUE=${HSE_HZ}u ${USB3_REFSEL:+-DUSB3_REFSEL=$USB3_REFSEL} -I$S/V3F/User -I$S/Common -I$S/Debug -I$S/Core -I$S/Peripheral/inc"
objs=()
for f in "$S"/V3F/User/*.c "$S"/Common/*.c "$S"/Peripheral/src/*.c "$S"/Core/*.c "$S"/Debug/*.c \
         "$S"/Startup/startup_ch32h417_v3f.S; do
	o=$O/$(basename "$(dirname "$f")")_$(basename "$f").o
	$G $CF -c "$f" -o "$o"
	objs+=("$o")
done
$G $ARCH -nostartfiles -Wl,--gc-sections -Wl,-Map="$B/$OUT.map" -T "$S/Ld/V3F/Link_v3f.ld" "${objs[@]}" \
	--specs=nano.specs --specs=nosys.specs -o "$B/$OUT.elf" 2>&1 | grep -v "is not implemented\|garbage collection\|in function" || true
riscv-none-elf-objcopy -O binary "$B/$OUT.elf" "$B/$OUT.bin"
riscv-none-elf-size "$B/$OUT.elf"
echo "built $B/$OUT.bin (HSE_VALUE $HSE_HZ, refsel ${USB3_REFSEL:-reset}) $(sha256sum "$B/$OUT.bin" | cut -c1-16)"
