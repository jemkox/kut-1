/*
 * test_esp.c — PC tests for the link engine (common/w1link) and the ESP32's
 * FPGA logic (esp32/w1esp): `make esp_host_test`.
 *
 * The ESP32 side runs against a fake board: an in-memory NAND holding
 * bit_a / fw_a / bit_b / fw_b images, an FPGA whose DONE and SSPI are
 * recorded, and the FPGA's end of the link played by a second w1link.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1link.h"
#include "w1proto.h"
#include "w1_esp.h"
#include "w1_touch.h"
#include "w1_console.h"
#include "w1_assets.h"
#include "w1save.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---------------------------------------------------------------- codec */

static void test_codec(void)
{
	uint8_t p[256], enc[W1LINK_ENC_MAX], *dec;
	size_t n;
	int m;

	CHECK(w1link_crc16(0xFFFF, (const uint8_t *)"123456789", 9) == 0x29B1);
	CHECK(w1_crc32(0, "123456789", 9) == 0xCBF43926);

	/* zeros, a run of 255 non-zero bytes, and the maximum length */
	for (int pat = 0; pat < 3; pat++) {
		for (int i = 0; i < 256; i++) {
			p[i] = pat == 0 ? 0 : pat == 1 ? (uint8_t)(1 + i % 255) : (uint8_t)(i * 7);
		}
		n = w1link_encode(0x22, 9, p, 256, enc);
		CHECK(n <= W1LINK_ENC_MAX);
		CHECK(enc[n - 1] == 0);
		for (size_t i = 0; i + 1 < n; i++) {
			CHECK(enc[i] != 0);
		}
		dec = enc;
		m = w1link_cobs_decode(dec, n - 1);
		CHECK(m == 262);
		CHECK(dec[0] == 0x22 && dec[1] == 9 && dec[2] == 0 && dec[3] == 1);
		CHECK(memcmp(dec + 4, p, 256) == 0);
	}

	/* dates */
	{
		struct w1_date d = w1_date_from_days(20770);

		CHECK(d.year == 2026 && d.month == 11 && d.day == 13 && d.wday == 5);
		d = w1_date_from_days(11016);
		CHECK(d.year == 2000 && d.month == 2 && d.day == 29 && d.wday == 2);
		d = w1_date_from_days(-1);
		CHECK(d.year == 1969 && d.month == 12 && d.day == 31 && d.wday == 3);
		d = w1_date_from_days(0);
		CHECK(d.year == 1970 && d.month == 1 && d.day == 1 && d.wday == 4);
	}
}

/* ---------------------------------------------------- two links, lossy */

struct end {
	struct w1link l;
	struct end *peer;
	uint32_t *now;
	unsigned drop_pct;        /* chance a written frame is lost */
	unsigned flip_pct;        /* chance one byte of it is corrupted */
	uint8_t in[8192];         /* bytes on the line to this end */
	size_t n_in;
	uint8_t got[400];         /* delivered payload byte 0, in order */
	int n_got;
	int done_ok, done_lost;
};

static uint32_t rnd(void)
{
	static uint32_t s = 12345;

	s = s * 1103515245u + 12345u;
	return s >> 8;
}

static void end_write(void *ctx, const uint8_t *b, size_t n)
{
	struct end *e = ctx;
	uint8_t c[W1LINK_ENC_MAX];

	if (rnd() % 100 < e->drop_pct) {
		return;
	}
	memcpy(c, b, n);
	if (rnd() % 100 < e->flip_pct) {
		size_t i = rnd() % (n - 1);

		c[i] = (uint8_t)(c[i] ^ (1 + rnd() % 254));
		if (c[i] == 0) {
			c[i] = 0x55;
		}
	}
	CHECK(e->peer->n_in + n <= sizeof(e->peer->in));
	memcpy(e->peer->in + e->peer->n_in, c, n);
	e->peer->n_in += n;
}

/* the line delivers what was written (not from inside a write: a UART
 * never calls back into its writer) */
static void pump(struct end *e, uint32_t now)
{
	while (e->n_in) {
		uint8_t b[8192];
		size_t n = e->n_in;

		memcpy(b, e->in, n);
		e->n_in = 0;
		w1link_input(&e->l, b, n, now);
	}
}

static uint8_t end_deliver(void *ctx, uint8_t type, const uint8_t *p, uint16_t len)
{
	struct end *e = ctx;

	(void)type;
	if (len && e->n_got < (int)sizeof(e->got)) {
		e->got[e->n_got++] = p[0];
	}
	return W1_ACK_OK;
}

static void end_done(void *ctx, uint8_t type, int status)
{
	struct end *e = ctx;

	(void)type;
	if (status == W1LINK_LOST) {
		e->done_lost++;
	} else {
		e->done_ok++;
	}
}

static const struct w1link_ops end_ops = {end_write, end_deliver, end_done};

static void test_link(unsigned drop, unsigned flip, int frames)
{
	uint32_t now = 0;
	struct end a = {.now = &now, .drop_pct = drop, .flip_pct = flip};
	struct end b = {.now = &now, .drop_pct = drop, .flip_pct = flip};
	int sent_a = 0, sent_b = 0;

	a.peer = &b;
	b.peer = &a;
	w1link_init(&a.l, &end_ops, &a);
	w1link_init(&b.l, &end_ops, &b);

	for (int step = 0; step < 200000 && (sent_a < frames || sent_b < frames ||
					     !w1link_idle(&a.l) || !w1link_idle(&b.l)); step++) {
		uint8_t p[40];

		if (sent_a < frames && w1link_space(&a.l) > 0) {
			memset(p, 0, sizeof(p));
			p[0] = (uint8_t)sent_a;
			CHECK(w1link_send(&a.l, 0x40, p, (uint16_t)(1 + sent_a % 40), now) == 0);
			sent_a++;
		}
		if (sent_b < frames && w1link_space(&b.l) > 0 && step % 3 == 0) {
			p[0] = (uint8_t)sent_b;
			CHECK(w1link_send(&b.l, 0x15, p, 7, now) == 0);
			sent_b++;
		}
		now++;
		pump(&a, now);
		pump(&b, now);
		w1link_poll(&a.l, now);
		w1link_poll(&b.l, now);
	}
	/* what got through, got through once and in order; with no loss
	 * everything got through */
	for (int i = 1; i < b.n_got; i++) {
		CHECK((uint8_t)(b.got[i] - b.got[i - 1]) >= 1);
	}
	CHECK(a.done_ok + a.done_lost == frames && b.done_ok + b.done_lost == frames);
	CHECK(b.n_got >= a.done_ok && a.n_got >= b.done_ok);
	CHECK(b.n_got <= frames && a.n_got <= frames);
	if (drop == 0 && flip == 0) {
		CHECK(b.n_got == frames && a.n_got == frames);
		CHECK(a.l.st.retries == 0 && b.l.st.rx_bad == 0);
	} else {
		/* 3 retries: losing a frame needs four losses in a row */
		CHECK(a.done_lost <= frames / 20);
		CHECK(a.l.st.retries > 0);
	}
	printf("link drop %u%% flip %u%%: A->B %d/%d delivered, B->A %d/%d, retries %u+%u, "
	       "bad %u+%u, dups %u+%u, lost %d+%d\n", drop, flip, b.n_got, frames, a.n_got, frames,
	       a.l.st.retries, b.l.st.retries, a.l.st.rx_bad, b.l.st.rx_bad, a.l.st.rx_dup,
	       b.l.st.rx_dup, a.done_lost, b.done_lost);
}

/* the same seq twice in a row (our ACK was lost): ACKed, not delivered */
static void test_dup(void)
{
	uint32_t now = 0;
	struct end a = {.now = &now}, b = {.now = &now};
	uint8_t enc[W1LINK_ENC_MAX], p[1] = {7};
	size_t n;

	a.peer = &b;
	b.peer = &a;
	w1link_init(&a.l, &end_ops, &a);
	w1link_init(&b.l, &end_ops, &b);
	n = w1link_encode(0x40, 5, p, 1, enc);
	w1link_input(&b.l, enc, n, now);
	w1link_input(&b.l, enc, n, now);
	CHECK(a.n_in > 0);
	CHECK(b.n_got == 1 && b.l.st.rx_dup == 1);
	/* HELLO with seq 0 twice: delivered both times (a restarted sender) */
	n = w1link_encode(W1_HELLO, 0, p, 1, enc);
	w1link_input(&b.l, enc, n, now);
	w1link_input(&b.l, enc, n, now);
	CHECK(b.n_got == 3);
	/* bad CRC: dropped, no ACK */
	n = w1link_encode(0x40, 6, p, 1, enc);
	enc[3] ^= 0x10;
	w1link_input(&b.l, enc, n, now);
	CHECK(b.n_got == 3 && b.l.st.rx_bad == 1);
}

/* ------------------------------------------------------ the ESP32 logic */

/* up to the first blocks of the assets partition (games, csave, bit_apps) */
#define NAND_BYTES (W1_PART_ASSETS + 16 * W1_NAND_BLOCK)

static struct board {
	uint8_t *nand;
	uint8_t bad[NAND_BYTES / W1_NAND_BLOCK];
	uint32_t now;
	bool power, done_after_cfg, configured;
	uint32_t sspi_bytes, sspi_crc;
	int power_ons, reconfigs;
	uint64_t unix_ms;
	struct w1_slot_state saved;
	int saves;
	enum w1_state last_state;
	char why[64];
	/* the FPGA's end of the link */
	struct w1link fpga;
	uint8_t rx_type[2048];
	uint8_t rx_pay[2048][16];
	int n_rx;
	struct w1_esp *esp;
	uint8_t to_fpga[8192], to_esp[8192];
	size_t n_to_fpga, n_to_esp;
	/* the console shell's part, when game is set */
	bool game, down_pending;
	uint8_t con_start[12];
	int con_starts;
	uint8_t save_in[0x20100], save_out[0x20100];
	uint32_t save_in_len, save_out_len, save_out_sent;
	bool save_in_last;
	int programs, erases;
} B;

static uint32_t b_now(void *c) { (void)c; return B.now; }
static void b_sleep(void *c, uint32_t ms) { (void)c; B.now += ms; }
static uint64_t b_unix(void *c) { (void)c; return B.unix_ms ? B.unix_ms + B.now : 0; }
static int16_t b_tz(void *c) { (void)c; return 60; }
static void b_power(void *c, bool on)
{
	(void)c;
	B.power = on;
	B.configured = false;
	B.power_ons += on;
}
static void b_reconfig(void *c) { (void)c; B.reconfigs++; B.sspi_bytes = 0; B.sspi_crc = 0; }
static bool b_done(void *c) { (void)c; return B.power && B.configured && B.done_after_cfg; }
static int b_read(void *c, uint32_t page, uint8_t *buf)
{
	(void)c;
	if ((uint64_t)page * W1_NAND_PAGE >= NAND_BYTES) {
		memset(buf, 0xFF, W1_NAND_PAGE);
		return 0;
	}
	CHECK(B.power);         /* the NAND is on the switched rail */
	memcpy(buf, B.nand + (size_t)page * W1_NAND_PAGE, W1_NAND_PAGE);
	return 0;
}
static bool b_bad(void *c, uint32_t blk)
{
	(void)c;
	return blk < sizeof(B.bad) && B.bad[blk];
}
static int b_program(void *c, uint32_t page, const uint8_t *buf)
{
	uint8_t *d = B.nand + (size_t)page * W1_NAND_PAGE;

	(void)c;
	CHECK(B.power);
	CHECK((uint64_t)page * W1_NAND_PAGE < NAND_BYTES);
	for (uint32_t i = 0; i < W1_NAND_PAGE; i++) {
		d[i] &= buf[i];         /* NAND programming only clears bits */
	}
	B.programs++;
	return 0;
}
static int b_erase(void *c, uint32_t blk)
{
	(void)c;
	CHECK(B.power);
	memset(B.nand + (size_t)blk * W1_NAND_BLOCK, 0xFF, W1_NAND_BLOCK);
	B.erases++;
	return 0;
}
static void b_mark_bad(void *c, uint32_t blk) { (void)c; B.bad[blk] = 1; }
static int b_sspi_begin(void *c) { (void)c; return 0; }
static int b_sspi_write(void *c, const uint8_t *b, uint32_t n)
{
	(void)c;
	B.sspi_bytes += n;
	B.sspi_crc = w1_crc32(B.sspi_crc, b, n);
	return 0;
}
static int b_sspi_end(void *c, bool ok) { (void)c; B.configured = ok; return 0; }
static void b_release(void *c) { (void)c; }
static void b_uart(void *c, const uint8_t *b, size_t n)
{
	(void)c;
	CHECK(B.power);         /* never into an unpowered FPGA (§7.3) */
	CHECK(B.n_to_fpga + n <= sizeof(B.to_fpga));
	memcpy(B.to_fpga + B.n_to_fpga, b, n);
	B.n_to_fpga += n;
}
static void b_save(void *c, const struct w1_slot_state *s) { (void)c; B.saved = *s; B.saves++; }
static void b_state(void *c, enum w1_state s, const char *why)
{
	(void)c;
	B.last_state = s;
	snprintf(B.why, sizeof(B.why), "%s", why);
}
static void b_log(void *c, const char *m) { (void)c; printf("  esp: %s\n", m); }

static const struct w1_esp_hal hal = {
	.now_ms = b_now, .sleep_ms = b_sleep, .unix_ms = b_unix, .tz_offset_min = b_tz,
	.fpga_power = b_power, .fpga_reconfig = b_reconfig, .fpga_done = b_done,
	.nand_read_page = b_read, .nand_block_bad = b_bad, .nand_program_page = b_program,
	.nand_erase_block = b_erase, .nand_mark_bad = b_mark_bad, .sspi_begin = b_sspi_begin,
	.sspi_write = b_sspi_write, .sspi_end = b_sspi_end, .bus_release = b_release,
	.uart_write = b_uart, .save_slots = b_save, .state = b_state, .log = b_log,
};

/* FPGA side */
static void f_write(void *c, const uint8_t *b, size_t n)
{
	(void)c;
	CHECK(B.n_to_esp + n <= sizeof(B.to_esp));
	memcpy(B.to_esp + B.n_to_esp, b, n);
	B.n_to_esp += n;
}

static void line(void)
{
	uint8_t b[8192];
	size_t n;

	while (B.n_to_fpga || B.n_to_esp) {
		n = B.n_to_fpga;
		memcpy(b, B.to_fpga, n);
		B.n_to_fpga = 0;
		if (B.power) {
			w1link_input(&B.fpga, b, n, B.now);
		}
		n = B.n_to_esp;
		memcpy(b, B.to_esp, n);
		B.n_to_esp = 0;
		w1_esp_rx(B.esp, b, n);
	}
}
static uint8_t f_deliver(void *c, uint8_t type, const uint8_t *p, uint16_t len)
{
	(void)c;
	if (B.game) {
		/* the console shell (fw/gbc_shell): the game, its save, the way out */
		if (type == W1_CONSOLE_START && len == 12) {
			memcpy(B.con_start, p, 12);
			B.con_starts++;
		} else if (type == W1_SAVE_CHUNK && len >= 5) {
			uint32_t off = w1_get32(p);

			memcpy(B.save_in + off, p + 5, len - 5u);
			if (off + len - 5u > B.save_in_len) {
				B.save_in_len = off + len - 5u;
			}
			B.save_in_last |= p[4] != 0;
		} else if (type == W1_PWR_DOWN_REQ) {
			B.down_pending = true;
			B.save_out_sent = 0;
		}
	}
	if (B.n_rx < 2048) {
		B.rx_type[B.n_rx] = type;
		memcpy(B.rx_pay[B.n_rx], p, len < 16 ? len : 16);
		B.n_rx++;
	}
	return type == W1_PWR_DOWN_REQ || type == W1_TIME_SYNC || (B.game &&
	       (type == W1_CONSOLE_START || type == W1_SAVE_CHUNK || type == W1_HELLO_RSP))
		       ? W1_ACK_OK : W1_ACK_UNKNOWN;
}
static const struct w1link_ops f_ops = {f_write, f_deliver, NULL};

static int last_rx(uint8_t type)
{
	for (int i = B.n_rx - 1; i >= 0; i--) {
		if (B.rx_type[i] == type) {
			return i;
		}
	}
	return -1;
}

/* an image laid out skip-bad-block in part */
static void put_image(uint32_t part, uint16_t type, uint32_t gen, uint32_t len, uint32_t id,
		      uint8_t fill)
{
	uint8_t img[W1_NAND_PAGE + 300000];
	uint32_t total = W1_NAND_PAGE + len, blk = part / W1_NAND_BLOCK, done = 0;

	memset(img, 0xFF, W1_NAND_PAGE);
	for (uint32_t i = 0; i < len; i++) {
		img[W1_NAND_PAGE + i] = (uint8_t)(fill + i * 13);
	}
	w1_put32(img, W1_IMAGE_MAGIC);
	w1_put16(img + 4, 1);
	w1_put16(img + 6, type);
	w1_put32(img + 8, len);
	w1_put32(img + 12, w1_crc32(0, img + W1_NAND_PAGE, len));
	w1_put32(img + 16, gen);
	w1_put32(img + 20, 0x01000000);
	w1_put32(img + 24, 0);
	w1_put32(img + 28, type == W1_IMG_FIRMWARE ? 0x80000000u : 0);
	w1_put32(img + 32, type == W1_IMG_FIRMWARE ? 0x80000000u : 0);
	w1_put32(img + 36, id);
	memset(img + 40, 0, 20);
	w1_put32(img + 60, w1_crc32(0, img, 60));
	while (done < total) {
		uint32_t n = total - done < W1_NAND_BLOCK ? total - done : W1_NAND_BLOCK;

		if (!B.bad[blk]) {
			memcpy(B.nand + (size_t)blk * W1_NAND_BLOCK, img + done, n);
			done += n;
		}
		blk++;
	}
}

static void fpga_hello(uint8_t stage)
{
	uint8_t p[W1_HELLO_LEN] = {stage};

	w1_put32(p + 5, W1_ID('H', 'O', 'M', 'E'));
	p[9] = W1_PROTO_VERSION;
	w1link_send(&B.fpga, W1_HELLO, p, sizeof(p), B.now);
}

static void run_ms(uint32_t ms, bool heartbeats)
{
	for (uint32_t i = 0; i < ms; i++) {
		B.now++;
		line();
		if (heartbeats && B.now % 1000 == 0 && B.esp->st == W1_RUN) {
			uint8_t p[W1_HEARTBEAT_LEN] = {0};

			w1link_send(&B.fpga, W1_HEARTBEAT, p, sizeof(p), B.now);
		}
		/* the shell's way out: the save in SAVE_CHUNKs, then PWR_DOWN_ACK */
		while (B.game && B.down_pending && B.power) {
			uint8_t ch[5 + 248];
			uint32_t n = B.save_out_len - B.save_out_sent;

			if (n == 0) {
				if (w1link_send(&B.fpga, W1_PWR_DOWN_ACK, NULL, 0, B.now) == 0) {
					B.down_pending = false;
				}
				break;
			}
			n = n > 248 ? 248 : n;
			w1_put32(ch, B.save_out_sent);
			ch[4] = B.save_out_sent + n == B.save_out_len;
			memcpy(ch + 5, B.save_out + B.save_out_sent, n);
			if (w1link_send(&B.fpga, W1_SAVE_CHUNK, ch, (uint16_t)(5 + n), B.now) != 0) {
				break;
			}
			B.save_out_sent += n;
		}
		w1link_poll(&B.fpga, B.now);
		w1_esp_poll(B.esp);
		line();
	}
}

static void board_reset(void)
{
	memset(B.nand, 0xFF, NAND_BYTES);
	B.game = B.down_pending = false;
	B.con_starts = 0;
	B.save_in_len = B.save_out_len = 0;
	B.save_in_last = false;
	memset(B.bad, 0, sizeof(B.bad));
	B.power = false;
	B.done_after_cfg = true;
	B.n_rx = 0;
	B.n_to_fpga = B.n_to_esp = 0;
	B.unix_ms = 1794580025000ull;   /* 2026-11-13 14:27:05 UTC */
	w1link_init(&B.fpga, &f_ops, NULL);
}

static void test_esp(void)
{
	static struct w1_esp e;
	int i;

	B.nand = malloc(NAND_BYTES);
	B.esp = &e;
	board_reset();
	/* slot A generation 7 with block 21 (in bit_a) bad, slot B generation 6 */
	B.bad[W1_PART_BIT_A / W1_NAND_BLOCK + 1] = 1;
	put_image(W1_PART_BIT_A, W1_IMG_HOME, 7, 290000, W1_ID('H', 'O', 'M', 'E'), 1);
	put_image(W1_PART_FW_A, W1_IMG_FIRMWARE, 7, 100000, 0, 2);
	put_image(W1_PART_BIT_B, W1_IMG_HOME, 6, 280000, W1_ID('H', 'O', 'M', 'E'), 3);
	put_image(W1_PART_FW_B, W1_IMG_FIRMWARE, 6, 90000, 0, 4);

	w1_esp_init(&e, &hal, NULL, 0x00010000);
	CHECK(w1_esp_power_on(&e, 1));
	CHECK(e.st == W1_BOOTING && e.slot == W1_SLOT_A);
	CHECK(B.sspi_bytes == 290000);
	CHECK(B.sspi_crc == w1_get32(B.nand + W1_PART_BIT_A + 12));

	/* the boot ROM's HELLO(0): HELLO_RSP names slot A with the time */
	run_ms(3, false);
	fpga_hello(W1_STAGE_ROM);
	run_ms(1, false);
	i = last_rx(W1_HELLO_RSP);
	CHECK(i >= 0 && B.rx_pay[i][0] == W1_SLOT_A);
	CHECK(i >= 0 && B.unix_ms + B.now - w1_get64(&B.rx_pay[i][5]) <= 2);
	/* Zephyr: HELLO(1), HELLO(2) -> RUN, TIME_SYNC, the slot's attempts saved */
	run_ms(300, false);
	fpga_hello(W1_STAGE_KERNEL);
	run_ms(100, false);
	fpga_hello(W1_STAGE_APP);
	run_ms(5, true);
	CHECK(e.st == W1_RUN);
	i = last_rx(W1_TIME_SYNC);
	CHECK(i >= 0 && (int16_t)w1_get16(&B.rx_pay[i][8]) == 60);
	CHECK(B.saves >= 1 && B.saved.active == W1_SLOT_A && B.saved.attempts[0] == 0);
	/* heartbeats keep it running for 20 s; app messages go through */
	run_ms(20000, true);
	CHECK(e.st == W1_RUN && e.heartbeats >= 19);
	{
		uint8_t p[7] = {W1_SWIPE_LEFT, 100, 100};

		CHECK(w1_esp_send(&e, W1_TOUCH_EVENT, p, 7) == 0);
		run_ms(2, true);
		CHECK(last_rx(W1_TOUCH_EVENT) >= 0);
		CHECK(e.link.st.lost == 0);
	}
	/* no heartbeat for 5 s: a hang, power-cycled and counted */
	{
		int ons = B.power_ons;
		uint32_t t0 = B.now;

		while (B.power_ons == ons && B.now - t0 < 6000) {
			run_ms(1, false);
		}
		CHECK(B.power_ons == ons + 1 && e.st == W1_BOOTING);
		CHECK(B.now - t0 <= 5016 && B.saved.attempts[0] == 1);
	}
	/* now the FPGA never says HELLO: two more failures make slot A bad, B
	 * boots, each failure 500 ms after DONE */
	{
		uint32_t t0 = B.now;

		while (e.slot != W1_SLOT_B && B.now - t0 < 3000) {
			run_ms(1, false);
		}
		/* each: the HELLO deadline, then power-up and RECONFIG_N waits */
		uint32_t each = e.t.hello0_ms + e.t.rails_ms + e.t.init_ms;

		CHECK(B.now - t0 > 2 * each - 10 && B.now - t0 < 2 * each + 20);
	}
	CHECK(B.saved.bad[0] == 1);
	CHECK(e.st == W1_BOOTING && e.slot == W1_SLOT_B);
	fpga_hello(W1_STAGE_ROM);
	run_ms(2, false);
	i = last_rx(W1_HELLO_RSP);
	CHECK(i >= 0 && B.rx_pay[i][0] == W1_SLOT_B);
	/* HELLO(0) but no HELLO(2) within 2 s: a failed boot */
	run_ms(2100, false);
	CHECK(B.saved.attempts[1] == 1);
	fpga_hello(W1_STAGE_ROM);
	run_ms(10, false);
	fpga_hello(W1_STAGE_APP);
	run_ms(5, true);
	CHECK(e.st == W1_RUN && e.slot == W1_SLOT_B && B.saved.attempts[1] == 0);

	/* BOOT_SELECT of an image that is not there: status 3 */
	{
		uint8_t p[9] = {0};

		w1_put32(p, W1_ID('G', 'B', 'C', '1'));
		w1link_send(&B.fpga, W1_BOOT_SELECT, p, 9, B.now);
		run_ms(2, true);
		CHECK(e.st == W1_RUN);
	}
	/* shutdown: PWR_DOWN_REQ, the FPGA ACKs it with PWR_DOWN_ACK, power off */
	w1_esp_shutdown(&e, W1_PWR_USER);
	run_ms(2, true);
	i = last_rx(W1_PWR_DOWN_REQ);
	CHECK(i >= 0 && B.rx_pay[i][0] == W1_PWR_USER && w1_get16(&B.rx_pay[i][1]) == 2000);
	CHECK(e.st == W1_SHUTDOWN && B.power);
	w1link_send(&B.fpga, W1_PWR_DOWN_ACK, NULL, 0, B.now);
	run_ms(2, false);
	CHECK(e.st == W1_OFF && !B.power && strcmp(B.why, "PWR_DOWN_ACK") == 0);

	/* both slots broken (bad CRC in B's bitstream, A is marked bad): golden */
	B.nand[W1_PART_BIT_B + W1_NAND_PAGE + 1000] ^= 1;
	put_image(W1_PART_BIT_GOLDEN, W1_IMG_HOME, 1, 50000, W1_ID('H', 'O', 'M', 'E'), 9);
	CHECK(w1_esp_power_on(&e, 3));
	CHECK(e.slot == W1_SLOT_GOLDEN && e.st == W1_BOOTING && B.saved.bad[1] == 1);
	CHECK(B.sspi_bytes == 50000);

	/* slot picking on its own */
	{
		struct w1_slot_state s = {0};
		bool v[2] = {true, true};
		uint32_t g[2] = {3, 4};

		CHECK(w1_slot_pick(&s, v, g) == W1_SLOT_B);
		g[1] = 3;
		s.active = 1;
		CHECK(w1_slot_pick(&s, v, g) == W1_SLOT_B);
		v[1] = false;
		CHECK(w1_slot_pick(&s, v, g) == W1_SLOT_A);
		v[0] = false;
		CHECK(w1_slot_pick(&s, v, g) == W1_SLOT_GOLDEN);
	}
	free(B.nand);
}

/* ------------------------------------------------------- console games */

/* the assets index with two games: Crystal at logical block 1, a second
 * game at logical block 3 */
static void put_assets(void)
{
	uint8_t pg[W1_NAND_PAGE];
	static const struct { uint32_t id, off, len; const char *name; } g[2] = {
		{0x101, 1 * W1_NAND_BLOCK, 300000, "Pokemon Crystal"},
		{0x102, 3 * W1_NAND_BLOCK, 70000, "Tetris DX"},
	};

	memset(pg, 0, sizeof(pg));
	for (int i = 0; i < 2; i++) {
		uint8_t *e = pg + 64 + 64 * i;
		uint32_t lb = 0, pb = W1_PART_ASSETS / W1_NAND_BLOCK;

		w1_put32(e, g[i].id);
		e[4] = W1_ASSET_GB;
		w1_put32(e + 8, W1_ID('G', 'B', 'C', '1'));
		w1_put32(e + 12, g[i].off);
		w1_put32(e + 16, g[i].len);
		strcpy((char *)e + 24, g[i].name);
		/* the game's bytes at its logical block, bad blocks skipped */
		for (;; pb++) {
			if (B.bad[pb]) {
				continue;
			}
			if (lb++ == g[i].off / W1_NAND_BLOCK) {
				break;
			}
		}
		for (uint32_t k = 0; k < g[i].len; k++) {
			B.nand[(size_t)pb * W1_NAND_BLOCK + k] = (uint8_t)(g[i].id + k * 7);
		}
	}
	w1_put32(pg, W1_IMAGE_MAGIC);
	w1_put16(pg + 4, 1);
	w1_put16(pg + 6, W1_IMG_ASSETS);
	w1_put32(pg + 8, 2 * 64);
	w1_put32(pg + 12, w1_crc32(0, pg + 64, 2 * 64));
	w1_put32(pg + 36, W1_ASSETS_ID);
	w1_put32(pg + 60, w1_crc32(0, pg, 60));
	memcpy(B.nand + W1_PART_ASSETS, pg, sizeof(pg));   /* its first block is good */
}

static int t_read(void *c, uint32_t row, uint8_t *d) { return b_read(c, row, d) == 0 ? 0 : -1; }
static bool t_bad(void *c, uint32_t blk) { return b_bad(c, blk); }

static void test_game(void)
{
	static struct w1_esp e;
	static uint8_t sbuf[0x20000 + 64];
	static struct w1save sv;
	static const struct w1save_nand tn = {NULL, t_read, t_bad, b_program, b_erase, b_mark_bad};
	static uint8_t old[0x8000];
	int i;

	B.nand = malloc(NAND_BYTES);
	B.esp = &e;
	board_reset();
	put_image(W1_PART_BIT_A, W1_IMG_HOME, 7, 120000, W1_ID('H', 'O', 'M', 'E'), 1);
	put_image(W1_PART_FW_A, W1_IMG_FIRMWARE, 7, 50000, 0, 2);
	/* the GBC console image in bit_apps slot 2; a bad block before the
	 * second game */
	put_image(W1_PART_BIT_APPS + 2 * W1_PART_SIZE, W1_IMG_CONSOLE, 1, 150000,
		  W1_ID('G', 'B', 'C', '1'), 5);
	B.bad[W1_PART_ASSETS / W1_NAND_BLOCK + 2] = 1;
	put_assets();
	/* Crystal's save from an earlier session: 32 KB in csave */
	for (i = 0; i < (int)sizeof(old); i++) {
		old[i] = (uint8_t)(i * 3 + 1);
	}
	B.power = true;
	CHECK(w1save_mount(&sv, &tn, W1_PART_CSAVE / W1_NAND_BLOCK, W1_CSAVE_BLOCKS) == 0);
	CHECK(w1save_write(&sv, 0x101, old, sizeof(old)) == 0);
	B.power = false;

	w1_esp_init(&e, &hal, NULL, 0x00010000);
	w1_esp_set_save_buffer(&e, sbuf, sizeof(sbuf));

	/* 0. HOME on the ESP32 lists the games with the FPGA off: the rail
	 * comes up for the read and goes down again, the state stays OFF */
	i = B.power_ons;
	CHECK(w1_esp_scan_games(&e) == 2 && strcmp(e.assets[1].name, "Tetris DX") == 0);
	CHECK(e.st == W1_OFF && !B.power && B.power_ons == i + 1 && !B.configured);

	/* 1. from Lite mode (FPGA off): play Crystal, back home afterwards */
	B.game = true;
	CHECK(w1_esp_play(&e, 0x101, true) == 0);
	CHECK(e.st == W1_BOOTING && e.slot == W1_SLOT_CONSOLE);
	CHECK(B.sspi_bytes == 150000);
	CHECK(e.n_assets == 2 && strcmp(e.assets[0].name, "Pokemon Crystal") == 0);
	run_ms(30, false);
	{
		uint8_t p[W1_HELLO_LEN] = {W1_STAGE_APP};

		w1_put32(p + 5, W1_ID('G', 'B', 'C', '1'));
		p[9] = W1_PROTO_VERSION;
		w1link_send(&B.fpga, W1_HELLO, p, sizeof(p), B.now);
	}
	run_ms(300, true);
	CHECK(e.st == W1_RUN && w1_esp_in_game(&e));
	i = last_rx(W1_HELLO_RSP);
	CHECK(i >= 0 && B.rx_pay[i][0] == W1_SLOT_CONSOLE);
	/* CONSOLE_START: the game at the assets partition's logical block 1
	 * (physical block 1: no bad one before it), its length, the save's */
	CHECK(B.con_starts == 1);
	CHECK(w1_get32(B.con_start) == W1_PART_ASSETS + W1_NAND_BLOCK);
	CHECK(w1_get32(B.con_start + 4) == 300000);
	CHECK(w1_get32(B.con_start + 8) == sizeof(old));
	/* the old save went in whole */
	CHECK(B.save_in_len == sizeof(old) && B.save_in_last);
	CHECK(memcmp(B.save_in, old, sizeof(old)) == 0);

	/* 2. the player leaves: the shell sends a new save, the ESP writes it,
	 * powers HOME up again */
	B.save_out_len = sizeof(old);
	for (i = 0; i < (int)sizeof(old); i++) {
		B.save_out[i] = (uint8_t)(i * 5 + 2);
	}
	w1_esp_exit_game(&e);
	i = last_rx(W1_PWR_DOWN_REQ);
	run_ms(500, true);
	i = last_rx(W1_PWR_DOWN_REQ);
	CHECK(i >= 0 && B.rx_pay[i][0] == W1_PWR_EXIT_CONSOLE);
	CHECK(!e.game.active);
	CHECK(e.st == W1_BOOTING && e.slot == W1_SLOT_A);       /* HOME again */
	B.power = true;
	CHECK(w1save_mount(&sv, &tn, W1_PART_CSAVE / W1_NAND_BLOCK, W1_CSAVE_BLOCKS) == 0);
	CHECK(w1save_read(&sv, 0x101, sbuf, sizeof(sbuf)) == (int)sizeof(old));
	CHECK(memcmp(sbuf, B.save_out, sizeof(old)) == 0);
	B.power = e.st != W1_OFF;

	/* 3. HOME runs; its launcher asks for the second game with flags bit 0
	 * (stay off afterwards): BOOT_SELECT {GBC1, 0x102, 1} */
	B.game = false;
	fpga_hello(W1_STAGE_ROM);
	run_ms(5, false);
	fpga_hello(W1_STAGE_APP);
	run_ms(20, true);
	CHECK(e.st == W1_RUN && e.slot == W1_SLOT_A);
	{
		uint8_t p[9];

		w1_put32(p, W1_ID('G', 'B', 'C', '1'));
		w1_put32(p + 4, 0x102);
		p[8] = 1;
		w1link_send(&B.fpga, W1_BOOT_SELECT, p, sizeof(p), B.now);
	}
	run_ms(50, true);                       /* PWR_DOWN_REQ (swap) to HOME */
	i = last_rx(W1_PWR_DOWN_REQ);
	CHECK(i >= 0 && B.rx_pay[i][0] == W1_PWR_SWAP);
	B.game = true;
	B.con_starts = 0;
	B.save_in_len = 0;
	w1link_send(&B.fpga, W1_PWR_DOWN_ACK, NULL, 0, B.now);
	run_ms(50, false);
	CHECK(e.st == W1_BOOTING && e.slot == W1_SLOT_CONSOLE);
	{
		uint8_t p[W1_HELLO_LEN] = {W1_STAGE_APP};

		p[9] = W1_PROTO_VERSION;
		w1link_send(&B.fpga, W1_HELLO, p, sizeof(p), B.now);
	}
	run_ms(100, true);
	/* past the bad physical block 2: logical block 3 is physical block 4 */
	CHECK(B.con_starts == 1 && w1_get32(B.con_start) == W1_PART_ASSETS + 4 * W1_NAND_BLOCK);
	CHECK(w1_get32(B.con_start + 4) == 70000 && w1_get32(B.con_start + 8) == 0);
	CHECK(B.save_in_len == 0);
	/* the shell sends no save (the game has no cartridge RAM): nothing is
	 * written, and the FPGA stays off */
	B.save_out_len = 0;
	i = B.programs;
	w1_esp_exit_game(&e);
	run_ms(300, true);
	CHECK(e.st == W1_OFF && !e.game.active);
	CHECK(B.programs == i);

	/* 4. a game that does not exist: nothing starts */
	CHECK(w1_esp_play(&e, 0x999, false) == 0);
	CHECK(e.st == W1_OFF && !e.game.active && !e.game.pending);

	/* 5. HOME on the ESP32: Crystal from Lite mode and back to it, with
	 * no HOME image booted at either end; its save is written */
	B.game = true;
	B.con_starts = 0;
	B.save_in_len = 0;
	CHECK(w1_esp_play(&e, 0x101, false) == 0);
	CHECK(e.st == W1_BOOTING && e.slot == W1_SLOT_CONSOLE);
	{
		uint8_t p[W1_HELLO_LEN] = {W1_STAGE_APP};

		p[9] = W1_PROTO_VERSION;
		w1link_send(&B.fpga, W1_HELLO, p, sizeof(p), B.now);
	}
	run_ms(300, true);
	CHECK(w1_esp_in_game(&e) && B.con_starts == 1);
	CHECK(B.save_in_len == sizeof(old) && memcmp(B.save_in, B.save_out, sizeof(old)) == 0);
	for (i = 0; i < (int)sizeof(old); i++) {
		B.save_out[i] = (uint8_t)(i * 11 + 3);
	}
	B.save_out_len = sizeof(old);
	w1_esp_exit_game(&e);
	run_ms(500, true);
	CHECK(e.st == W1_OFF && !e.game.active && !B.power);
	B.power = true;
	CHECK(w1save_mount(&sv, &tn, W1_PART_CSAVE / W1_NAND_BLOCK, W1_CSAVE_BLOCKS) == 0);
	CHECK(w1save_read(&sv, 0x101, sbuf, sizeof(sbuf)) == (int)sizeof(old));
	CHECK(memcmp(sbuf, B.save_out, sizeof(old)) == 0);
	B.power = false;
	free(B.nand);
}

static void test_console_touch(void)
{
	struct w1_console_touch c = {0};
	uint16_t b;
	bool ex;

	/* D-pad on the left, A / B on the right, Start / Select under the game */
	CHECK(w1_console_touch(&c, true, 90, 232, 0, &b, &ex) && b == W1_BTN_LEFT);
	CHECK(w1_console_touch(&c, true, 150, 150, 10, &b, &ex) && b == W1_BTN_UP);
	CHECK(!w1_console_touch(&c, true, 150, 152, 20, &b, &ex) && b == W1_BTN_UP);
	CHECK(w1_console_touch(&c, true, 150, 232, 30, &b, &ex) && b == 0);   /* dead zone */
	CHECK(w1_console_touch(&c, true, 330, 150, 40, &b, &ex) && b == W1_BTN_A);
	CHECK(w1_console_touch(&c, true, 330, 320, 50, &b, &ex) && b == W1_BTN_B);
	CHECK(w1_console_touch(&c, true, 300, 400, 60, &b, &ex) && b == W1_BTN_START);
	CHECK(w1_console_touch(&c, true, 160, 400, 70, &b, &ex) && b == W1_BTN_SELECT);
	CHECK(w1_console_touch(&c, false, 0, 0, 80, &b, &ex) && b == 0);
	/* the exit band: held 1.5 s, once */
	CHECK(!w1_console_touch(&c, true, 233, 40, 1000, &b, &ex) && !ex);
	w1_console_touch(&c, true, 233, 42, 2400, &b, &ex);
	CHECK(!ex);
	w1_console_touch(&c, true, 233, 42, 2500, &b, &ex);
	CHECK(ex);
	w1_console_touch(&c, true, 233, 42, 4000, &b, &ex);
	CHECK(!ex);
}

/* --------------------------------------------------------------- touch */

static void test_touch(void)
{
	struct w1_touch t = {0};
	struct w1_touch_event ev[2];
	uint8_t r[15] = {0, 0, 1, 0x01, 0x2C, 0x00, 0xC8};   /* 1 finger at 300, 200 */
	uint8_t f;
	uint16_t x, y;
	int n, moves = 0;

	CHECK(w1_touch_parse(r, &f, &x, &y) && f == 1 && x == 300 && y == 200);

	/* a swipe left: 300 -> 150 in 200 ms */
	n = w1_touch_sample(&t, true, 300, 200, 1000, ev);
	CHECK(n == 1 && ev[0].event == W1_TOUCH_DOWN && ev[0].x == 150 && ev[0].y == 100);
	for (int k = 1; k <= 10; k++) {
		n = w1_touch_sample(&t, true, (uint16_t)(300 - 15 * k), 202, 1000 + 20u * k, ev);
		moves += n == 1 && ev[0].event == W1_TOUCH_MOVE;
	}
	CHECK(moves == 10);
	n = w1_touch_sample(&t, false, 0, 0, 1220, ev);
	CHECK(n == 2 && ev[0].event == W1_TOUCH_UP && ev[1].event == W1_SWIPE_LEFT);

	/* a long press: no swipe after it */
	n = w1_touch_sample(&t, true, 233, 233, 2000, ev);
	n = w1_touch_sample(&t, true, 236, 231, 2500, ev);
	CHECK(n == 0);
	n = w1_touch_sample(&t, true, 236, 231, 2650, ev);
	CHECK(n == 1 && ev[0].event == W1_TOUCH_LONG);
	n = w1_touch_sample(&t, false, 0, 0, 2700, ev);
	CHECK(n == 1 && ev[0].event == W1_TOUCH_UP);

	/* a tap: down and up only */
	n = w1_touch_sample(&t, true, 100, 400, 3000, ev);
	n = w1_touch_sample(&t, false, 0, 0, 3080, ev);
	CHECK(n == 1 && ev[0].event == W1_TOUCH_UP && ev[0].x == 50 && ev[0].y == 200);
	{
		uint8_t p[7];

		w1_touch_payload(&ev[0], p);
		CHECK(p[0] == W1_TOUCH_UP && w1_get32(p + 3) == 3080);
	}
}

int main(void)
{
	test_codec();
	test_dup();
	test_link(0, 0, 300);
	test_link(20, 0, 300);
	test_link(10, 10, 300);
	test_esp();
	test_game();
	test_touch();
	test_console_touch();
	printf("%d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("esp_host_test: TEST PASSED\n");
	}
	return fails != 0;
}
