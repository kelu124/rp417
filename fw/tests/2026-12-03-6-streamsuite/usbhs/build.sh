#!/usr/bin/env bash
# E2 USB2 high-speed test firmware: WCH EVT example USBHS/DEVICE/CH372Device (vendor-class bulk device, 1a86:5537) on the
# CH32 USBHS controller (PB8/PB9 -> TS3USB221 -> J1, RP `usbsel usb`), built for the V3F only with the stock
# riscv-none-elf-gcc (as fw/usb3/build.sh). Endpoints (hardware.c): EP1 OUT -> EP1 IN as is (ring buffer),
# EP3 OUT -> EP4 IN and EP5 OUT -> EP6 IN bit-inverted; 512-byte HS bulk packets.
# Sources come from the WCH EVT clone (projects/clone.sh); mechanical patches, nothing else:
#   1. interrupt("WCH-Interrupt-fast") -> interrupt  (WCH GCC hardware-stacking attribute; stock GCC saves registers)
#   2. Run_Core = Run_Core_V3F                       (do not start the V5F; one image, flashed by wchuart.py)
#   3. USART_Printf_Init(115200)                     (was 921600; the CH32 boot baud on the RP CDC1 bridge)
#   4. -DHSE_VALUE=$HSE_HZ (default 12 MHz: rev A board #1 Y2)
#   5. USBHS_RCC_Init: with HSE != 25 MHz the USBHS 480 MHz PLL takes PLLCLK / n = 24 MHz with REFSEL 24 MHz (D84:
#      the EVT SystemInit makes PLLCLK = HSE x 16, 192 MHz from 12 MHz, so n = 8), and the lock wait is bounded and
#      printed (RCC USBHS_PLLRDY sets for any input, D84: the line is a log, not a check). PLLCFGR2 is written directly:
#      the EVT RCC_USBHSPLLReferConfig() does not shift its argument into REFSEL [3:2] (E27: 24M left ref = 25 MHz).
#   6. APP=stream only (E28): fw/usbhs/stream.c replaces Common/hardware.c (DVP -> EP1 IN stream, commands on EP1 OUT)
#      and EP1 IN is put in burst mode (UEP_TX_BURST/_MODE, RM V1.8 25.2.1.17-18, as the OpenSourceLogic analyzer).
# CFLAGS_EXTRA: extra compiler flags (E28: -DRP417_RING_OFS=16 rebuilds the misaligned ring).
# Output: fw/usbhs/build/$OUT.bin (default usbhs_ch372, APP=stream: usbhs_stream; + .elf, .map, patched sources in
# build/src_$APP).
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
EVT=${EVT:-$HERE/../../projects/sdk/ch32h417-evt}
HSE_HZ=${HSE_HZ:-12000000}
APP=${APP:-ch372}
case $APP in ch372) OUT=${OUT:-usbhs_ch372};; stream) OUT=${OUT:-usbhs_stream};; *) echo "APP=ch372|stream"; exit 1;; esac
export SOURCE_DATE_EPOCH=${SOURCE_DATE_EPOCH:-$(git -C "$HERE" log -1 --format=%ct)}   # pins __DATE__/__TIME__
EX=$EVT/examples/USBHS/DEVICE/CH372Device
B=$HERE/build
S=$B/src_$APP
O=$B/obj_$APP
[ -d "$EX" ] || { echo "WCH EVT clone missing: $EX (run projects/clone.sh)"; exit 1; }
mkdir -p "$S" "$O"
for d in Core Debug Ld Peripheral Startup; do cp -r "$EVT/wch/$d" "$S/"; done
cp -r "$EX/Common" "$EX/V3F" "$S/"
grep -rl 'WCH-Interrupt-fast' "$S" | xargs -r sed -i 's/interrupt("WCH-Interrupt-fast")/interrupt/g'
sed -i 's|^#define Run_Core   Run_Core_V3FandV5F|#define Run_Core   Run_Core_V3F|' "$S/Debug/debug.h"
grep -q '^#define Run_Core   Run_Core_V3F$' "$S/Debug/debug.h"
sed -i 's/USART_Printf_Init(921600)/USART_Printf_Init(115200)/' "$S/V3F/User/main.c"
grep -q 'USART_Printf_Init(115200)' "$S/V3F/User/main.c"
python3 - "$S/Common/ch32h417_usbhs_device.c" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
o = """            RCC_USBHSPLLCLKConfig(RCC_USBHSPLLSource_HSE);
            RCC_USBHSPLLReferConfig(RCC_USBHSPLLRefer_25M);
            RCC_USBHSPLLClockSourceDivConfig(RCC_USBHSPLL_IN_Div1);
            RCC_USBHS_PLLCmd(ENABLE);
            while (!(RCC->CTLR & RCC_USBHS_PLLRDY));"""
n = """#if HSE_VALUE == 25000000
            RCC_USBHSPLLCLKConfig(RCC_USBHSPLLSource_HSE);
            RCC_USBHSPLLReferConfig(RCC_USBHSPLLRefer_25M);
            RCC_USBHSPLLClockSourceDivConfig(RCC_USBHSPLL_IN_Div1);
#else       /* rp417 E2 (D84): PLLCLK = HSE x 16 (EVT SystemInit), divided down to 24 MHz */
#if ( HSE_VALUE * 16 ) % 24000000 || ( HSE_VALUE * 16 ) / 24000000 > 32
#error "rp417: PLLCLK (HSE x 16) cannot be divided to 24 MHz"
#endif
            /* Not RCC_USBHSPLLReferConfig(): it ORs the unshifted RCC_USBHSPLLRefer_x value (0..3) into PLLCFGR2, whose
               REFSEL field is bits [3:2] (RCC_USBHSPLL_REFSEL = 0x0C), so 24M sets nothing there (ref stays 25 MHz) */
            RCC->PLLCFGR2 = ( RCC->PLLCFGR2 & ~( RCC_USBHSPLLSRC | RCC_USBHSPLL_REFSEL | RCC_USBHSPLL_IN_DIV ) ) |
                            RCC_USBHSPLLSource_PLL_CLK_DIV | ( (uint32_t)RCC_USBHSPLLRefer_24M << 2 ) |
                            ( (uint32_t)( ( HSE_VALUE * 16 ) / 24000000 - 1 ) << 8 );
#endif
            RCC_USBHS_PLLCmd(ENABLE);
            {   /* rp417 E2: bounded wait, print the result */
                uint32_t n = 0;
                while( !( RCC->CTLR & RCC_USBHS_PLLRDY ) && ++n < 20000000u );
                printf( "rp417 USBHS_PLL %s after %lu polls (PLLCFGR2 %08lx)\\r\\n", ( RCC->CTLR & RCC_USBHS_PLLRDY ) ? "LOCKED" : "NO LOCK",
                        n, RCC->PLLCFGR2 );
            }"""
assert s.count(o) == 1, "USBHS_RCC_Init changed upstream"
s = s.replace(o, n)
if '#include "debug.h"' not in s: s = '#include "debug.h"\n' + s
open(p, "w").write(s)
PY
if [ "$APP" = stream ]; then
	cp "$HERE/stream.c" "$S/Common/hardware.c"
	python3 - "$S/Common/ch32h417_usbhs_device.c" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
o = "    USBHSD->UEP_RX_TOG_AUTO = USBHS_UEP1_R_EN | USBHS_UEP3_R_EN | USBHS_UEP5_R_EN;\n"
assert s.count(o) == 1, "USBHS_Device_Endp_Init changed upstream"
s = s.replace(o, o + "    USBHSD->UEP_TX_BURST = USBHS_UEP1_T_EN;        /* rp417 E28: EP1 IN burst, no zero-length packet */\n"
                     "    USBHSD->UEP_TX_BURST_MODE = USBHS_UEP1_T_EN;\n")
open(p, "w").write(s)
PY
fi

G=riscv-none-elf-gcc
ARCH="-march=rv32imac_zicsr_zifencei -mabi=ilp32"
CF="$ARCH -msmall-data-limit=8 -Os -g -ffunction-sections -fdata-sections -fno-common -std=gnu99 -DCore_V3F
    -DHSE_VALUE=${HSE_HZ}u ${CFLAGS_EXTRA:-} -I$S/V3F/User -I$S/Common -I$S/Debug -I$S/Core -I$S/Peripheral/inc"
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
echo "built $B/$OUT.bin (HSE_VALUE $HSE_HZ) $(sha256sum "$B/$OUT.bin" | cut -c1-16)"
