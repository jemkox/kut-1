/*
 * main.c — firmware of the GBC console's W1 shell (contract §13.2, §13.3,
 * §13.5; docs/watch1/GBC.md), run by the shell's controller (rtl/gbc/gbc_mcu.sv).
 *
 * The link with the ESP32 (the §10.5 minimum profile, through the same
 * w1link engine as the ESP32 and Zephyr), the game from NAND into PSRAM, the
 * save in and out over SAVE_CHUNK, the panel (init, a black screen, then the
 * game at 2x through DISP_QSPI with three rotating frames), BUTTONS into the
 * core and the MBC3 clock. The core itself is hardware: this code only sets
 * it up and lets it run.
 *
 * Save file (D-8, the GBC console's): the cartridge RAM (MBC2: 512 bytes),
 * then for MBC3 carts with a clock 6 bytes of clock registers {s, m, h, dl,
 * dh, 0} and unix_ms u64 at the time of saving.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include "w1link.h"
#include "w1proto.h"

/* ---------------------------------------------------------------- hardware */
#define REG(a) (*(volatile uint32_t *)(a))
#define U1      0x10001000u
#define U_RBR   REG(U1 + 0x00)
#define U_THR   REG(U1 + 0x00)
#define U_DLL   REG(U1 + 0x00)
#define U_DLM   REG(U1 + 0x04)
#define U_FCR   REG(U1 + 0x08)
#define U_LCR   REG(U1 + 0x0C)
#define U_LSR   REG(U1 + 0x14)
#define GBC     0x10005000u
#define G_CTRL    REG(GBC + 0x00)
#define G_HEADER  REG(GBC + 0x04)
#define G_BUTTONS REG(GBC + 0x08)
#define G_FRAMES  REG(GBC + 0x0C)
#define G_FB_WR   REG(GBC + 0x10)
#define G_MS      REG(GBC + 0x14)
#define G_RTC_IN_LO REG(GBC + 0x18)
#define G_RTC_IN_HI REG(GBC + 0x1C)
#define G_RTC_LOAD  REG(GBC + 0x20)
#define G_SEC       REG(GBC + 0x24)
#define G_RTC_LO    REG(GBC + 0x28)
#define G_RTC_HI    REG(GBC + 0x2C)
#define G_STATUS    REG(GBC + 0x30)
#define NC      0x10003000u
#define N_CTRL   REG(NC + 0x00)
#define N_STATUS REG(NC + 0x04)
#define N_CMD    REG(NC + 0x08)
#define N_ROW    REG(NC + 0x0C)
#define N_SPARE0 REG(NC + 0x100)
#define N_BUF    ((volatile uint32_t *)0x10008000u)
#define FQ      0x10007000u
#define F_CTRL   REG(FQ + 0x00)
#define F_START  REG(FQ + 0x04)
#define F_STATUS REG(FQ + 0x08)
#define F_WIN_X  REG(FQ + 0x0C)
#define F_WIN_Y  REG(FQ + 0x10)
#define F_FB     REG(FQ + 0x18)
#define F_STRIDE REG(FQ + 0x1C)
#define F_OFS    REG(FQ + 0x2C)
#define F_DCLK   REG(FQ + 0x38)
#define F_CMD    REG(FQ + 0x50)
#define F_CMD_P  REG(FQ + 0x54)
#define PS      0x80000000u           /* the PSRAM */
#define ROM_OFS  0x0000000u
#define RAM_OFS  0x0800000u
#define FB_OFS   0x0900000u
#define ZERO_OFS 0x0A00000u           /* a black panel line */
#define PS8(o)  (*(volatile uint8_t *)(PS + (o)))
#define PS32(o) (*(volatile uint32_t *)(PS + (o)))

#define NAND_PAGE  4096u
#define NAND_BLOCK (64u * NAND_PAGE)

/* simulation: CSR 3FFh writes reach the test bench (gbc_mcu tohost) */
static void tohost(uint32_t v) { __asm__ volatile("csrw 0x3ff, %0" :: "r"(v)); }

void *memcpy(void *d, const void *s, size_t n)
{
	uint8_t *dp = d; const uint8_t *sp = s;
	while (n--) *dp++ = *sp++;
	return d;
}
void *memset(void *d, int c, size_t n)
{
	uint8_t *dp = d;
	while (n--) *dp++ = (uint8_t)c;
	return d;
}

static uint32_t now(void) { return G_MS; }

/* ---------------------------------------------------------------- the link */
static struct w1link link;
static void uart_write(void *ctx, const uint8_t *b, size_t n)
{
	(void)ctx;
	while (n--) {
		while (!(U_LSR & 0x20)) { }
		U_THR = *b++;
	}
}

static struct {
	bool hello_rsp, start, start_done, down, save_last;
	uint32_t asset_off, asset_len, save_len, save_got;
	uint64_t unix_ms;             /* at unix_ms_at (ms counter) */
	uint32_t unix_ms_at;
	uint32_t ram_len;
	bool rtc_cart, running;
	uint8_t chunk_done;           /* SAVE_CHUNKs ACKed during upload */
} st;

static uint64_t unix_now(void) { return st.unix_ms + (now() - st.unix_ms_at); }

static uint8_t deliver(void *ctx, uint8_t type, const uint8_t *p, uint16_t len)
{
	(void)ctx;
	switch (type) {
	case W1_HELLO_RSP:
		if (len < W1_HELLO_RSP_LEN || p[14] != W1_PROTO_VERSION) {
			uint8_t e[2] = {1, p[14]};
			w1link_send(&link, W1_ERROR, e, 2, now());
			return W1_ACK_OK;
		}
		st.hello_rsp = true;
		st.unix_ms = w1_get64(p + 5); st.unix_ms_at = now();
		return W1_ACK_OK;
	case W1_TIME_SYNC:
		if (len >= 8) { st.unix_ms = w1_get64(p); st.unix_ms_at = now(); }
		return W1_ACK_OK;
	case W1_CONSOLE_START:
		if (len < 12 || st.start) return W1_ACK_BUSY;
		st.asset_off = w1_get32(p); st.asset_len = w1_get32(p + 4); st.save_len = w1_get32(p + 8);
		st.start = true;
		return W1_ACK_OK;
	case W1_SAVE_CHUNK: {
		/* the save goes into PSRAM as it comes: the cartridge RAM area, its
		 * clock tail right after the RAM (split once the header is known) */
		uint32_t off;
		if (len < 5 || st.running) return W1_ACK_BUSY;
		off = w1_get32(p);
		for (uint16_t i = 5; i < len && off + i - 5 < 0x20000u + 14u; i++)
			PS8(RAM_OFS + off + i - 5) = p[i];
		if (off + len - 5 > st.save_got) st.save_got = off + len - 5;
		if (p[4]) st.save_last = true;
		return W1_ACK_OK;
	}
	case W1_BUTTONS: {
		uint16_t b;
		uint32_t g = 0;
		if (len < 2) return W1_ACK_OK;
		b = w1_get16(p);
		/* contract bits: 0 up, 1 down, 2 left, 3 right, 4 A, 5 B, 10 start,
		 * 11 select; the core: {Start, Select, B, A, Down, Up, Left, Right} */
		if (b & 1u << 3) g |= 1u << 0;
		if (b & 1u << 2) g |= 1u << 1;
		if (b & 1u << 0) g |= 1u << 2;
		if (b & 1u << 1) g |= 1u << 3;
		if (b & 1u << 4) g |= 1u << 4;
		if (b & 1u << 5) g |= 1u << 5;
		if (b & 1u << 11) g |= 1u << 6;
		if (b & 1u << 10) g |= 1u << 7;
		G_BUTTONS = g;
		return W1_ACK_OK;
	}
	case W1_PWR_DOWN_REQ:
		st.down = true;
		return W1_ACK_OK;
	default:
		return W1_ACK_UNKNOWN;
	}
}

static void done(void *ctx, uint8_t type, int status)
{
	(void)ctx; (void)status;
	if (type == W1_SAVE_CHUNK) st.chunk_done++;
	if (type == W1_HELLO && status == W1LINK_LOST) st.hello_rsp = false;
}

static const struct w1link_ops link_ops = {uart_write, deliver, done};

/* everything that has to keep running while the firmware waits */
static void service(void)
{
	static uint32_t last_hb, last_sec;
	uint32_t t = now();

	while (U_LSR & 1) {
		uint8_t c = (uint8_t)U_RBR;
		w1link_input(&link, &c, 1, t);
	}
	w1link_poll(&link, t);
	if (t - last_hb >= 1000) {
		uint8_t hb[W1_HEARTBEAT_LEN];
		last_hb = t;
		w1_put32(hb, t / 1000); hb[4] = 0;
		w1link_send(&link, W1_HEARTBEAT, hb, sizeof hb, t);
	}
	if (st.running && st.rtc_cart && t - last_sec >= 1000) { last_sec += 1000; G_SEC = 1; }
	if (!st.running) last_sec = t;
}

static void wait_ms(uint32_t ms)
{
	uint32_t t0 = now();
	while (now() - t0 < ms) service();
}

/* ---------------------------------------------------------------- the panel */
static void panel_cmd(uint8_t cmd, const uint8_t *p, unsigned n)
{
	uint32_t w = 0;
	for (unsigned i = 0; i < n; i++) w |= (uint32_t)p[i] << (8 * i);
	while (F_STATUS & 1) { }
	F_CMD_P = w;
	F_CMD = cmd | n << 8;
	while (F_STATUS & 1) { }
}

static void panel_init(void)
{
	/* the module maker's QSPI init, as the Zephyr DISP_QSPI driver sends it */
	static const uint8_t seq[][3] = {
		{0xFE, 1, 0x20}, {0x19, 1, 0x10}, {0x1C, 1, 0xA0}, {0xFE, 1, 0x00},
		{0xC4, 1, 0x80}, {0x3A, 1, 0x55}, {0x35, 1, 0x00}, {0x53, 1, 0x20},
		{0x51, 1, 0xFF}, {0x63, 1, 0xFF}, {0x11, 0, 0},
	};
	F_DCLK = 0;                         /* 37.5 MHz from 75 */
	F_OFS = 6;                          /* the module's first visible column */
	F_CTRL = 0;
	for (unsigned i = 0; i < sizeof seq / sizeof seq[0]; i++) panel_cmd(seq[i][0], &seq[i][2], seq[i][1]);
	wait_ms(G_STATUS & 8 ? 2 : 120);    /* after sleep out (a bench need not wait) */
	/* the whole panel black: one line of zeros, read for every line */
	for (unsigned i = 0; i < 466 * 2; i += 4) PS32(ZERO_OFS + i) = 0;
	F_WIN_X = 0 | 465u << 16; F_WIN_Y = 0 | 465u << 16;
	F_FB = ZERO_OFS; F_STRIDE = 0;
	F_CTRL = 1;
	F_START = 1;
	while (!(F_STATUS & 2)) service();
	F_STATUS = 2;
	panel_cmd(0x29, NULL, 0);           /* display on */
}

/* the game at 2x: 320 x 288 at columns 72-391, rows 88-375 (§13.5; the panel
 * takes windows that start on an even pixel, so not the centre's 73 / 89) */
static void panel_game(void)
{
	for (unsigned i = 0; i < 3 * 0x10000u; i += 4) PS32(FB_OFS + i) = 0;
	F_CTRL = 0;
	F_WIN_X = 72 | 391u << 16; F_WIN_Y = 88 | 375u << 16;
	F_FB = FB_OFS; F_STRIDE = 160 * 2;
	F_CTRL = 1 | 2 | 4 | 16;            /* EN, TE_SYNC, CONT, SCALE2 */
	F_START = 1;
}

/* ---------------------------------------------------------------- the game */
static int nand_page(uint32_t row)
{
	N_STATUS = 0xE;                     /* clear DONE, FAIL, TIMEOUT */
	N_ROW = row;
	N_CMD = 1;
	while (!(N_STATUS & 2)) { }
	return (N_STATUS & 0x4) ? -1 : 0;
}

/* copy the asset into PSRAM, skipping bad blocks (§9.2) */
static int load_rom(uint32_t off, uint32_t len)
{
	uint32_t block = off / NAND_BLOCK, done_b = 0;

	N_CTRL = 1 | 1u << 8;               /* BUS_EN, SCK 75 / 4 */
	while (done_b < len) {
		/* the block's bad-block marker: spare byte 0 of its page 0 */
		if (nand_page(block * 64) != 0) return -1;
		if ((N_SPARE0 & 0xFF) != 0xFF) { block++; continue; }
		for (uint32_t pg = 0; pg < 64 && done_b < len; pg++) {
			if (pg && nand_page(block * 64 + pg) != 0) return -1;
			for (uint32_t w = 0; w < NAND_PAGE / 4 && done_b < len; w++, done_b += 4)
				PS32(ROM_OFS + done_b) = N_BUF[w];
			service();
		}
		block++;
	}
	N_CTRL = 0;                         /* the pins back to high-Z */
	return 0;
}

static uint32_t ram_bytes(uint8_t type, uint8_t size)
{
	static const uint32_t n[] = {0, 2048, 8192, 32768, 131072, 65536};
	if (type == 0x05 || type == 0x06) return 512;            /* MBC2 */
	return size < 6 ? n[size] : 0;
}

/* the MBC3 clock moved on by the time since the save */
static void rtc_restore(void)
{
	uint32_t t = RAM_OFS + st.ram_len;
	uint32_t s = PS8(t), m = PS8(t + 1), h = PS8(t + 2), d = PS8(t + 3) | (PS8(t + 4) & 1) << 8;
	uint32_t flags = PS8(t + 4) & 0xC0;
	uint64_t saved = 0, nowms = unix_now();
	uint32_t total, add = 0;

	for (int i = 7; i >= 0; i--) saved = saved << 8 | PS8(t + 6 + i);
	if (!(flags & 0x40) && nowms > saved) add = (uint32_t)((nowms - saved) / 1000);
	total = s + 60 * m + 3600 * h + add;
	d += total / 86400; total %= 86400;
	if (d > 511) { d &= 511; flags |= 0x80; }
	h = total / 3600; total %= 3600; m = total / 60; s = total % 60;
	G_RTC_IN_LO = s | m << 8 | h << 16 | (d & 0xFF) << 24;
	G_RTC_IN_HI = (d >> 8 & 1) | flags;
	G_RTC_LOAD = 1;
}

static void start_game(void)
{
	uint8_t cgb, type, rsz, asz;
	bool mbc1m;

	if (load_rom(st.asset_off, st.asset_len) != 0) {
		uint8_t e[2] = {2, 0};
		w1link_send(&link, W1_ERROR, e, 2, now());
		return;
	}
	cgb = PS8(ROM_OFS + 0x143); type = PS8(ROM_OFS + 0x147);
	rsz = PS8(ROM_OFS + 0x148); asz = PS8(ROM_OFS + 0x149);
	/* an MBC1 multicart: 1 MB, MBC1, a second logo in bank 10h */
	mbc1m = type >= 1 && type <= 3 && st.asset_len == 0x100000;
	for (unsigned i = 0; mbc1m && i < 48; i += 4)
		if (PS32(ROM_OFS + 0x104 + i) != PS32(ROM_OFS + 0x40104 + i)) mbc1m = false;
	st.ram_len = ram_bytes(type, asz);
	st.rtc_cart = type == 0x0F || type == 0x10;
	/* the save, if one is coming (2 s at most) */
	if (st.save_len) {
		uint32_t t0 = now();
		while (!st.save_last && now() - t0 < 2000) service();
	} else {
		for (uint32_t i = 0; i < st.ram_len; i += 4) PS32(RAM_OFS + i) = 0xFFFFFFFFu;
	}
	G_HEADER = type | (uint32_t)rsz << 8 | (uint32_t)asz << 16;
	G_CTRL = (cgb & 0x80 ? 2u : 0u) | (mbc1m ? 4u : 0u);
	panel_game();
	G_CTRL = 1 | (cgb & 0x80 ? 2u : 0u) | (mbc1m ? 4u : 0u);
	if (st.rtc_cart && st.save_len >= st.ram_len + 14) rtc_restore();
	st.running = true;
}

/* PWR_DOWN_REQ: stop the core, send the save, then PWR_DOWN_ACK */
static void power_down(void)
{
	uint32_t total = 0, off = 0;
	uint8_t chunk[5 + 248], want;

	if (st.running && st.rtc_cart) {
		uint32_t lo, hi, t = RAM_OFS + st.ram_len;
		uint64_t u = unix_now();
		do { lo = G_RTC_LO; hi = G_RTC_HI; } while (lo != G_RTC_LO);
		PS8(t) = (uint8_t)lo; PS8(t + 1) = (uint8_t)(lo >> 8); PS8(t + 2) = (uint8_t)(lo >> 16);
		PS8(t + 3) = (uint8_t)(lo >> 24); PS8(t + 4) = (uint8_t)hi; PS8(t + 5) = 0;
		for (int i = 0; i < 8; i++) PS8(t + 6 + i) = (uint8_t)(u >> (8 * i));
	}
	if (st.running) total = st.ram_len + (st.rtc_cart ? 14 : 0);
	G_CTRL = 0;                         /* the core stops; its RAM stays in PSRAM */
	st.running = false;
	st.chunk_done = 0; want = 0;
	while (off < total) {
		uint32_t n = total - off > 248 ? 248 : total - off;
		w1_put32(chunk, off);
		chunk[4] = off + n == total;
		for (uint32_t i = 0; i < n; i++) chunk[5 + i] = PS8(RAM_OFS + off + i);
		while (w1link_send(&link, W1_SAVE_CHUNK, chunk, (uint16_t)(5 + n), now()) != 0) service();
		off += n; want++;
	}
	while (st.chunk_done != want) service();
	/* the display free for the ESP32: no next frame (CONT off, 2x kept so the
	 * frame on its way goes out whole), then the streamer off */
	F_CTRL = 1 | 2 | 16;
	while (F_STATUS & 1) service();
	F_CTRL = 0;
	w1link_send(&link, W1_PWR_DOWN_ACK, NULL, 0, now());
	for (;;) service();                 /* the ESP32 cuts the power */
}

int main(void)
{
	uint32_t last_frames = 0, shown = 0, last_hello;

	U_LCR = 0x80; U_DLL = 5; U_DLM = 0; U_LCR = 0x03;   /* 937 500 baud at 75 MHz, 8N1 */
	U_FCR = 0x07;
	while (!(G_STATUS & 1)) { }                       /* the PSRAM is up */
	w1link_init(&link, &link_ops, NULL);
	panel_init();
	tohost(0x100);                                    /* simulation: the shell is up */
	last_hello = now() - 500;                         /* the first HELLO straight away */

	for (;;) {
		service();
		if (!st.hello_rsp && now() - last_hello >= 500) {
			uint8_t h[W1_HELLO_LEN];
			h[0] = W1_STAGE_APP; w1_put32(h + 1, 0x00010000u);
			w1_put32(h + 5, W1_ID('G', 'B', 'C', '1')); h[9] = W1_PROTO_VERSION;
			w1link_send(&link, W1_HELLO, h, sizeof h, now());
			last_hello = now();
		}
		if (st.start && !st.start_done) {
			st.start_done = true;
			start_game();
		}
		if (st.down) power_down();
		if (st.running) {
			/* a finished frame: show it, and give the writer the third buffer */
			uint32_t f = G_FRAMES;
			if ((f & 0xFFFF) != last_frames) {
				uint32_t d = f >> 16 & 3;
				last_frames = f & 0xFFFF;
				F_FB = FB_OFS + d * 0x10000u;
				G_FB_WR = 3 - d - shown;
				shown = d;
			}
		}
	}
}
