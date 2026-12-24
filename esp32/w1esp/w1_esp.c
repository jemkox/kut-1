/*
 * w1_esp.c — the ESP32's side of the FPGA: configuration, slots, power
 * states and the link (w1_esp.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_esp.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

const struct w1_esp_timing w1_esp_timing_default = {
	.rails_ms = 5, .init_ms = 60, .done_ms = 200, .hello0_ms = 500,
	.hello2_ms = 2000, .heartbeat_ms = 5000, .grace_ms = 2000,
};

/* ---- images (§9.4) ---- */

uint32_t w1_crc32(uint32_t crc, const void *b, uint32_t n)
{
	static const uint32_t t[16] = {
		0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
		0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
		0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
	};
	const uint8_t *p = b;

	crc = ~crc;
	while (n--) {
		crc ^= *p++;
		crc = crc >> 4 ^ t[crc & 15];
		crc = crc >> 4 ^ t[crc & 15];
	}
	return ~crc;
}

const char *w1_image_parse(const uint8_t raw[64], struct w1_image_hdr *h)
{
	h->magic = w1_get32(raw);
	h->header_version = w1_get16(raw + 4);
	h->image_type = w1_get16(raw + 6);
	h->length = w1_get32(raw + 8);
	h->crc32 = w1_get32(raw + 12);
	h->generation = w1_get32(raw + 16);
	h->version = w1_get32(raw + 20);
	h->flags = w1_get32(raw + 24);
	h->load_addr = w1_get32(raw + 28);
	h->entry = w1_get32(raw + 32);
	h->image_id = w1_get32(raw + 36);
	if (h->magic != W1_IMAGE_MAGIC) {
		return "no image";
	}
	if (h->header_version != 1) {
		return "header version";
	}
	if (w1_crc32(0, raw, 60) != w1_get32(raw + 60)) {
		return "header crc";
	}
	if (h->length == 0 || h->length > W1_PART_SIZE - W1_NAND_BLOCK) {
		return "length";
	}
	return NULL;
}

/* ---- slots (§9.3) ---- */

int w1_slot_pick(const struct w1_slot_state *s, const bool valid[2], const uint32_t gen[2])
{
	bool ok[2] = {valid[0] && !s->bad[0], valid[1] && !s->bad[1]};

	if (ok[0] && ok[1]) {
		if (gen[0] != gen[1]) {
			return gen[1] > gen[0] ? W1_SLOT_B : W1_SLOT_A;
		}
		return s->active == W1_SLOT_B ? W1_SLOT_B : W1_SLOT_A;
	}
	if (ok[0]) {
		return W1_SLOT_A;
	}
	if (ok[1]) {
		return W1_SLOT_B;
	}
	return W1_SLOT_GOLDEN;
}

void w1_slot_failed(struct w1_slot_state *s, int slot)
{
	if (slot != W1_SLOT_A && slot != W1_SLOT_B) {
		return;
	}
	if (++s->attempts[slot] >= W1_MAX_ATTEMPTS) {
		s->bad[slot] = 1;
		s->attempts[slot] = 0;
	}
}

void w1_slot_ok(struct w1_slot_state *s, int slot)
{
	if (slot != W1_SLOT_A && slot != W1_SLOT_B) {
		return;
	}
	s->attempts[slot] = 0;
	s->active = (uint8_t)slot;
}

static void game_end(struct w1_esp *e);

/* ---- helpers ---- */

const char *w1_esp_state_name(enum w1_state s)
{
	static const char *const n[] = {"OFF", "CONFIG", "BOOTING", "RUN", "SHUTDOWN"};

	return s <= W1_SHUTDOWN ? n[s] : "?";
}

static uint32_t now(struct w1_esp *e)
{
	return e->hal->now_ms(e->hal->ctx);
}

static void logf_(struct w1_esp *e, const char *fmt, ...)
{
	char m[96];
	va_list ap;

	if (e->hal->log) {
		va_start(ap, fmt);
		vsnprintf(m, sizeof(m), fmt, ap);
		va_end(ap);
		e->hal->log(e->hal->ctx, m);
	}
}

static void set_state(struct w1_esp *e, enum w1_state s, const char *why)
{
	e->st = s;
	if (e->hal->state) {
		e->hal->state(e->hal->ctx, s, why);
	}
}

static void save(struct w1_esp *e)
{
	if (e->hal->save_slots) {
		e->hal->save_slots(e->hal->ctx, &e->slots);
	}
}

/* the partition's bad blocks, bit n = its block n (16 blocks of 256 KB) */
static uint32_t bad_mask(struct w1_esp *e, uint32_t part)
{
	uint32_t m = 0;

	for (uint32_t b = 0; b < W1_PART_SIZE / W1_NAND_BLOCK; b++) {
		if (e->hal->nand_block_bad(e->hal->ctx, part / W1_NAND_BLOCK + b)) {
			m |= 1u << b;
		}
	}
	return m;
}

/* page n of a skip-bad-block image (§9.2) into e->page */
static int read_part_page(struct w1_esp *e, uint32_t part, uint32_t bad, uint32_t n)
{
	uint32_t want = n / 64, b = 0;

	for (;; b++) {
		if (b == W1_PART_SIZE / W1_NAND_BLOCK) {
			return -1;
		}
		if (bad & (1u << b)) {
			continue;
		}
		if (want-- == 0) {
			break;
		}
	}
	return e->hal->nand_read_page(e->hal->ctx,
				      (part + b * W1_NAND_BLOCK) / W1_NAND_PAGE + n % 64, e->page);
}

static const char *read_hdr(struct w1_esp *e, uint32_t part, struct w1_image_hdr *h)
{
	if (read_part_page(e, part, bad_mask(e, part), 0) != 0) {
		return "nand read";
	}
	return w1_image_parse(e->page, h);
}

/* ---- the assets index and console saves (§9.2, D-8; the ESP owns the NAND) ---- */

/* the physical block of a skip-bad-block partition's logical block n */
static int64_t part_block(struct w1_esp *e, uint32_t first, uint32_t n, uint32_t max)
{
	for (uint32_t b = first; b < first + max; b++) {
		if (e->hal->nand_block_bad(e->hal->ctx, b)) {
			continue;
		}
		if (n-- == 0) {
			return b;
		}
	}
	return -1;
}

#define ASSETS_BLOCKS ((0x20000000u - W1_PART_ASSETS) / W1_NAND_BLOCK) /* 512 MB W25N04KV */

static void scan_assets(struct w1_esp *e)
{
	int64_t b = part_block(e, W1_PART_ASSETS / W1_NAND_BLOCK, 0, ASSETS_BLOCKS);
	int n;

	e->n_assets = 0;
	if (b < 0 || e->hal->nand_read_page(e->hal->ctx, (uint32_t)b * 64, e->page) != 0) {
		return;
	}
	n = w1_assets_parse(e->page, e->assets, W1_ASSETS_MAX, w1_crc32);
	e->n_assets = n > 0 ? n : 0;
}

/* w1save over the HAL */
static int cs_read(void *ctx, uint32_t row, uint8_t *data)
{
	struct w1_esp *e = ctx;

	return e->hal->nand_read_page(e->hal->ctx, row, data) == 0 ? W1SAVE_ECC_OK : -1;
}
static bool cs_bad(void *ctx, uint32_t block)
{
	struct w1_esp *e = ctx;

	return e->hal->nand_block_bad(e->hal->ctx, block);
}
static int cs_program(void *ctx, uint32_t row, const uint8_t *data)
{
	struct w1_esp *e = ctx;

	return e->hal->nand_program_page(e->hal->ctx, row, data);
}
static int cs_erase(void *ctx, uint32_t block)
{
	struct w1_esp *e = ctx;

	return e->hal->nand_erase_block(e->hal->ctx, block);
}
static void cs_mark_bad(void *ctx, uint32_t block)
{
	struct w1_esp *e = ctx;

	if (e->hal->nand_mark_bad) {
		e->hal->nand_mark_bad(e->hal->ctx, block);
	}
}

static int csave_mount(struct w1_esp *e)
{
	static struct w1save_nand nand;

	if (!e->hal->nand_program_page || !e->hal->nand_erase_block) {
		return -1;
	}
	nand = (struct w1save_nand){e, cs_read, cs_bad, cs_program, cs_erase, cs_mark_bad};
	return w1save_mount(&e->csave, &nand, W1_PART_CSAVE / W1_NAND_BLOCK, W1_CSAVE_BLOCKS);
}

/* the asked-for game: its place in the NAND and its save into save_buf;
 * NULL, or why it cannot start */
static const char *game_prepare(struct w1_esp *e, uint32_t *part)
{
	const struct w1_asset *a = w1_assets_find(e->assets, e->n_assets, e->game.asset);
	int64_t b;
	int i, n;

	if (!a) {
		return "no such game";
	}
	if (a->kind != W1_ASSET_GB) {
		return "not a console game";
	}
	for (i = 0; i < 16 && e->console_ids[i] != a->image_id; i++) {
	}
	if (i == 16 || a->image_id == 0) {
		return "no console image for it";
	}
	*part = W1_PART_BIT_APPS + (uint32_t)i * W1_PART_SIZE;
	b = part_block(e, W1_PART_ASSETS / W1_NAND_BLOCK, a->offset / W1_NAND_BLOCK, ASSETS_BLOCKS);
	if (b < 0) {
		return "game past the end of the NAND";
	}
	e->game.nand_off = (uint32_t)b * W1_NAND_BLOCK + a->offset % W1_NAND_BLOCK;
	e->game.len = a->length;
	e->game.save_len = 0;
	if (e->save_buf && csave_mount(e) == 0) {
		n = w1save_read(&e->csave, a->id, e->save_buf, e->save_cap);
		e->game.save_len = n > 0 ? (uint32_t)n : 0;
	}
	logf_(e, "game %s: %u bytes at %08x, save %u bytes", a->name, a->length,
	      e->game.nand_off, e->game.save_len);
	return NULL;
}

/* §8 steps 3-6 for the image in part (the power is on); NULL when DONE is
 * high and the bus has been handed over */
static const char *configure(struct w1_esp *e, uint32_t part, uint16_t type)
{
	const struct w1_esp_hal *hal = e->hal;
	struct w1_image_hdr h;
	uint32_t bad, crc = 0, t0;
	const char *why;

	hal->fpga_reconfig(hal->ctx);
	hal->sleep_ms(hal->ctx, e->t.init_ms);

	bad = bad_mask(e, part);
	if (read_part_page(e, part, bad, 0) != 0) {
		return "nand read";
	}
	why = w1_image_parse(e->page, &h);
	if (why) {
		return why;
	}
	if (h.image_type != type) {
		return "image type";
	}
	if (hal->sspi_begin(hal->ctx) != 0) {
		return "sspi";
	}
	for (uint32_t off = 0; off < h.length; off += W1_NAND_PAGE) {
		uint32_t n = h.length - off < W1_NAND_PAGE ? h.length - off : W1_NAND_PAGE;

		if (read_part_page(e, part, bad, 1 + off / W1_NAND_PAGE) != 0) {
			return "nand read";
		}
		crc = w1_crc32(crc, e->page, n);
		if (hal->sspi_write(hal->ctx, e->page, n) != 0) {
			return "sspi";
		}
	}
	if (crc != h.crc32) {
		hal->sspi_end(hal->ctx, false);
		return "bitstream crc";
	}
	if (hal->sspi_end(hal->ctx, true) != 0) {
		return "sspi";
	}
	for (t0 = now(e); !hal->fpga_done(hal->ctx); hal->sleep_ms(hal->ctx, 1)) {
		if (now(e) - t0 > e->t.done_ms) {
			return "DONE timeout";
		}
	}
	hal->bus_release(hal->ctx);
	return NULL;
}

/* §8 steps 1-2: the NAND is on the switched rail, so this comes before
 * any NAND read */
static void power_up(struct w1_esp *e)
{
	if (e->st == W1_CONFIG) {
		return;
	}
	set_state(e, W1_CONFIG, "power on");
	e->hal->fpga_power(e->hal->ctx, true);
	e->hal->sleep_ms(e->hal->ctx, e->t.rails_ms);
}

static void power_off(struct w1_esp *e, const char *why)
{
	e->hal->fpga_power(e->hal->ctx, false);
	e->stage = 0xFF;
	set_state(e, W1_OFF, why);
}

/* the console images in bit_apps (§13), read while the ESP owns the NAND */
static void scan_consoles(struct w1_esp *e)
{
	scan_assets(e);
	for (int i = 0; i < 16; i++) {
		struct w1_image_hdr h;
		uint32_t part = W1_PART_BIT_APPS + (uint32_t)i * W1_PART_SIZE;

		e->console_ids[i] = (read_hdr(e, part, &h) == NULL && h.image_type == W1_IMG_CONSOLE)
					    ? h.image_id : 0;
	}
}

bool w1_esp_power_on(struct w1_esp *e, uint8_t wake_reason)
{
	static const uint32_t bit[2] = {W1_PART_BIT_A, W1_PART_BIT_B};
	static const uint32_t fw[2] = {W1_PART_FW_A, W1_PART_FW_B};

	if (e->st != W1_OFF) {
		return e->st != W1_SHUTDOWN;
	}
	e->wake_reason = wake_reason;
	power_up(e);
	scan_consoles(e);

	if (e->game.pending) {
		uint32_t part = 0;
		const char *why;

		e->game.pending = false;
		why = game_prepare(e, &part);
		if (!why) {
			why = configure(e, part, W1_IMG_CONSOLE);
		}
		if (!why) {
			e->slot = W1_SLOT_CONSOLE;
			e->game.active = true;
			e->game.started = e->game.exiting = e->game.got_last = false;
			e->game.save_sent = 0;
			goto booting;
		}
		logf_(e, "game: %s", why);
		power_off(e, why);
		if (!e->game.back_home) {
			return false;
		}
	} else if (e->console_part) {
		const char *why = configure(e, e->console_part, W1_IMG_CONSOLE);

		e->console_part = 0;
		if (!why) {
			e->slot = W1_SLOT_CONSOLE;
			goto booting;
		}
		logf_(e, "console image: %s", why);
		power_off(e, why);
	}

	for (int tries = 0; tries < 2 * W1_MAX_ATTEMPTS + 1; tries++) {
		bool valid[2];
		uint32_t gen[2];
		const char *why;

		power_up(e);
		for (int s = 0; s < 2; s++) {
			struct w1_image_hdr hb, hf;

			valid[s] = read_hdr(e, bit[s], &hb) == NULL && hb.image_type == W1_IMG_HOME &&
				   read_hdr(e, fw[s], &hf) == NULL && hf.image_type == W1_IMG_FIRMWARE;
			gen[s] = valid[s] ? hb.generation : 0;
		}
		e->slot = w1_slot_pick(&e->slots, valid, gen);
		why = configure(e, e->slot == W1_SLOT_GOLDEN ? W1_PART_BIT_GOLDEN : bit[e->slot],
				W1_IMG_HOME);
		if (!why) {
			goto booting;
		}
		logf_(e, "configuration failed: %s (slot %d)", why, e->slot);
		power_off(e, why);
		if (e->slot == W1_SLOT_GOLDEN) {
			return false;
		}
		w1_slot_failed(&e->slots, e->slot);
		save(e);
	}
	return false;

booting:
	w1link_init(&e->link, e->link.ops, e);
	e->stage = 0xFF;
	e->t_mark = now(e);
	e->todo = 0;
	set_state(e, W1_BOOTING, e->slot == W1_SLOT_A ? "slot A" : e->slot == W1_SLOT_B ? "slot B"
				 : e->slot == W1_SLOT_GOLDEN ? "golden" : "console");
	return true;
}

/* §8 steps 7-8 or §11's heartbeat failed: power-cycle, count it, retry */
static void boot_failed(struct w1_esp *e, const char *why)
{
	bool lite = e->slot == W1_SLOT_CONSOLE && e->game.active && !e->game.back_home;

	logf_(e, "failed boot: %s (slot %d)", why, e->slot);
	power_off(e, why);
	e->game.active = false;         /* a game that crashed keeps its old save */
	if (lite) {
		return;                 /* started from Lite mode: stay off */
	}
	w1_slot_failed(&e->slots, e->slot);
	save(e);
	w1_esp_power_on(e, e->wake_reason);
}

/* ---- link ---- */

enum { TODO_HELLO_RSP = 1, TODO_TIME = 2, TODO_OFF = 4, TODO_SHUTDOWN = 8, TODO_PROTO = 16,
       TODO_GAME = 32 };

static void link_write(void *ctx, const uint8_t *b, size_t n)
{
	struct w1_esp *e = ctx;

	e->hal->uart_write(e->hal->ctx, b, n);
}

static uint8_t link_deliver(void *ctx, uint8_t type, const uint8_t *p, uint16_t len)
{
	struct w1_esp *e = ctx;

	switch (type) {
	case W1_HELLO:
		if (len < W1_HELLO_LEN) {
			return W1_ACK_UNKNOWN;
		}
		if (p[9] != W1_PROTO_VERSION) {
			e->todo |= TODO_PROTO;
			return W1_ACK_OK;
		}
		e->stage = p[0];
		e->todo |= TODO_HELLO_RSP;
		if (p[0] == W1_STAGE_ROM) {
			if (e->st == W1_RUN) {
				/* the FPGA restarted on its own: boot it again */
				set_state(e, W1_BOOTING, "FPGA restarted");
			}
			e->t_mark = now(e);
		} else if (p[0] == W1_STAGE_APP && e->st != W1_SHUTDOWN) {
			if (e->st == W1_BOOTING) {
				w1_slot_ok(&e->slots, e->slot);
				save(e);
				e->hb_ms = now(e);
				set_state(e, W1_RUN, "HELLO(stage 2)");
			}
			e->todo |= TODO_TIME;
			if (e->slot == W1_SLOT_CONSOLE && e->game.active && !e->game.started) {
				e->todo |= TODO_GAME;
			}
		}
		return W1_ACK_OK;
	case W1_HEARTBEAT:
		e->hb_ms = now(e);
		e->heartbeats++;
		return W1_ACK_OK;
	case W1_PWR_DOWN_ACK:
		if (e->st == W1_SHUTDOWN) {
			e->todo |= TODO_OFF;
		}
		return W1_ACK_OK;
	case W1_SAVE_CHUNK:
		/* the game's save, on its way out (§13.2 step 7). Require strictly
		 * contiguous offsets from 0 so a lost link frame never overwrites the
		 * previous good NAND save with stale bytes mixed into save_buf. */
		if (e->game.active && e->game.exiting && len >= 5 && e->save_buf) {
			uint32_t off = w1_get32(p), n = len - 5u;

			if (off + n > e->save_cap || off > e->game.save_expect) {
				e->game.save_bad = true;
			} else if (off == e->game.save_expect) {
				memcpy(e->save_buf + off, p + 5, n);
				e->game.save_expect = off + n;
				e->game.save_got = e->game.save_expect;
				if (p[4]) {
					e->game.got_last = true;
				}
			}
			/* Duplicate retransmission with off < save_expect is ignored cleanly. */
		}
		return W1_ACK_OK;
	case W1_BOOT_SELECT:
		if (len < 9) {
			return W1_ACK_UNKNOWN;
		}
		if (w1_get32(p + 4) != 0) {
			/* a game: {image_id, asset_id, flags}; flags bit 0: stay off after */
			if (e->game.pending || e->game.active) {
				return W1_ACK_BUSY;
			}
			e->game = (struct w1_esp_game){.asset = w1_get32(p + 4), .pending = true,
						       .back_home = !(p[8] & 1)};
			e->shutdown_reason = W1_PWR_SWAP;
			e->todo |= TODO_SHUTDOWN;
			return W1_ACK_OK;
		}
		for (int i = 0; i < 16; i++) {
			if (e->console_ids[i] && e->console_ids[i] == w1_get32(p)) {
				e->console_part = W1_PART_BIT_APPS + (uint32_t)i * W1_PART_SIZE;
				e->shutdown_reason = W1_PWR_SWAP;
				e->todo |= TODO_SHUTDOWN;
				return W1_ACK_OK;
			}
		}
		return W1_ACK_BAD_IMAGE_ID;
	case W1_SLEEP_REQ:
		e->shutdown_reason = W1_PWR_SLEEP;
		e->todo |= TODO_SHUTDOWN;
		break;          /* and to the firmware, which arms the wake sources */
	case W1_ERROR:
		logf_(e, "FPGA ERROR %d", len >= 2 ? w1_get16(p) : -1);
		return W1_ACK_OK;
	default:
		break;
	}
	return e->hal->message ? e->hal->message(e->hal->ctx, type, p, len) : W1_ACK_UNKNOWN;
}

static const struct w1link_ops link_ops = {
	.write = link_write, .deliver = link_deliver, .done = NULL,
};

static void send_time(struct w1_esp *e)
{
	uint8_t p[W1_TIME_SYNC_LEN];
	uint64_t t = e->hal->unix_ms(e->hal->ctx);

	if (t == 0) {
		return;
	}
	w1_put64(p, t);
	w1_put16(p + 8, (uint16_t)e->hal->tz_offset_min(e->hal->ctx));
	w1link_send(&e->link, W1_TIME_SYNC, p, sizeof(p), now(e));
}

/* what link_deliver left to do once the frame has been ACKed */
static void run_todo(struct w1_esp *e)
{
	uint8_t todo = e->todo;

	e->todo = 0;
	if (todo & TODO_PROTO) {
		uint8_t p[2];

		w1_put16(p, 1);
		w1link_send(&e->link, W1_ERROR, p, 2, now(e));
		boot_failed(e, "protocol version");
		return;
	}
	if (todo & TODO_HELLO_RSP) {
		uint8_t p[W1_HELLO_RSP_LEN];

		p[0] = (uint8_t)e->slot;
		w1_put32(p + 1, e->esp_fw_version);
		w1_put64(p + 5, e->hal->unix_ms(e->hal->ctx));
		p[13] = e->wake_reason;
		p[14] = W1_PROTO_VERSION;
		w1link_send(&e->link, W1_HELLO_RSP, p, sizeof(p), now(e));
	}
	if (todo & TODO_TIME) {
		send_time(e);
	}
	if (todo & TODO_GAME) {
		uint8_t p[12];

		w1_put32(p, e->game.nand_off);
		w1_put32(p + 4, e->game.len);
		w1_put32(p + 8, e->game.save_len);
		if (w1link_send(&e->link, W1_CONSOLE_START, p, sizeof(p), now(e)) == 0) {
			e->game.started = true;
		}
	}
	if (todo & TODO_OFF) {
		power_off(e, "PWR_DOWN_ACK");
	}
	if (todo & TODO_SHUTDOWN) {
		w1_esp_shutdown(e, e->shutdown_reason);
	}
}

void w1_esp_init(struct w1_esp *e, const struct w1_esp_hal *hal,
		 const struct w1_slot_state *saved, uint32_t esp_fw_version)
{
	memset(e, 0, sizeof(*e));
	e->hal = hal;
	e->t = w1_esp_timing_default;
	if (saved) {
		e->slots = *saved;
	}
	e->esp_fw_version = esp_fw_version;
	e->stage = 0xFF;
	e->st = W1_OFF;
	w1link_init(&e->link, &link_ops, e);
}

void w1_esp_rx(struct w1_esp *e, const uint8_t *b, size_t n)
{
	if (e->st == W1_OFF || e->st == W1_CONFIG) {
		return;                 /* UART1 is not up: §8 step 6 */
	}
	w1link_input(&e->link, b, n, now(e));
	run_todo(e);
}

void w1_esp_poll(struct w1_esp *e)
{
	uint32_t t = now(e);

	if (e->st == W1_OFF) {
		/* after a game: its save, then home; a swap: the next image */
		if (e->game.active) {
			game_end(e);
		}
		if (e->st == W1_OFF && (e->console_part || e->game.pending)) {
			w1_esp_power_on(e, W1_PWR_SWAP);
		}
		return;
	}
	if (e->st == W1_CONFIG) {
		return;
	}
	w1link_poll(&e->link, t);
	switch (e->st) {
	case W1_BOOTING:
		if (e->stage == 0xFF && t - e->t_mark > e->t.hello0_ms) {
			boot_failed(e, "no HELLO(stage 0)");
		} else if (e->stage != 0xFF && t - e->t_mark > e->t.hello2_ms) {
			boot_failed(e, "no HELLO(stage 2)");
		}
		break;
	case W1_RUN:
		if (t - e->hb_ms > e->t.heartbeat_ms) {
			boot_failed(e, "heartbeats missed");
		}
		break;
	case W1_SHUTDOWN:
		if (t - e->t_mark > e->t.grace_ms) {
			power_off(e, "grace period over");
		}
		break;
	default:
		break;
	}
	/* the save goes in behind CONSOLE_START, as the link's queue takes it */
	while (e->st == W1_RUN && e->game.active && e->game.started && !e->game.exiting &&
	       e->game.save_sent < e->game.save_len) {
		uint8_t c[5 + 248];
		uint32_t n = e->game.save_len - e->game.save_sent;

		n = n > 248 ? 248 : n;
		w1_put32(c, e->game.save_sent);
		c[4] = e->game.save_sent + n == e->game.save_len;
		memcpy(c + 5, e->save_buf + e->game.save_sent, n);
		if (w1link_send(&e->link, W1_SAVE_CHUNK, c, (uint16_t)(5 + n), t) != 0) {
			break;
		}
		e->game.save_sent += n;
	}
}

/* the FPGA is off after a game: its save to csave, then home or Lite mode */
static void game_end(struct w1_esp *e)
{
	e->game.active = false;
	if (e->game.exiting && e->game.got_last && !e->game.save_bad &&
	    e->game.save_got == e->game.save_expect && e->save_buf) {
		int r;

		power_up(e);
		r = csave_mount(e);
		if (r == 0) {
			r = w1save_write(&e->csave, e->game.asset, e->save_buf, e->game.save_got);
		}
		power_off(e, "save written");
		logf_(e, "game save: %u bytes, %s", e->game.save_got, r == 0 ? "written" : "NOT written");
	} else if (e->game.exiting) {
		logf_(e, "game save: %s, the old one is kept",
		      e->game.save_bad ? "chunk lost/incomplete" : "none came back");
	}
	if (e->game.back_home) {
		w1_esp_power_on(e, W1_PWR_USER);
	}
}

int w1_esp_scan_games(struct w1_esp *e)
{
	if (e->st == W1_OFF) {
		/* the NAND is on the switched rail: up for the read only, the
		 * FPGA left unconfigured and the state OFF throughout */
		e->hal->fpga_power(e->hal->ctx, true);
		e->hal->sleep_ms(e->hal->ctx, e->t.rails_ms);
		scan_consoles(e);
		e->hal->fpga_power(e->hal->ctx, false);
	}
	return e->n_assets;
}

int w1_esp_play(struct w1_esp *e, uint32_t asset_id, bool back_home)
{
	if (e->game.pending || e->game.active || asset_id == 0) {
		return -1;
	}
	e->game = (struct w1_esp_game){.asset = asset_id, .pending = true, .back_home = back_home};
	if (e->st == W1_OFF) {
		w1_esp_power_on(e, W1_PWR_SWAP);
	} else {
		w1_esp_shutdown(e, W1_PWR_SWAP);
	}
	return 0;
}

void w1_esp_exit_game(struct w1_esp *e)
{
	if (!w1_esp_in_game(e) || e->game.exiting) {
		return;
	}
	e->game.exiting = true;
	e->game.save_got = 0;
	e->game.save_expect = 0;
	e->game.save_bad = false;
	e->game.got_last = false;
	w1_esp_shutdown(e, W1_PWR_EXIT_CONSOLE);
}

bool w1_esp_in_game(const struct w1_esp *e)
{
	return e->st == W1_RUN && e->game.active && e->game.started;
}

void w1_esp_set_save_buffer(struct w1_esp *e, uint8_t *buf, uint32_t cap)
{
	e->save_buf = buf;
	e->save_cap = cap;
}

void w1_esp_shutdown(struct w1_esp *e, uint8_t reason)
{
	uint8_t p[W1_PWR_DOWN_REQ_LEN];

	if (e->st == W1_OFF || e->st == W1_SHUTDOWN) {
		return;
	}
	if (e->st != W1_RUN) {
		power_off(e, "shutdown while booting");
		return;
	}
	p[0] = reason;
	w1_put16(p + 1, (uint16_t)e->t.grace_ms);
	w1link_send(&e->link, W1_PWR_DOWN_REQ, p, sizeof(p), now(e));
	e->t_mark = now(e);
	set_state(e, W1_SHUTDOWN, "PWR_DOWN_REQ");
}

int w1_esp_send(struct w1_esp *e, uint8_t type, const void *p, uint16_t len)
{
	if (e->st != W1_RUN) {
		return -1;
	}
	return w1link_send(&e->link, type, p, len, now(e));
}

void w1_esp_time_changed(struct w1_esp *e)
{
	if (e->st == W1_RUN) {
		send_time(e);
	}
}
