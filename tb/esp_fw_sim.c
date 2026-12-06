/*
 * esp_fw_sim.c — the ESP32 firmware's FPGA logic (esp32/w1esp)
 * on a simulated board, called from tb/esp_fw_dpi.sv:
 *
 *  - time: 75 000 simulation cycles per ESP32 millisecond (real time at the
 *    FPGA's 75 MHz; the FPGA's own timer runs faster in simulation, so its
 *    1 s heartbeats come about every 0.11 s here);
 *  - NAND: the same file the testbench's NAND model holds (+nand_img,
 *    +nand_at), one factory bad block (+bad);
 *  - the FPGA: already configured (the simulation is the bitstream), so the
 *    SSPI stream is checked and dropped and DONE goes high at its end;
 *  - wall clock: +esp_unix seconds at time 0, zone +esp_tz minutes;
 *  - touch (+esp_swipe): a finger from x 360 to 120 across the middle in
 *    100 ms, 50 ms after the FPGA reaches RUN, through w1_touch;
 *  - the phone (+esp_phone): 80 ms after RUN, Gadgetbridge's lines for a
 *    new time (2026-11-13 18:45:00 UTC, zone +3), a notification and the
 *    weather go through w1_gb as on the watch; what the FPGA sends for the
 *    phone is printed as "#ESP to phone <line>".
 *
 * It prints "#ESP ..." lines: states, NVS writes, every frame received.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "w1_esp.h"
#include "w1_touch.h"
#include "w1_gb.h"

#define CYC_PER_MS 75000

static struct {
	struct w1_esp e;
	uint64_t cyc;
	uint32_t ms_extra;         /* the ESP32's sleeps during configuration */
	uint8_t *nand;
	uint64_t nand_at, nand_len;
	int bad;
	uint64_t unix_ms;
	int16_t tz;
	bool power, configured;
	uint8_t txq[4096];
	unsigned tx_head, tx_n;
	int errors, hellos, run_ms;
	int swipe, phone;
	struct w1_touch touch;
	struct w1_gb gb;
	struct w1_gb_music music;
} S;

static uint32_t h_now(void *c)
{
	(void)c;
	return (uint32_t)(S.cyc / CYC_PER_MS) + S.ms_extra;
}
static void h_sleep(void *c, uint32_t ms) { (void)c; S.ms_extra += ms; }
static uint64_t h_unix(void *c) { return S.unix_ms + h_now(c); }
static int16_t h_tz(void *c) { (void)c; return S.tz; }
static void h_power(void *c, bool on)
{
	(void)c;
	if (!on && S.power) {
		printf("#ESP FPGA power off at cycle %llu\n", (unsigned long long)S.cyc);
	}
	S.power = on;
	S.configured = false;
}
static void h_reconfig(void *c) { (void)c; }
static bool h_done(void *c) { (void)c; return S.configured; }

static int h_read(void *c, uint32_t page, uint8_t *buf)
{
	uint64_t a = (uint64_t)page * W1_NAND_PAGE;

	(void)c;
	if (!S.power) {
		printf("#ESP NAND read with the FPGA rail off\n");
		S.errors++;
	}
	memset(buf, 0xFF, W1_NAND_PAGE);
	if (a >= S.nand_at && a + W1_NAND_PAGE <= S.nand_at + S.nand_len) {
		memcpy(buf, S.nand + (a - S.nand_at), W1_NAND_PAGE);
	}
	return 0;
}
static bool h_bad(void *c, uint32_t blk) { (void)c; return (int)blk == S.bad; }

static uint32_t sspi_n;
static int h_sspi_begin(void *c) { (void)c; sspi_n = 0; return 0; }
static int h_sspi_write(void *c, const uint8_t *b, uint32_t n) { (void)c; (void)b; sspi_n += n; return 0; }
static int h_sspi_end(void *c, bool ok)
{
	(void)c;
	if (ok) {
		printf("#ESP bitstream %u bytes over SSPI\n", sspi_n);
	}
	S.configured = ok;
	return 0;
}
static void h_release(void *c) { (void)c; }

static void h_uart(void *c, const uint8_t *b, size_t n)
{
	(void)c;
	if (!S.power) {
		printf("#ESP UART write to an unpowered FPGA\n");
		S.errors++;
		return;
	}
	for (size_t i = 0; i < n; i++) {
		if (S.tx_n == sizeof(S.txq)) {
			S.errors++;
			return;
		}
		S.txq[(S.tx_head + S.tx_n++) % sizeof(S.txq)] = b[i];
	}
}

static void h_save(void *c, const struct w1_slot_state *s)
{
	(void)c;
	printf("#ESP NVS active=%u attempts=%u,%u bad=%u,%u\n", s->active, s->attempts[0],
	       s->attempts[1], s->bad[0], s->bad[1]);
}

static uint8_t h_message(void *c, uint8_t type, const uint8_t *p, uint16_t len)
{
	char line[320];
	size_t n = w1_gb_from_link(type, p, len, line, sizeof(line));

	(void)c;
	if (n) {
		printf("#ESP to phone %.*s", (int)n, line);
		if (type != W1_LOG) {
			return W1_ACK_OK;
		}
	}
	if (type == W1_LOG) {
		printf("#ESP LOG %.*s\n", (int)len, (const char *)p);
		return W1_ACK_OK;
	}
	printf("#ESP message %02x (%u bytes)\n", type, len);
	return W1_ACK_UNKNOWN;
}

static void h_state(void *c, enum w1_state s, const char *why)
{
	(void)c;
	printf("#ESP state %s (%s) at cycle %llu, ESP time %u ms\n", w1_esp_state_name(s), why,
	       (unsigned long long)S.cyc, h_now(NULL));
	if (s == W1_RUN) {
		S.run_ms = (int)h_now(NULL);
	}
}

static void h_log(void *c, const char *m)
{
	(void)c;
	printf("#ESP %s\n", m);
	if (strstr(m, "failed")) {
		S.errors++;
	}
}

static const struct w1_esp_hal hal = {
	.now_ms = h_now, .sleep_ms = h_sleep, .unix_ms = h_unix, .tz_offset_min = h_tz,
	.fpga_power = h_power, .fpga_reconfig = h_reconfig, .fpga_done = h_done,
	.nand_read_page = h_read, .nand_block_bad = h_bad, .sspi_begin = h_sspi_begin,
	.sspi_write = h_sspi_write, .sspi_end = h_sspi_end, .bus_release = h_release,
	.uart_write = h_uart, .save_slots = h_save, .message = h_message, .state = h_state,
	.log = h_log,
};

void esp_sim_init(const char *nand, long long nand_at, int bad, long long unix_s, int tz,
		  int swipe, int phone)
{
	FILE *f = nand && *nand ? fopen(nand, "rb") : NULL;

	memset(&S, 0, sizeof(S));
	if (f) {
		fseek(f, 0, SEEK_END);
		S.nand_len = (uint64_t)ftell(f);
		fseek(f, 0, SEEK_SET);
		S.nand = malloc(S.nand_len);
		if (fread(S.nand, 1, S.nand_len, f) != S.nand_len) {
			S.nand_len = 0;
		}
		fclose(f);
	}
	S.nand_at = (uint64_t)nand_at;
	S.bad = bad;
	S.unix_ms = (uint64_t)unix_s * 1000;
	S.tz = (int16_t)tz;
	S.swipe = swipe;
	S.phone = phone;
	w1_gb_init(&S.gb);
	S.run_ms = -1;
	printf("#ESP NAND %llu bytes at %#llx, bad block %d\n", (unsigned long long)S.nand_len,
	       (unsigned long long)S.nand_at, bad);
	w1_esp_init(&S.e, &hal, NULL, 0x00010000);
	/* power on at time 0 (a wake by the user) */
	if (!w1_esp_power_on(&S.e, 3)) {
		printf("#ESP nothing configured\n");
		S.errors++;
	}
}

/* the swipe: samples every 10 ms */
static void touch_script(void)
{
	static int step = -1;
	static uint32_t next;
	uint32_t t = h_now(NULL);
	struct w1_touch_event ev[2];
	int n;

	if (!S.swipe || S.run_ms < 0 || step > 11) {
		return;
	}
	if (step < 0) {
		step = 0;
		next = (uint32_t)S.run_ms + 50;
	}
	if (t < next) {
		return;
	}
	next += 10;
	n = step <= 10 ? w1_touch_sample(&S.touch, true, (uint16_t)(360 - 24 * step), 233, t, ev)
		       : w1_touch_sample(&S.touch, false, 0, 0, t, ev);
	step++;
	for (int i = 0; i < n; i++) {
		uint8_t p[W1_TOUCH_EVENT_LEN];

		w1_touch_payload(&ev[i], p);
		if (ev[i].event != W1_TOUCH_MOVE) {
			printf("#ESP touch event %u at %u,%u\n", ev[i].event, ev[i].x, ev[i].y);
		}
		if (w1_esp_send(&S.e, W1_TOUCH_EVENT, p, sizeof(p)) != 0) {
			printf("#ESP touch event dropped (queue full)\n");
		}
	}
}

/* what Gadgetbridge sends, byte for byte (tests/esp32/test_gb.c has more) */
static const char phone_lines[] =
	"\x10setTime(1794595500);E.setTimeZone(3.0);(s=>s&&(s.timezone=3.0,"
	"require('Storage').write('setting.json',s)))(require('Storage').readJSON('setting.json',1))\n"
	"\x10GB({\"t\":\"notify\",\"id\":4242,\"src\":\"Signal\",\"title\":\"Ay\\u015fe\","
	"\"body\":\"Ak\\u015fam yeme\\u011fi saat 8'de\",\"sender\":\"Ay\\u015fe\",\"reply\":true})\n"
	"\x10GB({\"t\":\"weather\",\"temp\":285,\"hum\":71,\"code\":500,\"txt\":\"light rain\","
	"\"loc\":\"Istanbul\"})\n";

static void from_phone(void *ctx, const struct w1_gb_msg *m)
{
	uint8_t p[260];
	uint16_t len;
	uint8_t type;

	(void)ctx;
	if (m->kind == W1_GB_TIME) {
		S.unix_ms = (uint64_t)m->unix_s * 1000 - h_now(NULL);
		S.tz = m->tz_min;
		printf("#ESP phone time %lld, zone %d min\n", (long long)m->unix_s, m->tz_min);
		w1_esp_time_changed(&S.e);
		return;
	}
	type = w1_gb_to_link(m, &S.music, p, &len);
	if (type) {
		printf("#ESP phone %s -> link %02x (%u bytes)\n", m->t, type, len);
		if (w1_esp_send(&S.e, type, p, len) != 0) {
			printf("#ESP phone message dropped (queue full)\n");
			S.errors++;
		}
	}
}

static void phone_script(void)
{
	static bool done;

	if (!S.phone || done || S.run_ms < 0 || h_now(NULL) < (uint32_t)S.run_ms + 80 ||
	    w1link_space(&S.e.link) < 4) {
		return;
	}
	done = true;
	if (w1_gb_input(&S.gb, (const uint8_t *)phone_lines, sizeof(phone_lines) - 1, from_phone,
			NULL) != 0) {
		printf("#ESP phone line not understood\n");
		S.errors++;
	}
}

void esp_sim_tick(long long cyc)
{
	S.cyc = (uint64_t)cyc;
	w1_esp_poll(&S.e);
	touch_script();
	phone_script();
}

/* frames received, for the log */
static uint8_t rx_frame[600];
static unsigned rx_n;

void esp_sim_rx(char b, long long cyc)
{
	uint8_t c = (uint8_t)b;

	S.cyc = (uint64_t)cyc;
	if (c != 0 && rx_n < sizeof(rx_frame)) {
		rx_frame[rx_n++] = c;
	} else if (c == 0) {
		int n = w1link_cobs_decode(rx_frame, rx_n);

		if (n >= 6 && rx_frame[0] != W1_ACK) {
			printf("#ESP rx %02x", rx_frame[0]);
			if (rx_frame[0] == W1_HELLO) {
				printf(" HELLO stage %u", rx_frame[4]);
				S.hellos++;
			} else if (rx_frame[0] == W1_HEARTBEAT) {
				printf(" HEARTBEAT uptime %u s", w1_get32(rx_frame + 4));
			}
			printf(" at cycle %llu\n", (unsigned long long)cyc);
		}
		rx_n = 0;
	}
	w1_esp_rx(&S.e, &c, 1);
}

int esp_sim_tx(void)
{
	int b;

	if (S.tx_n == 0) {
		return -1;
	}
	b = S.txq[S.tx_head];
	S.tx_head = (S.tx_head + 1) % sizeof(S.txq);
	S.tx_n--;
	return b;
}

int esp_sim_errors(void)
{
	return S.errors + (int)S.e.link.st.rx_bad;
}

int esp_sim_hellos(void)
{
	return S.hellos;
}
