// rp417 supervisor console on USB CDC0. Commands: see cmd_help() / fw/README.md.
#include "hardware/pwm.h"
#include "hardware/clocks.h"
#include "console.h"
#include "board.h"
#include "chlink.h"
#include "programmer.h"
#include "si5351.h"
#include "links.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico/stdlib.h"
#include "pico/bootrom.h"
#include "hardware/gpio.h"
#include "hardware/uart.h"
#include "tusb.h"

#define FW_VERSION "0.1"
#define CDC_CONSOLE 0

static char line[128];
static size_t line_len;

static void cmd_help(void)
{
	printf("rp417 supervisor " FW_VERSION "\n"
	       "  status                      board state\n"
	       "  vmon                        VSYS and +3V3_CH\n"
	       "  pwr on|off|cycle [ms]       CH32 domain (D25/D29 sequence)\n"
	       "  rst [ms] | rst hold|release CH32 NRST\n"
	       "  usbsel usb|swd              PB8/PB9 -> J1 or RP programmer\n"
	       "  capsel adc|rp               DVP bus source\n"
	       "  sq hsync|vsync <hz>|off     PWM square wave to CH32 PA4/PA5 (ADC_IN4/5)\n"
	       "  cnt run <hz> | cnt stop      PIO counter on D0..D9 + PCLK (E1, D55)\n"
	       "  hv <h> <v> | hv z | hv off   static HSYNC/VSYNC levels; z = input, off = input buffer off too\n"
	       "  cnt <hex>|z                 drive D0..D9 + PCLK (bit 10) on the counter bus / release\n"
	       "  si <0|1|2> <hz|off>         Si5351 output; si phase <0|1> <n>; si reg <n>\n"
	       "  freq [gpio] [gate_ms]       count edges (default MCO GPIO34, 100 ms)\n"
	       "  ch <line>                   send a command to the CH32 (fw/PROTOCOL.md)\n"
	       "  swd | swd rd <reg> [n] | swd t [i cyc]  probe / read stats / SWIO timings\n"
	       "  selftest                    bring-up tests\n"
	       "  bootsel                     reboot the RP into its USB bootloader\n");
	links_help();
}

static void cmd_status(void)
{
	printf("ch32 power %s  +3V3_CH %.2f V  VSYS %.2f V\n", ch_power_is_on() ? "on" : "off",
	       adc_v3v3ch(), adc_vsys());
	printf("usb_sel %s  cap_sel %s  programmer %s\n", usb_sel_is_swd() ? "swd" : "usb",
	       gpio_get_out_level(PIN_CAP_SEL) ? "rp" : "adc", prog_is_attached() ? "attached" : "idle");
	printf("si5351 reg0 %d  clk0 %lu  clk1 %lu  clk2 %lu  oe %x\n", si5351_read_reg(0),
	       (unsigned long)si5351_get_freq(0), (unsigned long)si5351_get_freq(1),
	       (unsigned long)si5351_get_freq(2), si5351_output_mask());
}

// ---------------------------------------------------------------- selftest
static int fails;

static void check(const char *name, bool ok, const char *fmt, ...)
{
	char detail[96] = "";
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(detail, sizeof detail, fmt, ap);
	va_end(ap);
	printf("%-28s %s  %s\n", name, ok ? "PASS" : "FAIL", detail);
	if (!ok) fails++;
}

static void logic_rp_drive(int v)
{
	for (int i = 0; i < 8; i++) {
		gpio_init(PIN_LOGIC_BASE + i);
		gpio_put(PIN_LOGIC_BASE + i, (v >> i) & 1);
		gpio_set_dir(PIN_LOGIC_BASE + i, GPIO_OUT);
	}
}

static void logic_rp_release(void)
{
	for (int i = 0; i < 8; i++) {
		gpio_init(PIN_LOGIC_BASE + i);
		gpio_set_dir(PIN_LOGIC_BASE + i, GPIO_IN);
		gpio_disable_pulls(PIN_LOGIC_BASE + i);
	}
}

static int logic_rp_read(void)
{
	int v = 0;
	for (int i = 0; i < 8; i++) v |= gpio_get(PIN_LOGIC_BASE + i) << i;
	return v;
}

static void selftest(void)
{
	char d[96];
	fails = 0;
	printf("--- rp417 selftest\n");

	float vs = adc_vsys();
	check("VSYS 4.4..5.5 V", vs > 4.4f && vs < 5.5f, "%.2f V", vs);

	int r = ch_power_off();
	float v = adc_v3v3ch();
	check("CH32 off: rail < 0.3 V", r == 0, "%.2f V", v);
	r = ch_power_on();
	v = adc_v3v3ch();
	check("CH32 on: rail > 3.0 V", r == 0, "%.2f V", v);
	// The CH32 just booted: its firmware talks at 115200 whatever the host last set on CDC1 (chlink_baud(), kept
	// across power cycles since 2026-12-03). Test at 115200, give the host's baud back at the end.
	if (chlink_baud() != 115200) printf("    CDC1 host baud %lu: selftest uses 115200, restored after\n", (unsigned long)chlink_baud());
	uart_set_baudrate(uart0, 115200);

	// CH32 boot: retry ping for ~1 s (blank chip or no firmware -> FAIL here)
	int ok = -2;
	for (int i = 0; i < 10 && ok; i++) ok = ch_cmd("ping", d, sizeof d, 100);
	check("CH32 UART ping", ok == 0 && !strcmp(d, "pong"), "%s", ok == 0 ? d : "no answer");
	if (ok) {
		printf("CH32 firmware not answering: skipping CH32-side tests (flash it: minichlink, fw/README.md)\n");
	} else {
		ch_cmd("ver", d, sizeof d, 200);
		printf("    %s\n", d);

		ch_cmd("mco hse", NULL, 0, 200);
		uint32_t f = freq_measure(PIN_MCO, 100);
		// rev A as assembled: 12 MHz on Y2 (D72); a reworked board shows 25 MHz. Either passes, the value is printed.
		bool hse12 = f > 11988000 && f < 12012000, hse25 = f > 24975000 && f < 25025000;
		check("MCO = HSE 12 or 25 MHz +/-0.1%", hse12 || hse25, "%lu Hz%s", (unsigned long)f,
		      hse12 ? " (12 MHz: rev A BOM part, D72)" : "");

		// LOGIC0..7, RP -> CH32
		ch_cmd("lz", NULL, 0, 200);
		static const uint8_t pats[] = { 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80, 0x55, 0xaa, 0x00, 0xff };
		int bad = 0, got = 0;
		for (unsigned i = 0; i < sizeof pats; i++) {
			logic_rp_drive(pats[i]);
			sleep_us(50);
			if (ch_cmd("lin", d, sizeof d, 200) || sscanf(d, "logic %x", &got) != 1 || got != pats[i]) {
				bad = 1;
				break;
			}
		}
		logic_rp_release();
		check("LOGIC0..7 RP->CH32", !bad, bad ? "pattern mismatch (got %02x)" : "12 patterns", got);

		// LOGIC0..7, CH32 -> RP
		bad = 0;
		for (unsigned i = 0; i < sizeof pats; i++) {
			snprintf(d, sizeof d, "lout %02x", pats[i]);
			ch_cmd(d, NULL, 0, 200);
			sleep_us(50);
			got = logic_rp_read();
			if (got != pats[i]) { bad = 1; break; }
		}
		ch_cmd("lz", NULL, 0, 200);
		check("LOGIC0..7 CH32->RP", !bad, bad ? "pattern mismatch (got %02x)" : "12 patterns", got);

		// HSYNC / VSYNC (RP -> CH32)
		bad = 0;
		for (int s = 0; s < 4; s++) {
			gpio_init(PIN_HSYNC);
			gpio_init(PIN_VSYNC);
			gpio_put(PIN_HSYNC, s & 1);
			gpio_put(PIN_VSYNC, (s >> 1) & 1);
			gpio_set_dir(PIN_HSYNC, GPIO_OUT);
			gpio_set_dir(PIN_VSYNC, GPIO_OUT);
			sleep_us(50);
			int h = -1, vv = -1;
			if (ch_cmd("sync", d, sizeof d, 200) || sscanf(d, "hsync %d vsync %d", &h, &vv) != 2 ||
			    h != (s & 1) || vv != ((s >> 1) & 1))
				bad = 1;
		}
		gpio_set_dir(PIN_HSYNC, GPIO_IN);
		gpio_set_dir(PIN_VSYNC, GPIO_IN);
		check("HSYNC/VSYNC RP->CH32", !bad, "");

		// MARK (CH32 -> RP)
		gpio_init(PIN_MARK);
		ch_cmd("mark 1", NULL, 0, 200);
		sleep_us(50);
		int m1 = gpio_get(PIN_MARK);
		ch_cmd("mark 0", NULL, 0, 200);
		sleep_us(50);
		int m0 = gpio_get(PIN_MARK);
		ch_cmd("mark z", NULL, 0, 200);
		check("MARK CH32->RP", m1 == 1 && m0 == 0, "hi %d lo %d", m1, m0);
	}

	int st = si5351_read_reg(0);
	check("Si5351 on I2C0 (0x60)", st >= 0 && !(st & 0x80), "status %02x", st);

	int opmode;
	uint32_t dm;
	r = prog_probe(&opmode, &dm);
	check("CH32 debug module (SWD)", r == 0, "r %d mode %s dmstatus %08lx", r,
	      opmode == 1 ? "SWIO" : opmode == 2 ? "RVSWD" : "-", (unsigned long)dm);
	usb_sel_swd(false);
	uart_set_baudrate(uart0, chlink_baud());

	printf("--- %d failure(s)\n", fails);
	board_led(fails ? LED_R : LED_G);
}

// ---------------------------------------------------------------- dispatcher
static void run(char *s)
{
	char raw[sizeof line];
	snprintf(raw, sizeof raw, "%s", s);
	char *cmd = strtok(s, " \t");
	if (!cmd) return;
	char *a1 = strtok(NULL, " \t");
	char *a2 = strtok(NULL, " \t");

	if (!strcmp(cmd, "help") || !strcmp(cmd, "?")) cmd_help();
	else if (!strcmp(cmd, "status")) cmd_status();
	else if (!strcmp(cmd, "vmon")) printf("VSYS %.3f V  +3V3_CH %.3f V\n", adc_vsys(), adc_v3v3ch());
	else if (!strcmp(cmd, "pwr") && a1) {
		int r = 0;
		if (!strcmp(a1, "on")) r = ch_power_on();
		else if (!strcmp(a1, "off")) r = ch_power_off();
		else if (!strcmp(a1, "cycle")) {
			r = ch_power_off();
			sleep_ms(a2 ? atoi(a2) : 100);
			r |= ch_power_on();
		} else { printf("?\n"); return; }
		printf("%s  +3V3_CH %.2f V\n", r ? "rail check FAILED" : "ok", adc_v3v3ch());
	} else if (!strcmp(cmd, "rst")) {
		if (a1 && !strcmp(a1, "hold")) ch_reset_hold(true);
		else if (a1 && !strcmp(a1, "release")) ch_reset_hold(false);
		else ch_reset_pulse(a1 ? atoi(a1) : 10);
		printf("ok\n");
	} else if (!strcmp(cmd, "usbsel") && a1) {
		usb_sel_swd(!strcmp(a1, "swd"));
		printf("usb_sel %s\n", usb_sel_is_swd() ? "swd" : "usb");
	} else if (!strcmp(cmd, "capsel") && a1) {
		cap_sel_rp(!strcmp(a1, "rp"));
		printf("ok\n");
	} else if (!strcmp(cmd, "cnt") && a1 && !strcmp(a1, "run")) {
		// cnt run <hz>: PIO counter on the counter bus at PCLK = hz (rounded to clk_sys/2/div), E1
		if (!ch_power_is_on()) printf("err ch32 off\n");
		else printf("cnt pclk %.3f Hz\n", counter_start(a2 ? strtod(a2, NULL) : 1e6));
	} else if (!strcmp(cmd, "cnt") && a1 && !strcmp(a1, "stop")) {
		counter_stop();
		printf("ok\n");
	} else if (!strcmp(cmd, "hv") && a1) {
		// hv <h> <v> | hv z: static HSYNC/VSYNC levels to CH32 PA4/PA5 (DVP sync), or release
		if (!strcmp(a1, "z") || !strcmp(a1, "off")) {
			// z: input (pad input buffer on); off: input buffer disabled too (RP2350-E9 leakage, for analog use, E3)
			gpio_set_function(PIN_HSYNC, GPIO_FUNC_SIO); gpio_set_function(PIN_VSYNC, GPIO_FUNC_SIO);
			gpio_set_dir(PIN_HSYNC, GPIO_IN); gpio_set_dir(PIN_VSYNC, GPIO_IN);
			gpio_disable_pulls(PIN_HSYNC); gpio_disable_pulls(PIN_VSYNC);
			gpio_set_input_enabled(PIN_HSYNC, a1[0] == 'z'); gpio_set_input_enabled(PIN_VSYNC, a1[0] == 'z');
			printf("ok\n");
		}
		else if (!ch_power_is_on()) printf("err ch32 off\n");
		else {
			gpio_set_function(PIN_HSYNC, GPIO_FUNC_SIO); gpio_set_function(PIN_VSYNC, GPIO_FUNC_SIO);
			gpio_put(PIN_HSYNC, atoi(a1) & 1); gpio_put(PIN_VSYNC, a2 ? atoi(a2) & 1 : 0);
			gpio_set_dir(PIN_HSYNC, GPIO_OUT); gpio_set_dir(PIN_VSYNC, GPIO_OUT);
			printf("ok\n");
		}
	} else if (!strcmp(cmd, "cnt") && a1) {
		// Static pattern on the counter bus (GPIO20..29 = D0..D9, GPIO30 = PCLK) for capture-path wiring tests.
		// Only with the CH32 domain on (D29); 'cnt z' or a CH32 power-off releases the lines.
		const uint32_t mask = 0x7ffu << PIN_CNT_BASE;
		if (!strcmp(a1, "z")) { gpio_set_dir_in_masked(mask); printf("ok\n"); }
		else if (!ch_power_is_on()) printf("err ch32 off\n");
		else {
			uint32_t v = strtoul(a1, NULL, 16) & 0x7ff;
			gpio_put_masked(mask, v << PIN_CNT_BASE);
			gpio_set_dir_out_masked(mask);
			printf("ok\n");
		}
	} else if (!strcmp(cmd, "sq") && a1 && a2) {
		// sq <hsync|vsync> <hz>|off: 50 % PWM square wave on GPIO31/32 (-> 33R -> CH32 PA4/PA5 = ADC_IN4/5)
		uint pin = !strcmp(a1, "hsync") ? PIN_HSYNC : PIN_VSYNC;
		if (!strcmp(a2, "off")) { pwm_set_enabled(pwm_gpio_to_slice_num(pin), false); gpio_set_function(pin, GPIO_FUNC_SIO); printf("ok\n"); }
		else if (!ch_power_is_on()) printf("err ch32 off\n");
		else {
			uint32_t hz = strtoul(a2, NULL, 0), sys = clock_get_hz(clk_sys);
			uint slice = pwm_gpio_to_slice_num(pin);
			uint32_t div16 = 16, top;   // clkdiv in 1/16 steps, top <= 65535
			do { top = (uint32_t)((uint64_t)sys * 16 / div16 / (hz ? hz : 1)) - 1; if (top > 65535) div16 *= 2; } while (top > 65535 && div16 < 256 * 16);
			pwm_set_clkdiv_int_frac(slice, div16 / 16, div16 % 16);
			pwm_set_wrap(slice, top);
			pwm_set_chan_level(slice, pwm_gpio_to_channel(pin), (top + 1) / 2);
			gpio_set_function(pin, GPIO_FUNC_PWM);
			pwm_set_enabled(slice, true);
			printf("sq %s %.3f Hz (top %lu div %lu/16)\n", a1, (double)sys * 16 / div16 / (top + 1), (unsigned long)top, (unsigned long)div16);
		}
	} else if (!strcmp(cmd, "si") && a1) {
		if (!strcmp(a1, "phase") && a2) {
			char *a3 = strtok(NULL, " \t");
			printf("%s\n", si5351_set_phase(atoi(a2), a3 ? atoi(a3) : 0) ? "err" : "ok");
		} else if (!strcmp(a1, "reg") && a2) {
			printf("reg %d = %d\n", atoi(a2), si5351_read_reg(atoi(a2)));
		} else if (a2) {
			uint32_t hz = strcmp(a2, "off") ? strtoul(a2, NULL, 0) : 0;
			int r = si5351_set_freq(atoi(a1), hz);
			printf(r ? "err %d\n" : "ok\n", r);
		} else printf("?\n");
	} else if (!strcmp(cmd, "freq")) {
		uint pin = a1 ? atoi(a1) : PIN_MCO;
		uint32_t gate = a2 ? atoi(a2) : 100;
		printf("GPIO%u: %lu Hz\n", pin, (unsigned long)freq_measure(pin, gate));
	} else if (!strcmp(cmd, "ch")) {
		// forward everything after "ch " verbatim
		char *buf = strstr(raw, "ch") + 2;
		while (*buf == ' ' || *buf == '\t') buf++;
		char d[96];
		int r = ch_cmd(buf, d, sizeof d, 500);
		if (d[0]) printf("%s\n", d);
		printf("%s\n", r == 0 ? "ok" : r == -1 ? "err" : "timeout");
	} else if (!strcmp(cmd, "swd")) {
		if (a1 && !strcmp(a1, "t")) {
			// swd t [idx cycles]: show / set SWIO timings
			if (a2) { char *a3 = strtok(NULL, " \t"); if (a3) bb_swio_cyc[atoi(a2) % 7] = atoi(a3); }
			printf("swio cyc: 1lo %lu 0lo %lu hi %lu rdlo %lu rdpre %lu rdsmp %lu rdrec %lu\n",
			       bb_swio_cyc[0], bb_swio_cyc[1], bb_swio_cyc[2], bb_swio_cyc[3], bb_swio_cyc[4],
			       bb_swio_cyc[5], bb_swio_cyc[6]);
		} else if (a1 && !strcmp(a1, "raw")) {
			uint32_t v = 0;
			uint8_t reg = a2 ? (uint8_t)strtoul(a2, NULL, 16) : 0x11;
			for (int i = 0; i < 4; i++) { prog_raw_read(reg, &v); printf("raw %02x: %08lx\n", reg, (unsigned long)v); }
		} else if (a1 && !strcmp(a1, "rd")) {
			// swd rd <reg hex> [n]: read n times, list distinct values
			uint32_t vals[8];
			int cnt[8], nerr;
			int n = a2 ? atoi(strtok(NULL, " \t") ?: "100") : 100;
			uint8_t reg = a2 ? (uint8_t)strtoul(a2, NULL, 16) : 0x11;
			int nv = prog_read_stats(reg, n, vals, cnt, 8, &nerr);
			if (nv < 0) printf("probe failed %d\n", nv);
			else {
				printf("reg %02x x%d: %d distinct, %d err/overflow\n", reg, n, nv, nerr);
				for (int k = 0; k < nv; k++) printf("  %08lx x%d\n", (unsigned long)vals[k], cnt[k]);
			}
		} else {
			int opmode;
			uint32_t dm;
			int r = prog_probe(&opmode, &dm);
			printf("probe %d  mode %d  dmstatus %08lx\n", r, opmode, (unsigned long)dm);
		}
	} else if (!strcmp(cmd, "selftest")) selftest();
	else if (!strcmp(cmd, "bootsel")) {
		printf("rebooting to BOOTSEL\n");
		sleep_ms(100);
		reset_usb_boot(0, 0);
	} else {
		char *a3 = strtok(NULL, " \t");
		if (!links_cmd(cmd, a1, a2, a3)) printf("unknown '%s' (help)\n", cmd);
	}
}

void console_task(void)
{
	while (tud_cdc_n_available(CDC_CONSOLE)) {
		int c = tud_cdc_n_read_char(CDC_CONSOLE);
		if (c < 0) break;
		if (c == '\r' || c == '\n') {
			tud_cdc_n_write_str(CDC_CONSOLE, "\r\n");
			line[line_len] = 0;
			line_len = 0;
			run(line);
			printf("> ");
		} else if ((c == 8 || c == 127) && line_len) {
			line_len--;
			tud_cdc_n_write_str(CDC_CONSOLE, "\b \b");
		} else if (c >= ' ' && line_len < sizeof line - 1) {
			line[line_len++] = (char)c;
			tud_cdc_n_write_char(CDC_CONSOLE, (char)c);
		}
		tud_cdc_n_write_flush(CDC_CONSOLE);
	}
}
