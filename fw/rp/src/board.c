// rp417 RP2354B supervisor — board-level control (power, reset, switches, monitors).
#include "board.h"
#include "si5351.h"
#include "chlink.h"

#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "hardware/uart.h"
#include "edgecount.pio.h"
#include "counter.pio.h"
#include "hardware/clocks.h"
#include <string.h>

// Every RP GPIO that reaches the CH32 domain (D29): must be high-Z while the CH32 is off.
static const uint8_t ch_pins[] = {
	PIN_UART_TX, PIN_UART_RX, PIN_CH_SDA, PIN_CH_SCL,
	6, 7, 8, 9, 10, 11,                       // QSPI
	12, 13, 14, 15, 16, 17, 18, 19,           // LOGIC0..7
	20, 21, 22, 23, 24, 25, 26, 27, 28, 29,   // counter D0..D9 (through the capture switch)
	PIN_CNT_PCLK, PIN_HSYNC, PIN_VSYNC, PIN_MARK, PIN_MCO,
	PIN_SWIO, PIN_SWCLK,
};

static bool ch_on;

static void pin_input(uint pin)
{
	gpio_init(pin);              // SIO, input, output latch 0
	gpio_set_dir(pin, GPIO_IN);
	gpio_disable_pulls(pin);
}

static void pin_output(uint pin, bool value)
{
	gpio_init(pin);
	gpio_put(pin, value);
	gpio_set_dir(pin, GPIO_OUT);
}

void board_led(uint8_t rgb)
{
	gpio_put(PIN_LED_R, !(rgb & LED_R));
	gpio_put(PIN_LED_G, !(rgb & LED_G));
	gpio_put(PIN_LED_B, !(rgb & LED_B));
}

void ch_lines_release(void)
{
	uart_deinit(uart0);
	for (unsigned i = 0; i < sizeof ch_pins; i++) pin_input(ch_pins[i]);
	// NRST: open-drain emulation, released = input (CH32 has its own pull-up + C36 100 nF)
	pin_input(PIN_CH_NRST);
}

void ch_lines_enable(void)
{
	uart_init(uart0, chlink_baud());   // the host's CDC1 baud survives a CH32 power cycle (was 115200 always)
	gpio_set_function(PIN_UART_TX, GPIO_FUNC_UART);
	gpio_set_function(PIN_UART_RX, GPIO_FUNC_UART);
	gpio_pull_up(PIN_UART_RX);   // idle high if the CH32 has PA9 floating (e.g. in reset)
}

void board_init_safe(void)
{
	// LEDs first (active low): red while initialising
	pin_output(PIN_LED_R, 0);
	pin_output(PIN_LED_G, 1);
	pin_output(PIN_LED_B, 1);

	// Switches to their hardware defaults: USB connector, ADC10065 on the DVP bus
	pin_output(PIN_USB_SEL, 0);
	pin_output(PIN_CAP_SEL, 0);
	gpio_disable_pulls(PIN_SAO_SDA);
	gpio_disable_pulls(PIN_SAO_SCL);

	adc_init();
	adc_gpio_init(PIN_ADC_V3V3CH);
	adc_gpio_init(PIN_ADC_VSYS);

	// Si5351: all outputs off (D15 "DDS off"); harmless if the chip does not answer.
	si5351_init();

	// CH32 domain on (D15 standalone default), NRST released
	ch_lines_release();
	pin_output(PIN_CH_PWR_EN, 1);
	ch_on = true;
	sleep_ms(5);
	ch_lines_enable();
}

bool ch_power_is_on(void) { return ch_on; }

int ch_power_off(void)
{
	// D29 order: stop everything that could back-feed, then switch off.
	si5351_output_enable(0x00);
	counter_stop();
	usb_sel_swd(false);
	cap_sel_rp(false);
	ch_lines_release();
	gpio_put(PIN_CH_PWR_EN, 0);
	ch_on = false;
	// TPS22918 quick output discharge (QOD tied to VOUT): wait for the rail to fall
	for (int i = 0; i < 100; i++) {
		sleep_ms(2);
		if (adc_v3v3ch() < 0.3f) return 0;
	}
	return -1;
}

int ch_power_on(void)
{
	ch_lines_release();
	gpio_put(PIN_CH_PWR_EN, 1);
	ch_on = true;
	for (int i = 0; i < 50; i++) {
		sleep_ms(1);
		if (adc_v3v3ch() > 3.0f) {
			sleep_ms(2);
			ch_lines_enable();
			return 0;
		}
	}
	ch_lines_enable();
	return -1;
}

void ch_reset_hold(bool assert)
{
	if (assert) pin_output(PIN_CH_NRST, 0);
	else pin_input(PIN_CH_NRST);
}

void ch_reset_pulse(uint32_t ms)
{
	ch_reset_hold(true);
	sleep_ms(ms ? ms : 10);
	ch_reset_hold(false);
}

void usb_sel_swd(bool swd)
{
	if (swd && !ch_on) return;          // never connect the RP SWD pins to an unpowered CH32 (D29)
	if (!swd) {
		pin_input(PIN_SWIO);
		pin_input(PIN_SWCLK);
	}
	gpio_put(PIN_USB_SEL, swd);
}

bool usb_sel_is_swd(void) { return gpio_get_out_level(PIN_USB_SEL); }

void cap_sel_rp(bool rp) { gpio_put(PIN_CAP_SEL, rp); }

static float adc_read_v(uint ch)
{
	adc_select_input(ch);
	uint32_t acc = 0;
	for (int i = 0; i < 16; i++) acc += adc_read();
	return (acc / 16.0f) * 3.3f / 4096.0f;   // ADC_AVDD = +3V3 (no external reference)
}

float adc_v3v3ch(void) { return adc_read_v(PIN_ADC_V3V3CH - 40) * 2.0f; }
float adc_vsys(void)   { return adc_read_v(PIN_ADC_VSYS - 40) * (156.0f / 56.0f); }

// ---- frequency counter (PIO1, GPIO base 16 so it can reach GPIO16..47)
uint32_t freq_measure(uint pin, uint32_t gate_ms)
{
	if (pin < 16 || pin > 47 || !gate_ms) return 0;
	PIO pio = pio1;
	static int offset = -1;
	static int sm = -1;
	if (offset < 0) {
		pio_set_gpio_base(pio, 16);
		offset = pio_add_program(pio, &edgecount_program);
		sm = pio_claim_unused_sm(pio, true);
	}
	pio_sm_config c = edgecount_program_get_default_config(offset);
	sm_config_set_in_pins(&c, pin);
	pio_sm_init(pio, sm, offset, &c);
	pio_sm_exec(pio, sm, pio_encode_mov_not(pio_x, pio_null));   // X = 0xffffffff
	pio_sm_set_enabled(pio, sm, true);
	sleep_ms(gate_ms);
	pio_sm_set_enabled(pio, sm, false);
	pio_sm_exec(pio, sm, pio_encode_mov(pio_isr, pio_x));
	pio_sm_exec(pio, sm, pio_encode_push(false, false));
	uint32_t x = pio_sm_get(pio, sm);
	uint32_t edges = 0xffffffffu - x;
	return (uint32_t)((uint64_t)edges * 1000u / gate_ms);
}

// ---- E1 counter pattern (D55): pio0 SM0, base 0, OUT = GPIO20..29, side-set = GPIO30
static int cnt_offset = -1;
static const uint CNT_SM = 0;

double counter_start(double hz)
{
	PIO pio = pio0;
	if (cnt_offset < 0) cnt_offset = pio_add_program(pio, &counter_program);
	pio_sm_set_enabled(pio, CNT_SM, false);
	pio_sm_config c = counter_program_get_default_config(cnt_offset);
	sm_config_set_out_pins(&c, PIN_CNT_BASE, 10);
	sm_config_set_sideset_pins(&c, PIN_CNT_PCLK);
	double div = (double)clock_get_hz(clk_sys) / 2.0 / hz;
	if (div < 1.0) div = 1.0;
	if (div > 65535.0) div = 65535.0;
	uint32_t d16 = (uint32_t)(div * 256.0 + 0.5);   // 16.8 fixed point
	sm_config_set_clkdiv_int_frac8(&c, d16 >> 8, d16 & 0xff);
	for (uint p = PIN_CNT_BASE; p <= PIN_CNT_PCLK; p++) pio_gpio_init(pio, p);
	pio_sm_set_consecutive_pindirs(pio, CNT_SM, PIN_CNT_BASE, 11, true);
	pio_sm_init(pio, CNT_SM, cnt_offset, &c);
	pio_sm_exec(pio, CNT_SM, pio_encode_set(pio_x, 0));
	pio_sm_set_enabled(pio, CNT_SM, true);
	return (double)clock_get_hz(clk_sys) / 2.0 / ((double)d16 / 256.0);
}

void counter_stop(void)
{
	if (cnt_offset < 0) return;
	pio_sm_set_enabled(pio0, CNT_SM, false);
	for (uint p = PIN_CNT_BASE; p <= PIN_CNT_PCLK; p++) { gpio_init(p); gpio_set_dir(p, GPIO_IN); gpio_disable_pulls(p); }
}

// ---- E33 (2026-12-04): CH32 power-on / reset timing. Rail +3V3_CH on ADC0 (GPIO40, /2 divider), single ADC reads
// (~2 us each). UART RX (GPIO1) listens from PWR_EN high; TX stays high-Z until the rail is up (D29).
#define PT_MAX 6000
static uint16_t pt_mv[PT_MAX];
static uint32_t pt_us[PT_MAX];
static int pt_n;

static int wait_banner(uint64_t t0, uint32_t tmo_ms, uint32_t *t_first, uint32_t *t_line, char *buf, size_t blen)
{
	size_t len = 0;
	*t_first = *t_line = 0;
	uint64_t end = time_us_64() + (uint64_t)tmo_ms * 1000;
	while (time_us_64() < end) {
		if (!uart_is_readable(uart0)) continue;
		char c = uart_getc(uart0);
		uint32_t t = (uint32_t)(time_us_64() - t0);
		if (!*t_first) *t_first = t;
		if (c == '\r') continue;
		if (c == '\n') {
			buf[len] = 0;
			if (strstr(buf, "boot")) { *t_line = t; return 0; }
			len = 0;
			continue;
		}
		if (len < blen - 1) buf[len++] = c;
	}
	buf[len] = 0;
	return -1;
}

int ch_power_timing(bool on, struct pwr_timing *r)
{
	memset(r, 0, sizeof *r);
	adc_select_input(PIN_ADC_V3V3CH - 40);
	char line[64];
	if (on) {
		if (ch_on && ch_power_off()) return -1;
		sleep_ms(200);
		uart_init(uart0, 115200);
		gpio_set_function(PIN_UART_RX, GPIO_FUNC_UART);
		gpio_pull_up(PIN_UART_RX);
		while (uart_is_readable(uart0)) (void)uart_getc(uart0);
		uint64_t t0 = time_us_64();
		gpio_put(PIN_CH_PWR_EN, 1);
		pt_n = 0;
		for (;;) {
			uint32_t t = (uint32_t)(time_us_64() - t0);
			uint32_t mv = adc_read() * 3300u * 2u / 4096u;
			if (pt_n < PT_MAX) { pt_us[pt_n] = t; pt_mv[pt_n] = mv; pt_n++; }
			if (!r->t10 && mv >= 330) r->t10 = t;
			if (!r->t90 && mv >= 2970) r->t90 = t;
			if (!r->t3v0 && mv >= 3000) r->t3v0 = t;
			if (mv > r->vmax_mv) r->vmax_mv = mv;
			if ((r->t3v0 && t > r->t3v0 + 2000) || t > 50000) break;
		}
		ch_on = true;
		gpio_set_function(PIN_UART_TX, GPIO_FUNC_UART);   // rail up: TX may drive now (uart0 kept at 115200)
		int b = wait_banner(t0, 3000, &r->t_first, &r->t_banner, line, sizeof line);
		uart_set_baudrate(uart0, chlink_baud());
		return r->t3v0 ? b : -2;
	}
	// off: release every line first (D29), then sample the discharge (TPS22918 QOD)
	si5351_output_enable(0x00);
	counter_stop();
	usb_sel_swd(false);
	cap_sel_rp(false);
	ch_lines_release();
	uint64_t t0 = time_us_64();
	gpio_put(PIN_CH_PWR_EN, 0);
	ch_on = false;
	pt_n = 0;
	for (;;) {
		uint32_t t = (uint32_t)(time_us_64() - t0);
		uint32_t mv = adc_read() * 3300u * 2u / 4096u;
		if (pt_n < PT_MAX) { pt_us[pt_n] = t; pt_mv[pt_n] = mv; pt_n++; }
		if (!r->t90 && mv <= 2970) r->t90 = t;
		if (!r->t10 && mv <= 330) r->t10 = t;
		if ((r->t10 && t > r->t10 + 2000) || t > 200000) break;
	}
	return r->t10 ? 0 : -2;
}

int ch_reset_timing(uint32_t hold_ms, struct pwr_timing *r)
{
	memset(r, 0, sizeof *r);
	char line[64];
	if (!ch_on) return -1;
	uart_set_baudrate(uart0, 115200);
	ch_reset_hold(true);
	sleep_ms(hold_ms ? hold_ms : 10);
	while (uart_is_readable(uart0)) (void)uart_getc(uart0);
	uint64_t t0 = time_us_64();
	ch_reset_hold(false);
	int b = wait_banner(t0, 3000, &r->t_first, &r->t_banner, line, sizeof line);
	uart_set_baudrate(uart0, chlink_baud());
	return b;
}

int ch_power_trace(const uint16_t **mv, const uint32_t **us)
{
	*mv = pt_mv;
	*us = pt_us;
	return pt_n;
}
