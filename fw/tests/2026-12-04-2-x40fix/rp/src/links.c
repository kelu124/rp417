// rp417 supervisor — E29–E33 link tests (2026-12-04): QSPI slave, LOGIC bus sampler/driver, I2C master, latency
// probe, power/reset timing. Commands in links_help(); host scripts in fw/tools/bringup/ (links_*.py).
#include "links.h"
#include "board.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "pico/stdlib.h"
#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "hardware/pio.h"
#include "links.pio.h"

// Pattern shared with the CH32 (fw/ch32/links.c): byte i = low byte of the i-th xorshift32 output.
static uint32_t xs32(uint32_t *s)
{
	uint32_t x = *s;
	x ^= x << 13; x ^= x >> 17; x ^= x << 5;
	return *s = x;
}

#define BUF_WORDS 16384   // 64 KB
static uint32_t buf[BUF_WORDS] __attribute__((aligned(4)));
static uint8_t ring[256] __attribute__((aligned(256)));

// ---------------------------------------------------------------- pio2 (GPIO base 0)
#define P2 pio2
enum { SM_QRX = 0, SM_QTX = 1, SM_LS = 2, SM_LD = 3 };
static int off_qrx = -1, off_qtx, off_ls, off_ld;
static int dma_ch = -1;

static void p2_init(void)
{
	if (off_qrx >= 0) return;
	pio_set_gpio_base(P2, 0);
	off_qrx = pio_add_program(P2, &qspi_rx_program);
	off_qtx = pio_add_program(P2, &qspi_tx_program);
	off_ls = pio_add_program(P2, &lsample_program);
	off_ld = pio_add_program(P2, &ldrive_program);
	dma_ch = dma_claim_unused_channel(true);
}

static void pins_release(uint first, uint n)
{
	for (uint p = first; p < first + n; p++) { gpio_init(p); gpio_set_dir(p, GPIO_IN); gpio_disable_pulls(p); }
}

static void p2_stop(void)
{
	if (off_qrx < 0) return;
	for (int sm = 0; sm < 4; sm++) pio_sm_set_enabled(P2, sm, false);
	dma_channel_abort(dma_ch);
	P2->input_sync_bypass = 0;
	pins_release(6, 6);    // QSPI
	pins_release(12, 8);   // LOGIC0..7
}

static void rx_dma(uint sm, uint32_t words)
{
	dma_channel_config c = dma_channel_get_default_config(dma_ch);
	channel_config_set_read_increment(&c, false);
	channel_config_set_write_increment(&c, true);
	channel_config_set_dreq(&c, pio_get_dreq(P2, sm, false));
	dma_channel_configure(dma_ch, &c, buf, &P2->rxf[sm], words, true);
}

static bool dma_wait(uint32_t ms)
{
	absolute_time_t end = make_timeout_time_ms(ms);
	while (dma_channel_is_busy(dma_ch))
		if (absolute_time_diff_us(get_absolute_time(), end) <= 0) return false;
	return true;
}

// ---------------------------------------------------------------- E29 QSPI
static uint32_t q_n;

static void qspi_arm_rx(uint32_t n, bool bypass)
{
	p2_init();
	p2_stop();
	q_n = n;
	memset(buf, 0, sizeof buf);
	for (uint p = 6; p <= 11; p++) { pio_gpio_init(P2, p); gpio_disable_pulls(p); }
	pio_sm_set_consecutive_pindirs(P2, SM_QRX, 6, 6, false);
	pio_sm_config c = qspi_rx_program_get_default_config(off_qrx);
	sm_config_set_in_pins(&c, 8);
	sm_config_set_in_shift(&c, false, true, 32);
	sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
	pio_sm_init(P2, SM_QRX, off_qrx, &c);
	P2->input_sync_bypass = bypass ? (0x3fu << 6) : 0;
	rx_dma(SM_QRX, n / 4);
	pio_sm_set_enabled(P2, SM_QRX, true);
}

static void qspi_arm_tx(uint32_t n, uint32_t seed, bool bypass)
{
	p2_init();
	p2_stop();
	q_n = n;
	uint32_t s = seed;
	for (uint32_t i = 0; i < n / 4; i++) {   // big-endian packing: first byte, high nibble first, leaves first
		uint32_t w = 0;
		for (int k = 0; k < 4; k++) w = (w << 8) | (xs32(&s) & 0xff);
		buf[i] = w;
	}
	buf[n / 4] = 0;   // the PIO pulls one word ahead
	for (uint p = 6; p <= 11; p++) { pio_gpio_init(P2, p); gpio_disable_pulls(p); }
	pio_sm_set_consecutive_pindirs(P2, SM_QTX, 6, 6, false);
	pio_sm_config c = qspi_tx_program_get_default_config(off_qtx);
	sm_config_set_out_pins(&c, 8, 4);
	sm_config_set_set_pins(&c, 8, 4);
	sm_config_set_out_shift(&c, false, true, 32);
	sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
	pio_sm_init(P2, SM_QTX, off_qtx, &c);
	P2->input_sync_bypass = bypass ? (0x3u << 6) : 0;   // SCK, nCS only (IO0..3 are outputs here)
	dma_channel_config d = dma_channel_get_default_config(dma_ch);
	channel_config_set_read_increment(&d, true);
	channel_config_set_write_increment(&d, false);
	channel_config_set_dreq(&d, pio_get_dreq(P2, SM_QTX, true));
	dma_channel_configure(dma_ch, &d, &P2->txf[SM_QTX], buf, n / 4 + 1, true);
	pio_sm_set_enabled(P2, SM_QTX, true);
}

static void qspi_check(uint32_t seed)
{
	bool done = dma_wait(200);
	uint32_t got_words = q_n / 4 - dma_channel_hw_addr(dma_ch)->transfer_count;
	pio_sm_set_enabled(P2, SM_QRX, false);
	uint32_t s = seed, bad = 0, first = 0xffffffff;
	uint8_t g0 = 0, e0 = 0;
	for (uint32_t i = 0; i < q_n; i++) {
		uint8_t e = xs32(&s) & 0xff;
		uint8_t g = buf[i / 4] >> (24 - 8 * (i % 4));
		if (g != e) { if (!bad) { first = i; g0 = g; e0 = e; } bad++; }
	}
	printf("qspi rx n %lu done %d words %lu bad %lu first %ld got %02x exp %02x\n", (unsigned long)q_n, done,
	       (unsigned long)got_words, (unsigned long)bad, (long)first, g0, e0);
	p2_stop();
}

// ---------------------------------------------------------------- E30 LOGIC
static uint32_t ls_n;

static void lsample_arm(uint32_t n, float div)
{
	p2_init();
	p2_stop();
	if (n > BUF_WORDS * 4) n = BUF_WORDS * 4;
	ls_n = n & ~3u;
	memset(buf, 0, sizeof buf);
	for (uint p = 12; p <= 19; p++) { pio_gpio_init(P2, p); gpio_disable_pulls(p); }
	pio_sm_set_consecutive_pindirs(P2, SM_LS, 12, 8, false);
	pio_sm_config c = lsample_program_get_default_config(off_ls);
	sm_config_set_in_pins(&c, 12);
	sm_config_set_in_shift(&c, true, true, 32);
	sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_RX);
	sm_config_set_clkdiv(&c, div);
	pio_sm_init(P2, SM_LS, off_ls, &c);
	rx_dma(SM_LS, ls_n / 4);
	pio_sm_set_enabled(P2, SM_LS, true);
}

static uint8_t gray_dec(uint8_t g)
{
	uint8_t b = g;
	for (int k = 1; k < 8; k++) b ^= g >> k;
	return b;
}

// Analyse the capture. mode 0 = Gray sequence (steps of the decoded index must be 0 or +1),
// mode 1 = skew: LOGIC bits in mask toggle together; count samples that are neither all-0 nor all-1 on the mask.
static void lsample_result(int mode, uint8_t mask)
{
	bool done = dma_wait(500);
	uint32_t got = ls_n / 4 - dma_channel_hw_addr(dma_ch)->transfer_count;
	pio_sm_set_enabled(P2, SM_LS, false);
	const uint8_t *v = (const uint8_t *)buf;
	uint32_t n = got * 4;
	if (mode == 0) {
		uint32_t steps = 0, bad = 0, firstbad = 0xffffffff, run = 0, rmin = 0xffffffff, rmax = 0, rsum = 0, nruns = 0;
		uint8_t prev = gray_dec(v[0]);
		for (uint32_t i = 1; i < n; i++) {
			uint8_t x = gray_dec(v[i]);
			uint8_t d = x - prev;
			run++;
			if (d == 0) continue;
			if (d != 1) { if (!bad) firstbad = i; bad++; }
			steps++;
			if (steps > 1) {   // complete runs only
				if (run < rmin) rmin = run;
				if (run > rmax) rmax = run;
				rsum += run;
				nruns++;
			}
			run = 0;
			prev = x;
		}
		printf("lsamp gray n %lu done %d steps %lu bad %lu firstbad %ld run min %lu max %lu mean %.3f\n",
		       (unsigned long)n, done, (unsigned long)steps, (unsigned long)bad, (long)firstbad,
		       (unsigned long)(nruns ? rmin : 0), (unsigned long)rmax, nruns ? (double)rsum / nruns : 0.0);
	} else {
		uint32_t mid = 0, edges = 0, maxmid = 0, cur = 0;
		int last = -1;
		for (uint32_t i = 0; i < n; i++) {
			uint8_t x = v[i] & mask;
			if (x != 0 && x != mask) { mid++; cur++; if (cur > maxmid) maxmid = cur; continue; }
			cur = 0;
			int lv = x == mask;
			if (last >= 0 && lv != last) edges++;
			last = lv;
		}
		printf("lsamp skew n %lu done %d mask %02x edges %lu mid %lu maxmid %lu\n", (unsigned long)n, done, mask,
		       (unsigned long)edges, (unsigned long)mid, (unsigned long)maxmid);
	}
	p2_stop();
}

// Raw dump of the capture around index i (hex), for the host script
static void lsample_dump(uint32_t i, uint32_t k)
{
	const uint8_t *v = (const uint8_t *)buf;
	if (i >= BUF_WORDS * 4) i = 0;
	if (k > 64) k = 64;
	printf("dump %lu:", (unsigned long)i);
	for (uint32_t j = i; j < i + k && j < BUF_WORDS * 4; j++) printf(" %02x", v[j]);
	printf("\n");
}

static double ldrive_start(int gray, double hz)
{
	p2_init();
	p2_stop();
	for (int i = 0; i < 256; i++) ring[i] = gray ? (uint8_t)(i ^ (i >> 1)) : (uint8_t)i;
	for (uint p = 12; p <= 19; p++) pio_gpio_init(P2, p);
	pio_sm_set_consecutive_pindirs(P2, SM_LD, 12, 8, true);
	pio_sm_config c = ldrive_program_get_default_config(off_ld);
	sm_config_set_out_pins(&c, 12, 8);
	sm_config_set_out_shift(&c, true, true, 32);
	sm_config_set_fifo_join(&c, PIO_FIFO_JOIN_TX);
	double div = (double)clock_get_hz(clk_sys) / hz;
	if (div < 1.0) div = 1.0;
	uint32_t d = (uint32_t)div;   // integer divider: no fractional jitter
	if (d > 65535) d = 65535;
	sm_config_set_clkdiv_int_frac8(&c, d, 0);
	pio_sm_init(P2, SM_LD, off_ld, &c);
	dma_channel_config dc = dma_channel_get_default_config(dma_ch);
	channel_config_set_read_increment(&dc, true);
	channel_config_set_write_increment(&dc, false);
	channel_config_set_ring(&dc, false, 8);   // 256-byte read ring
	channel_config_set_dreq(&dc, pio_get_dreq(P2, SM_LD, true));
	dma_channel_configure(dma_ch, &dc, &P2->txf[SM_LD], ring, 0xf0000000u | 1u, true);   // RP2350 endless mode
	pio_sm_set_enabled(P2, SM_LD, true);
	return (double)clock_get_hz(clk_sys) / d;
}

// ---------------------------------------------------------------- E31 I2C master (i2c1 on GPIO2/3, slave 0x42)
static void i2c_test(uint32_t khz, uint32_t n, uint32_t seed, bool stop_between)
{
	uint32_t actual = i2c_init(i2c1, khz * 1000);
	gpio_set_function(PIN_CH_SDA, GPIO_FUNC_I2C);
	gpio_set_function(PIN_CH_SCL, GPIO_FUNC_I2C);
	gpio_disable_pulls(PIN_CH_SDA);   // 4.7k pull-ups on +3V3_CH (R on the board)
	gpio_disable_pulls(PIN_CH_SCL);
	uint8_t w[65], r[64];
	uint32_t s = seed, bad = 0, werr = 0, rerr = 0, done = 0, nbadchunk = 0;
	uint64_t tw = 0, tr = 0;
	while (done < n) {
		uint32_t k = n - done > 64 ? 64 : n - done;
		w[0] = 0;
		uint32_t s0 = s;
		for (uint32_t i = 0; i < k; i++) w[1 + i] = xs32(&s) & 0xff;
		uint64_t t = time_us_64();
		int rv = i2c_write_timeout_us(i2c1, 0x42, w, k + 1, false, 20000);
		tw += time_us_64() - t;
		if (rv != (int)k + 1) { werr++; done += k; continue; }
		t = time_us_64();
		rv = i2c_write_timeout_us(i2c1, 0x42, w, 1, !stop_between, 5000);   // E31: repeated start (default) or STOP
		if (rv == 1) rv = i2c_read_timeout_us(i2c1, 0x42, r, k, false, 20000);
		tr += time_us_64() - t;
		if (rv != (int)k) { rerr++; done += k; continue; }
		uint32_t s1 = s0, b0 = bad;
		uint8_t e[64];
		for (uint32_t i = 0; i < k; i++) { e[i] = xs32(&s1) & 0xff; if (r[i] != e[i]) bad++; }
		if (bad != b0 && nbadchunk++ < 3) {
			// which shift explains the chunk? r[i] == e[i + sh] (pointer slip) or r[i] == w[1 + i + sh]
			int sh = 99;
			for (int t = -4; t <= 4 && sh == 99; t++) {
				int okc = 0, cnt = 0;
				for (int i = 4; i < (int)k - 4; i++) { cnt++; okc += r[i] == e[i + t]; }
				if (okc == cnt) sh = t;
			}
			printf("i2c badchunk at %lu (%lu bad) shift %d got %02x %02x %02x %02x exp %02x %02x %02x %02x\n",
			       (unsigned long)done, (unsigned long)(bad - b0), sh, r[0], r[1], r[2], r[3], e[0], e[1], e[2], e[3]);
		}
		done += k;
	}
	printf("i2c %lu kHz actual %lu n %lu wr_us %llu rd_us %llu wr_kBps %.1f rd_kBps %.1f werr %lu rerr %lu bad %lu\n",
	       (unsigned long)khz, (unsigned long)actual, (unsigned long)n, tw, tr, tw ? n * 1000.0 / tw : 0.0,
	       tr ? n * 1000.0 / tr : 0.0, (unsigned long)werr, (unsigned long)rerr, (unsigned long)bad);
	i2c_deinit(i2c1);
	pins_release(PIN_CH_SDA, 2);
}

// ---------------------------------------------------------------- E32 latency (pio1, GPIO base 16)
#define LAT_MAX 4000
static uint16_t lat_r[LAT_MAX], lat_f[LAT_MAX];
static int off_lat = -1, sm_lat = -1;

static int cmp16(const void *a, const void *b) { return (int)*(const uint16_t *)a - (int)*(const uint16_t *)b; }

static void stats(const char *name, uint16_t *v, int n, double ns_per)
{
	if (!n) { printf("%s n 0\n", name); return; }
	double sum = 0, sq = 0;
	for (int i = 0; i < n; i++) { sum += v[i]; sq += (double)v[i] * v[i]; }
	double mean = sum / n, sd = sqrt(fmax(0.0, sq / n - mean * mean));
	qsort(v, n, sizeof v[0], cmp16);
	printf("%s n %d min %.1f p50 %.1f p99 %.1f max %.1f mean %.1f sd %.1f ns\n", name, n, v[0] * ns_per,
	       v[n / 2] * ns_per, v[(n * 99) / 100] * ns_per, v[n - 1] * ns_per, mean * ns_per, sd * ns_per);
}

static void latency_run(int n, uint32_t gap_us, uint32_t limit_us)
{
	PIO pio = pio1;
	if (off_lat < 0) {
		pio_set_gpio_base(pio, 16);   // same base as the frequency counter on pio1
		off_lat = pio_add_program(pio, &latency_program);
		sm_lat = pio_claim_unused_sm(pio, true);
	}
	if (n > LAT_MAX) n = LAT_MAX;
	const uint PIN_TRIG = 16;   // LOGIC4 -> CH32 PD10
	gpio_put(PIN_TRIG, 0);
	pio_gpio_init(pio, PIN_TRIG);
	pio_sm_config c = latency_program_get_default_config(off_lat);
	sm_config_set_set_pins(&c, PIN_TRIG, 1);
	sm_config_set_jmp_pin(&c, PIN_MARK);
	pio_sm_init(pio, sm_lat, off_lat, &c);
	pio_sm_set_pins_with_mask64(pio, sm_lat, 0, 1ull << PIN_TRIG);
	pio_sm_set_pindirs_with_mask64(pio, sm_lat, 1ull << PIN_TRIG, 1ull << PIN_TRIG);
	pio_sm_set_enabled(pio, sm_lat, true);
	double cyc_ns = 1e9 / clock_get_hz(clk_sys);
	uint32_t limit = (uint32_t)(limit_us * 1000.0 / cyc_ns / 2);
	int nr = 0, nf = 0, miss_r = 0, miss_f = 0;
	sleep_us(gap_us);
	for (int i = 0; i < n; i++) {
		pio_sm_put_blocking(pio, sm_lat, limit);
		uint32_t xr = pio_sm_get_blocking(pio, sm_lat);
		if (xr == 0 || xr == 0xffffffffu) miss_r++;
		else { uint32_t d = limit - xr; lat_r[nr++] = d > 65535 ? 65535 : d; }
		sleep_us(gap_us + (rand() % (gap_us + 1)));
		pio_sm_put_blocking(pio, sm_lat, limit);
		uint32_t xf = pio_sm_get_blocking(pio, sm_lat);
		if (xf == 0 || xf == 0xffffffffu) miss_f++;
		else { uint32_t d = limit - xf; lat_f[nf++] = d > 65535 ? 65535 : d; }
		sleep_us(gap_us + (rand() % (gap_us + 1)));
	}
	pio_sm_set_enabled(pio, sm_lat, false);
	pins_release(PIN_TRIG, 1);
	printf("lat n %d miss_r %d miss_f %d (2 PIO cycles = %.2f ns per count)\n", n, miss_r, miss_f, 2 * cyc_ns);
	stats("rise", lat_r, nr, 2 * cyc_ns);
	stats("fall", lat_f, nf, 2 * cyc_ns);
}

// ---------------------------------------------------------------- dispatcher
void links_help(void)
{
	printf("  qspi rx <n> [byp] | qspi chk <seed> | qspi tx <n> <seed> [byp] | qspi stop   E29 QSPI slave\n"
	       "  lsamp <n> [div] | lsamp gray | lsamp skew <mask> | lsamp dump <i> [k]   E30 LOGIC sampler\n"
	       "  ldrv gray|bin <hz> | ldrv stop    E30 LOGIC driver (DMA ring)\n"
	       "  i2ct <khz> <n> [seed] [stop]    E31 I2C master to CH32 slave 0x42 (stop: STOP before the read)\n"
	       "  lat <n> [gap_us] [limit_us]     E32 LOGIC4 -> MARK latency\n"
	       "  pwrt on|off | rstt [ms] | pwrdump [step]   E33 power / reset timing\n");
}

bool links_cmd(char *cmd, char *a1, char *a2, char *a3)
{
	if (!strcmp(cmd, "qspi") && a1) {
		if (!ch_power_is_on()) { printf("err ch32 off\n"); return true; }
		if (!strcmp(a1, "rx")) { uint32_t n = a2 ? strtoul(a2, NULL, 0) : 4096; if (n > sizeof buf) n = sizeof buf; qspi_arm_rx(n & ~3u, a3 && atoi(a3)); printf("ok\n"); }
		else if (!strcmp(a1, "chk")) qspi_check(a2 ? strtoul(a2, NULL, 0) : 1);
		else if (!strcmp(a1, "tx") && a2 && a3) {
			uint32_t n = strtoul(a2, NULL, 0);
			if (n > sizeof buf - 4) n = sizeof buf - 4;
			char *a4 = strtok(NULL, " \t");
			qspi_arm_tx(n & ~3u, strtoul(a3, NULL, 0), a4 && atoi(a4));
			printf("ok\n");
		} else if (!strcmp(a1, "stop")) { p2_stop(); printf("ok\n"); }
		else printf("?\n");
		return true;
	}
	if (!strcmp(cmd, "lsamp") && a1) {
		if (!strcmp(a1, "gray")) lsample_result(0, 0);
		else if (!strcmp(a1, "skew")) lsample_result(1, a2 ? strtoul(a2, NULL, 16) : 0x3f);
		else if (!strcmp(a1, "dump")) lsample_dump(a2 ? strtoul(a2, NULL, 0) : 0, a3 ? strtoul(a3, NULL, 0) : 32);
		else {
			if (!ch_power_is_on()) { printf("err ch32 off\n"); return true; }
			lsample_arm(strtoul(a1, NULL, 0), a2 ? strtof(a2, NULL) : 1.0f);
			printf("ok\n");
		}
		return true;
	}
	if (!strcmp(cmd, "ldrv") && a1) {
		if (!strcmp(a1, "stop")) { p2_stop(); printf("ok\n"); }
		else if (!ch_power_is_on()) printf("err ch32 off\n");
		else printf("ldrv %s %.1f Hz\n", a1, ldrive_start(!strcmp(a1, "gray"), a2 ? strtod(a2, NULL) : 1e6));
		return true;
	}
	if (!strcmp(cmd, "i2ct") && a1) {
		if (!ch_power_is_on()) { printf("err ch32 off\n"); return true; }
		char *a4 = strtok(NULL, " \t");
		i2c_test(strtoul(a1, NULL, 0), a2 ? strtoul(a2, NULL, 0) : 256, a3 ? strtoul(a3, NULL, 0) : 1, a4 && !strcmp(a4, "stop"));
		return true;
	}
	if (!strcmp(cmd, "lat")) {
		if (!ch_power_is_on()) { printf("err ch32 off\n"); return true; }
		latency_run(a1 ? atoi(a1) : 1000, a2 ? atoi(a2) : 20, a3 ? atoi(a3) : 2000);
		return true;
	}
	if (!strcmp(cmd, "pwrt") && a1) {
		struct pwr_timing r;
		int rv = ch_power_timing(!strcmp(a1, "on"), &r);
		printf("pwrt %s rv %d t10 %lu t90 %lu t3v0 %lu first %lu banner %lu vmax %lu (us, mV)\n", a1, rv,
		       (unsigned long)r.t10, (unsigned long)r.t90, (unsigned long)r.t3v0, (unsigned long)r.t_first,
		       (unsigned long)r.t_banner, (unsigned long)r.vmax_mv);
		return true;
	}
	if (!strcmp(cmd, "rstt")) {
		struct pwr_timing r;
		int rv = ch_reset_timing(a1 ? atoi(a1) : 10, &r);
		printf("rstt rv %d first %lu banner %lu us\n", rv, (unsigned long)r.t_first, (unsigned long)r.t_banner);
		return true;
	}
	if (!strcmp(cmd, "pwrdump")) {
		const uint16_t *mv;
		const uint32_t *us;
		int n = ch_power_trace(&mv, &us), step = a1 ? atoi(a1) : 10;
		if (step < 1) step = 1;
		printf("trace %d\n", n);
		for (int i = 0; i < n; i += step) printf("%lu %u\n", (unsigned long)us[i], mv[i]);
		printf("end\n");
		return true;
	}
	return false;
}
