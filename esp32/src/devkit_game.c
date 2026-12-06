/*
 * devkit_game.c — HOME's game list starting a game on the sandbox (contract
 * §15): the Waveshare ESP32-S3-Touch-AMOLED-1.43 wired to the Tang Primer 25K
 * Dock. The watch's flow with the devkit's stand-ins:
 *
 *   NAND           two slots in this chip's flash (written by make
 *                  esp32_devkit_game): an FPGA design and a game each
 *   SSPI           JTAG on the same four balls (w1esp/w1_gowin_jtag.c; the
 *                  module ties SSPI_WPN to its oscillator: BRINGUP.md step 10)
 *   power off      the FPGA's SRAM erased over JTAG
 *   DISP_QSPI      the picture over the UART link (the Waveshare panel is wired
 *                  to this chip only), as 'W1' line packets
 *   csave          a save area in this chip's flash
 *
 * Two kinds of game:
 *   BAL  the Balatro port (~/agent-workspace/balatro-port): its design's
 *        serial loader takes the game packet; 240 x 160 lines in 3-3-2,
 *        drawn 384 x 256. On the picture a swipe is the d-pad, a tap A and a
 *        long press B; START and EXIT above it, PLAY HAND and DISCARD below;
 *        EXIT held 1.5 s leaves.
 *   GB   a Game Boy / Color game on the devkit console (rtl/gbc/gbc_dev.sv,
 *        built with GBC_DEV_UART=esp): this chip does what tools/gbc_dev.py
 *        does on a PC (the ROM and the save into the Dock's SDRAM, the core
 *        started, the lines drawn, the buttons sent). The picture fills the
 *        watch's own 2x window (columns 72-391, rows 88-375) and touch is the
 *        watch's console layout (w1esp/w1_console.c: D-pad left, A and B
 *        right, Select and Start under the game, the band over it held 1.5 s
 *        leaves). The cartridge RAM is read back on leaving and kept here.
 *
 * Wiring (BRINGUP.md step 10): JTAG on IO1 (TCK), IO18 (TMS), IO39 (TDI),
 * IO6 (TDO) to the Dock's J7, its EN to GND; the link on the UATR connector
 * (GPIO43 TX, GPIO44 RX) to the Dock's middle PMOD (L5, K11), 2 Mbaud.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/sys_io.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/multi_heap/shared_multi_heap.h>

#include "devkit_game.h"
#include "hal.h"
#include "lite.h"
#include "w1_console.h"
#include "w1_gowin_jtag.h"

LOG_MODULE_REGISTER(w1_devkit, LOG_LEVEL_INF);

/* the stand-in for the NAND: a slot each, "W1DK", design length, its
 * checksum, game length, kind (little-endian words), a 32-byte title, the
 * design at +4 KB, the game after it at the next 4 KB. A slot written before
 * there were kinds reads 0xFFFFFFFF there: Balatro. */
static const uint32_t slot_at[DEVKIT_SLOTS] = {0x400000, 0x600000};
static const uint32_t slot_len[DEVKIT_SLOTS] = {0x200000, 0x600000};
#define SAVE_AREA   0xF00000            /* the saves, 192 KB a slot */
#define SAVE_SLOT   0x30000
#define DK_MAGIC    0x4B443157u         /* "W1DK" */
#define SV_MAGIC    0x56533157u         /* "W1SV" */
enum { K_BAL = 0, K_GB = 1 };

static const struct device *const flash = DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
static const struct device *const uart = DEVICE_DT_GET(DT_NODELABEL(uart0));
static const struct device *const disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));

struct dk_hdr {
	uint32_t magic, bit_len, bit_sum, pkt_len, kind;
	char title[32];
};
static struct dk_hdr hdrs[DEVKIT_SLOTS], hdr;
static bool slot_valid[DEVKIT_SLOTS], slot_save[DEVKIT_SLOTS];
static uint32_t area;                   /* the running slot's flash address */
static int cur_slot;
static atomic_t running, exit_req, start_slot;

/* ---- JTAG on GPIO registers (the hot loop: about 6 M bits a design) ---- */
static const struct device *const gpio0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
static const struct device *const gpio1 = DEVICE_DT_GET(DT_NODELABEL(gpio1));
#define P_TCK 1
#define P_TMS 18
#define P_TDI 39
#define P_TDO 6
#define GPIO_BASE 0x60004000u
#define OUT_W1TS  (GPIO_BASE + 0x08)
#define OUT_W1TC  (GPIO_BASE + 0x0C)
#define OUT1_W1TS (GPIO_BASE + 0x14)
#define OUT1_W1TC (GPIO_BASE + 0x18)
#define IN0       (GPIO_BASE + 0x3C)
#define M_TCK BIT(P_TCK)
#define M_TMS BIT(P_TMS)
#define M_TDI BIT(P_TDI - 32)           /* in the second bank */
#define M_TDO BIT(P_TDO)

static void pins(bool drive)
{
	gpio_flags_t out = drive ? GPIO_OUTPUT_LOW : GPIO_INPUT;

	gpio_pin_configure(gpio0, P_TCK, out);
	gpio_pin_configure(gpio0, P_TMS, drive ? GPIO_OUTPUT_HIGH : GPIO_INPUT);
	gpio_pin_configure(gpio1, P_TDI - 32, out);
	gpio_pin_configure(gpio0, P_TDO, GPIO_INPUT);
}

/* single bits (instructions, status, TAP moves) at about 250 kHz, like the
 * test app that loaded from an erased FPGA; only the bitstream goes fast */
static int j_bit(void *c, int tms, int tdi)
{
	int tdo;

	ARG_UNUSED(c);
	sys_write32(M_TMS, tms ? OUT_W1TS : OUT_W1TC);
	sys_write32(M_TDI, tdi ? OUT1_W1TS : OUT1_W1TC);
	k_busy_wait(2);
	tdo = (sys_read32(IN0) & M_TDO) != 0;
	sys_write32(M_TCK, OUT_W1TS);
	k_busy_wait(2);
	sys_write32(M_TCK, OUT_W1TC);
	return tdo;
}

static void j_shift(void *c, const uint8_t *b, size_t n)
{
	ARG_UNUSED(c);
	sys_write32(M_TMS, OUT_W1TC);
	while (n--) {
		uint8_t v = *b++;

		for (int i = 7; i >= 0; i--) {
			sys_write32(M_TDI, (v >> i) & 1 ? OUT1_W1TS : OUT1_W1TC);
			sys_write32(M_TCK, OUT_W1TS);
			sys_write32(M_TCK, OUT_W1TC);
		}
	}
}

/* idle clocks, slow: about 250 kHz. In Run-Test/Idle the GW5A runs its
 * RELOAD and reinit on TCK, and at the data's pace (several MHz) it did not
 * come back (every read zero until a TAP reset, and a design loaded after
 * that reset never woke); the slow test app's ~200 kHz clocks worked */
static void j_clocks(void *c, uint32_t n)
{
	ARG_UNUSED(c);
	sys_write32(M_TMS, OUT_W1TC);
	while (n--) {
		sys_write32(M_TCK, OUT_W1TS);
		k_busy_wait(2);
		sys_write32(M_TCK, OUT_W1TC);
		k_busy_wait(2);
	}
}

static void j_sleep(void *c, uint32_t ms)
{
	ARG_UNUSED(c);
	k_msleep(ms);
}

static const struct w1_jtag_ops jops = {NULL, j_bit, j_shift, j_clocks, j_sleep};

/* ---- the picture: the game's lines, scaled into a window ---- */
#define MAX_SW 240
#define MAX_SH 160
#define MAX_OW 384
#define MAX_OH 288
#define MAXRUN 16
static int sw, sh, ow, oh, ox, oy;      /* the game's size, the window on the panel */

/* the buffers, about 400 KB: in the PSRAM (the internal RAM has no room) */
#define RX_CAP 16000
#define SAVE_CAP (0x20000 + 64)
static struct dk_mem {
	uint16_t fb[MAX_SH * MAX_SW];
	uint16_t obuf[2 * MAXRUN * MAX_OW];   /* the panel's SPI goes by CPU, so PSRAM will do */
	uint8_t rx[RX_CAP], io[4096], save[SAVE_CAP];
	uint16_t pal565[256], xmap[MAX_OW], crc_tab[256];
	uint8_t dirty[MAX_OH / 2], pk[4200];
	uint8_t reply[4200];                 /* GB: the last 'A', 'S' or 'D' */
} *m;
static struct ring_buf rxring;
#define fb      m->fb
#define obuf    m->obuf
#define pal565  m->pal565
#define xmap    m->xmap
#define crc_tab m->crc_tab
#define dirty   m->dirty
#define pk      m->pk
static int64_t last_valid_ms;
static bool got_valid, seen_ok, seen_bad;
static uint8_t req_lo = 0xFF, req_hi;
static uint32_t n_frames, n_bad, rx_overflow, rx_bytes;
static uint16_t fps10;
static volatile uint8_t reply_type;
static volatile unsigned reply_len;

static void uart_cb(const struct device *dev, void *ud)
{
	uint8_t tmp[64];

	ARG_UNUSED(ud);
	while (uart_irq_update(dev) && uart_irq_rx_ready(dev)) {
		int n = uart_fifo_read(dev, tmp, sizeof(tmp));

		if (n <= 0) {
			break;
		}
		rx_bytes += n;
		if (ring_buf_put(&rxring, tmp, n) != (uint32_t)n) {
			rx_overflow++;
		}
	}
}

static void tx(const uint8_t *b, size_t n)
{
	while (n--) {
		uart_poll_out(uart, *b++);
	}
}

static void fill(int x, int y, int w, int h, uint16_t c)
{
	x &= ~1;
	y &= ~1;
	w &= ~1;
	h &= ~1;
	if (w <= 0 || h <= 0) {
		return;
	}
	struct display_buffer_descriptor d = {.width = w, .height = 2, .pitch = w, .buf_size = w * 4};

	for (int i = 0; i < 2 * w; i++) {
		obuf[i] = c;
	}
	for (int yy = 0; yy < h; yy += 2) {
		display_write(disp, x, y + yy, &d, obuf);
	}
}

static void geometry(int w, int h, int x, int y, int wo, int ho)
{
	sw = w, sh = h, ox = x, oy = y, ow = wo, oh = ho;
	for (int i = 0; i < ow; i++) {
		xmap[i] = i * sw / ow;
	}
	memset(fb, 0, sizeof(fb));
	memset(dirty, 0, sizeof(dirty));
}

static void mark_dirty(int y)
{
	for (int o = (y * oh + sh - 1) / sh; o <= ((y + 1) * oh - 1) / sh && o < oh; o++) {
		dirty[o >> 1] = 1;
	}
}

static void present(void)
{
	int p = 0;

	while (p < oh / 2) {
		int p0 = p, n = 0;

		if (!dirty[p]) {
			p++;
			continue;
		}
		while (p < oh / 2 && dirty[p] && n < MAXRUN) {
			dirty[p++] = 0;
			n++;
		}
		for (int r = 0; r < 2 * n; r++) {
			const uint16_t *src = &fb[((2 * p0 + r) * sh / oh) * sw];

			for (int x = 0; x < ow; x++) {
				obuf[r * ow + x] = src[xmap[x]];
			}
		}
		struct display_buffer_descriptor d = {
			.width = ow, .height = 2 * n, .pitch = ow, .buf_size = ow * 2 * n * 2,
		};
		display_write(disp, ox, oy + 2 * p0, &d, obuf);
	}
}

static uint16_t crc_add(uint16_t c, const uint8_t *p, unsigned n)
{
	while (n--) {
		c = (uint16_t)((c << 8) ^ crc_tab[((c >> 8) ^ *p++) & 0xFF]);
	}
	return c;
}

/* BAL 'L': y, step, PackBits'ed 3-3-2 pixels */
static void bal_line(const uint8_t *p, unsigned n)
{
	unsigned i = 2, x = 0;
	uint8_t y = p[0];
	uint16_t *row = &fb[y * sw];

	if (n < 3 || y >= sh || p[1] != 1) {
		return;
	}
	while (i < n && x < (unsigned)sw) {
		int8_t h = (int8_t)p[i++];

		if (h >= 0) {
			for (int k = 0; k <= h && i < n && x < (unsigned)sw; k++) {
				row[x++] = pal565[p[i++]];
			}
		} else if (i < n) {
			int r = (uint8_t)h - 126;
			uint16_t c = pal565[p[i++]];

			while (r-- > 0 && x < (unsigned)sw) {
				row[x++] = c;
			}
		}
	}
	mark_dirty(y);
}

/* GB 'L': y, then 16-bit pixels {B, G, R} 5 bits each; bit 15 set: a count
 * byte follows and the pixel repeats count + 1 times */
static void gb_line(const uint8_t *p, unsigned n)
{
	unsigned i = 1, x = 0;
	uint8_t y = p[0];
	uint16_t *row = &fb[y * sw];

	if (n < 3 || y >= sh) {
		return;
	}
	while (i + 1 < n && x < (unsigned)sw) {
		uint16_t v = p[i] | p[i + 1] << 8;
		unsigned r = 1;

		i += 2;
		if (v & 0x8000) {
			r = (i < n ? p[i++] : 0) + 1u;
		}
		uint16_t c = (uint16_t)((v & 31) << 11 | ((v >> 5 & 31) << 1 | (v >> 9 & 1)) << 5 | (v >> 10 & 31));

		while (r-- && x < (unsigned)sw) {
			row[x++] = c;
		}
	}
	mark_dirty(y);
}

static void text_byte(uint8_t c)
{
	static char line[64];
	static unsigned n;

	if (c == '\n' || n == sizeof(line) - 1) {
		line[n] = 0;
		seen_ok |= strstr(line, "OK") != NULL;
		seen_bad |= strstr(line, "BAD") != NULL;
		n = 0;
	} else if (c >= 32 && c < 127) {
		line[n++] = c;
	}
}

static void packet_done(uint8_t type, unsigned len)
{
	last_valid_ms = k_uptime_get();
	if (type == 'L') {
		got_valid = true;
		if (hdr.kind == K_GB) {
			gb_line(pk, len);
		} else {
			bal_line(pk, len);
		}
	} else if (type == 'F') {
		got_valid = true;
		n_frames++;
		if (hdr.kind != K_GB && len >= 4) {
			fps10 = pk[2] | (pk[3] << 8);
		}
	} else if (type == 'A' || type == 'S' || type == 'D') {
		memcpy(m->reply, pk, len);
		reply_len = len;
		reply_type = type;
	}
}

static void rx_byte(uint8_t b)
{
	static int st;
	static uint8_t type;
	static unsigned len, got;
	static uint16_t crc_rx;

	switch (st) {
	case 0:
		if (b == 'W') {
			st = 1;
		} else {
			text_byte(b);
		}
		break;
	case 1:
		st = b == '1' ? 2 : (b == 'W' ? 1 : 0);
		break;
	case 2:
		type = b;
		st = 3;
		break;
	case 3:
		len = b;
		st = 4;
		break;
	case 4:
		len |= (unsigned)b << 8;
		got = 0;
		st = len > sizeof(pk) ? 0 : (len ? 5 : 6);
		break;
	case 5:
		pk[got++] = b;
		st = got == len ? 6 : 5;
		break;
	case 6:
		crc_rx = b;
		st = 7;
		break;
	default: {
		uint8_t h[3] = {type, (uint8_t)len, (uint8_t)(len >> 8)};

		crc_rx |= (uint16_t)b << 8;
		if (crc_add(crc_add(0xFFFF, h, 3), pk, len) == crc_rx) {
			packet_done(type, len);
		} else {
			n_bad++;
			if (type == 'L' && len >= 1 && pk[0] < sh) {   /* ask for that line again */
				req_lo = MIN(req_lo, pk[0]);
				req_hi = MAX(req_hi, pk[0]);
			}
		}
		st = 0;
		break;
	}
	}
}

/* GB: the devkit console's packets carry no length (gbc_dev.sv, and
 * tools/gbc_dev.py's Decoder): 'A' 2 bytes, 'S' 9, 'F' 2, 'D' as many as were
 * asked for, 'L' y and pixel runs until the line's 160 pixels are in; then
 * the CRC of the type and the payload */
static unsigned gb_d_len;               /* the 'D' asked for */

static void gb_rx_byte(uint8_t b)
{
	enum { SEEK, W, TYPE, FIXED, L_Y, L_LO, L_HI, L_COUNT, CRC_LO, CRC_HI };
	static int st;
	static uint8_t type;
	static unsigned need, got, x;
	static uint16_t crc_rx, v;

	if (got >= sizeof(pk) && st >= FIXED && st <= L_COUNT) {
		st = SEEK;                      /* too long for a packet: look for the next */
		n_bad++;
	}
	switch (st) {
	case SEEK:
		st = b == 'W' ? W : SEEK;
		break;
	case W:
		st = b == '1' ? TYPE : (b == 'W' ? W : SEEK);
		break;
	case TYPE:
		type = b;
		got = 0;
		x = 0;
		need = b == 'A' ? 2 : b == 'S' ? 9 : b == 'F' ? 2 : b == 'D' ? gb_d_len : 0;
		st = b == 'L' ? L_Y : need ? FIXED : SEEK;
		if (st == SEEK) {
			n_bad++;
		}
		break;
	case FIXED:
		pk[got++] = b;
		st = got == need ? CRC_LO : FIXED;
		break;
	case L_Y:
		pk[got++] = b;
		st = L_LO;
		break;
	case L_LO:
		pk[got++] = b;
		v = b;
		st = L_HI;
		break;
	case L_HI:
		pk[got++] = b;
		v |= (uint16_t)b << 8;
		if (v & 0x8000) {
			st = L_COUNT;
		} else {
			x += 1;
			st = x >= 160 ? CRC_LO : L_LO;
		}
		break;
	case L_COUNT:
		pk[got++] = b;
		x += b + 1u;
		st = x >= 160 ? CRC_LO : L_LO;
		break;
	case CRC_LO:
		crc_rx = b;
		st = CRC_HI;
		break;
	default: {
		uint8_t t = type;

		crc_rx |= (uint16_t)b << 8;
		if (crc_add(crc_add(0xFFFF, &t, 1), pk, got) == crc_rx && (type != 'L' || x == 160)) {
			if (type == 'D') {
				gb_d_len = 0;
			}
			packet_done(type, got);
		} else {
			n_bad++;
			if (type == 'L' && got >= 1 && pk[0] < sh) {   /* ask for that line again */
				req_lo = MIN(req_lo, pk[0]);
				req_hi = MAX(req_hi, pk[0]);
			}
		}
		st = SEEK;
		break;
	}
	}
}

static void pump_rx(void)
{
	uint8_t tmp[256];
	uint32_t n;

	while ((n = ring_buf_get(&rxring, tmp, sizeof(tmp))) > 0) {
		for (uint32_t i = 0; i < n; i++) {
			if (hdr.kind == K_GB) {
				gb_rx_byte(tmp[i]);
			} else {
				rx_byte(tmp[i]);
			}
		}
	}
}

/* ---- drawing: the deck's HUD colours ---- */
#define ICE     0x2E9F                  /* #29D3FF, the deck's ice blue */
#define VOID    0x0021                  /* #03070F */
#define GLASS   0x08A5                  /* subtle dark blue card fill */
#define STEEL   0x19CB                  /* #1C3A5E */
#define SLATE   0x8D7A                  /* #8EAED3 */
#define WHITE   0xEFBF                  /* #E8F4FF, ice white */
#define CRIMSON 0xFACA                  /* #FF5A4F, error red */

/* 5 x 7 uppercase ASCII + digits + punctuation, a column a byte, bit 0 at top */
static const uint8_t *glyph(char c)
{
	static const struct {
		char c;
		uint8_t g[5];
	} f[] = {
		{'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}}, {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}},
		{'2', {0x42, 0x61, 0x51, 0x49, 0x46}}, {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}},
		{'4', {0x18, 0x14, 0x12, 0x7F, 0x10}}, {'5', {0x27, 0x45, 0x45, 0x45, 0x39}},
		{'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}}, {'7', {0x01, 0x71, 0x09, 0x05, 0x03}},
		{'8', {0x36, 0x49, 0x49, 0x49, 0x36}}, {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}},
		{'A', {0x7E, 0x11, 0x11, 0x11, 0x7E}}, {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
		{'C', {0x3E, 0x41, 0x41, 0x41, 0x22}}, {'D', {0x7F, 0x41, 0x41, 0x22, 0x1C}},
		{'E', {0x7F, 0x49, 0x49, 0x49, 0x41}}, {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}},
		{'G', {0x3E, 0x41, 0x49, 0x49, 0x7A}}, {'H', {0x7F, 0x08, 0x08, 0x08, 0x7F}},
		{'I', {0x00, 0x41, 0x7F, 0x41, 0x00}}, {'J', {0x20, 0x40, 0x41, 0x3F, 0x01}},
		{'K', {0x7F, 0x08, 0x14, 0x22, 0x41}}, {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
		{'M', {0x7F, 0x02, 0x0C, 0x02, 0x7F}}, {'N', {0x7F, 0x04, 0x08, 0x10, 0x7F}},
		{'O', {0x3E, 0x41, 0x41, 0x41, 0x3E}}, {'P', {0x7F, 0x09, 0x09, 0x09, 0x06}},
		{'Q', {0x3E, 0x41, 0x51, 0x21, 0x5E}}, {'R', {0x7F, 0x09, 0x19, 0x29, 0x46}},
		{'S', {0x46, 0x49, 0x49, 0x49, 0x31}}, {'T', {0x01, 0x01, 0x7F, 0x01, 0x01}},
		{'U', {0x3F, 0x40, 0x40, 0x40, 0x3F}}, {'V', {0x1F, 0x20, 0x40, 0x20, 0x1F}},
		{'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}}, {'X', {0x63, 0x14, 0x08, 0x14, 0x63}},
		{'Y', {0x07, 0x08, 0x70, 0x08, 0x07}}, {'Z', {0x61, 0x51, 0x49, 0x45, 0x43}},
		{'-', {0x08, 0x08, 0x08, 0x08, 0x08}}, {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
		{':', {0x00, 0x36, 0x36, 0x00, 0x00}}, {'/', {0x20, 0x10, 0x08, 0x04, 0x02}},
		{'!', {0x00, 0x00, 0x5F, 0x00, 0x00}}, {'+', {0x08, 0x08, 0x3E, 0x08, 0x08}},
		{'<', {0x08, 0x14, 0x22, 0x41, 0x00}}, {'>', {0x00, 0x41, 0x22, 0x14, 0x08}},
		{'^', {0x04, 0x02, 0x01, 0x02, 0x04}}, {'%', {0x23, 0x13, 0x08, 0x64, 0x62}},
	};

	if (c >= 'a' && c <= 'z') {
		c = (char)(c - 'a' + 'A');
	}
	for (size_t i = 0; i < ARRAY_SIZE(f); i++) {
		if (f[i].c == c) {
			return f[i].g;
		}
	}
	return NULL;
}

static void draw_text_bg(const char *t, int cx, int y, uint16_t color, uint16_t bg)
{
	int len = (int)strlen(t);

	if (len <= 0) {
		return;
	}
	if (len > 26) {
		len = 26;
	}
	int w = (len * 12) & ~1, h = 14;

	y &= ~1;
	for (int yy = 0; yy < h; yy++) {
		for (int x = 0; x < w; x++) {
			const uint8_t *g = x % 12 < 10 ? glyph(t[x / 12]) : NULL;

			obuf[yy * w + x] = g && (g[(x % 12) / 2] >> (yy / 2)) & 1 ? color : bg;
		}
	}
	struct display_buffer_descriptor d = {.width = w, .height = h, .pitch = w, .buf_size = w * h * 2};

	display_write(disp, (cx - w / 2) & ~1, y, &d, obuf);
}

static void draw_text(const char *t, int cx, int y, uint16_t color)
{
	draw_text_bg(t, cx, y, color, VOID);
}

static void vline(int x, int y, int h, uint16_t c)
{
	x &= ~1;
	y &= ~1;
	h &= ~1;
	if (h <= 0) {
		return;
	}
	struct display_buffer_descriptor d = {.width = 2, .height = h, .pitch = 2, .buf_size = 4 * h};

	for (int i = 0; i < 2 * h; i++) {
		obuf[i] = c;
	}
	display_write(disp, x, y, &d, obuf);
}

/* cut-corner W1 HUD button at (bx, by, w, h) with optional fill progress bar */
static void draw_cut_btn(int bx, int by, int w, int h, const char *lbl, uint16_t border,
			 bool pressed, int fill_w)
{
	int len = (int)strlen(lbl);
	int tx0 = (w - (len * 12 - 2)) / 2, ty0 = (h - 14) / 2;

	bx &= ~1;
	by &= ~1;
	w &= ~1;
	h &= ~1;
	if (w * h > (int)ARRAY_SIZE(obuf)) {
		return;
	}
	for (int y = 0; y < h; y++) {
		for (int x = 0; x < w; x++) {
			int cut = 6;
			bool out = (x >= w - cut + y && y < cut) || (x < cut - (h - 1 - y) && y >= h - cut);
			bool edge = y == 0 || y == h - 1 || x == 0 || x == w - 1 || x == w - cut + y ||
				    x == cut - (h - 1 - y);
			bool lit = pressed || x < fill_w;
			uint16_t c = out ? VOID : edge ? border : lit ? ICE : GLASS;
			int gx = x - tx0, gy = y - ty0;

			if (!out && !edge && gx >= 0 && gy >= 0 && gy < 14 && gx < len * 12 && gx % 12 < 10) {
				const uint8_t *g = glyph(lbl[gx / 12]);

				if (g && (g[(gx % 12) / 2] >> (gy / 2)) & 1) {
					c = lit ? 0x0000 : WHITE;
				}
			}
			obuf[y * w + x] = c;
		}
	}
	struct display_buffer_descriptor d = {.width = w, .height = h, .pitch = w, .buf_size = w * h * 2};

	display_write(disp, bx, by, &d, obuf);
}

/* framed status / progress card centered on the 466x466 round panel */
static void draw_load_card(const char *title, const char *stage, int pct)
{
	int x0 = 92, y0 = 176, cw = 282, ch = 114;

	fill(x0, y0, cw, ch, GLASS);
	fill(x0, y0, cw, 2, STEEL), fill(x0, y0 + ch - 2, cw, 2, STEEL);
	vline(x0, y0, ch, STEEL), vline(x0 + cw - 2, y0, ch, STEEL);
	/* ice corner brackets */
	fill(x0, y0, 18, 2, ICE), vline(x0, y0, 18, ICE);
	fill(x0 + cw - 18, y0, 18, 2, ICE), vline(x0 + cw - 2, y0, 18, ICE);
	fill(x0, y0 + ch - 2, 18, 2, ICE), vline(x0, y0 + ch - 18, 18, ICE);
	fill(x0 + cw - 18, y0 + ch - 2, 18, 2, ICE), vline(x0 + cw - 2, y0 + ch - 18, 18, ICE);

	draw_text_bg(title, 233, 198, WHITE, GLASS);
	draw_text_bg(stage, 233, 226, ICE, GLASS);
	/* framed 220 px bar */
	fill(122, 254, 222, 10, STEEL);
	fill(124, 256, 218, 6, VOID);
	int pw = (CLAMP(pct, 0, 100) * 218 / 100) & ~1;

	if (pw > 0) {
		fill(124, 256, pw, 6, ICE);
	}
}

static void draw_load_pct(const char *stage, int pct)
{
	if (stage) {
		fill(104, 224, 258, 18, GLASS);
		draw_text_bg(stage, 233, 226, ICE, GLASS);
	}
	int pw = (CLAMP(pct, 0, 100) * 218 / 100) & ~1;

	fill(124, 256, 218, 6, VOID);
	if (pw > 0) {
		fill(124, 256, pw, 6, ICE);
	}
}

static void draw_error_card(const char *line1, const char *line2)
{
	int x0 = 84, y0 = 186, cw = 298, ch = 94;

	fill(0, 0, 466, 466, VOID);
	fill(x0, y0, cw, ch, 0x2801);
	fill(x0, y0, cw, 2, CRIMSON), fill(x0, y0 + ch - 2, cw, 2, CRIMSON);
	vline(x0, y0, ch, CRIMSON), vline(x0 + cw - 2, y0, ch, CRIMSON);
	draw_text_bg(line1, 233, 208, WHITE, 0x2801);
	draw_text_bg(line2, 233, 240, CRIMSON, 0x2801);
	k_msleep(2200);
}

/* around the picture: a steel frame 4 px out, ice brackets on its corners */
static void draw_frame(void)
{
	int x0 = ox - 6, y0 = oy - 6, x1 = ox + ow + 4, y1 = oy + oh + 4, b = 18;

	fill(x0, y0, x1 - x0 + 2, 2, STEEL), fill(x0, y1, x1 - x0 + 2, 2, STEEL);
	vline(x0, y0, y1 - y0, STEEL), vline(x1, y0, y1 - y0, STEEL);
	fill(x0, y0, b, 2, ICE), vline(x0, y0, b, ICE);
	fill(x1 - b + 2, y0, b, 2, ICE), vline(x1, y0, b, ICE);
	fill(x0, y1, b, 2, ICE), vline(x0, y1 - b + 2, b, ICE);
	fill(x1 - b + 2, y1, b, 2, ICE), vline(x1, y1 - b + 2, b, ICE);
}

static volatile bool t_down;
static volatile int t_x, t_y;

void devkit_game_touch(bool down, int x, int y)
{
	t_x = x;
	t_y = y;
	t_down = down;
}

/* ---- BAL: gestures on the picture, four buttons around it ----
 * Keys are the port's PC codes (rv/port_rv_bal.c). */
#define K_L     0x61
#define K_R     0x73
#define K_UP    0xAD
#define K_DOWN  0xAF
#define K_LEFT  0xAC
#define K_RIGHT 0xAE
#define K_A     0x78
#define K_B     0x7A
#define K_START 13
#define EXIT_HOLD   1500
#define LONG_PRESS  500
#define SWIPE_MIN   50

enum { B_START, B_EXIT, B_PLAY, B_DISCARD, N_BTN };
static const struct {
	int16_t x, y, w, h;
	const char *label;
	uint8_t key;
} btn[N_BTN] = {
	{112, 56, 116, 34, "START", K_START},
	{238, 56, 116, 34, "EXIT", 0},
	{112, 376, 116, 34, "PLAY HAND", K_L},
	{238, 376, 116, 34, "DISCARD", K_R},
};

static void key(uint8_t code, bool down)
{
	uint8_t msg[3] = {'k', code, down};

	tx(msg, 3);
}

static void draw_button(int i, bool pressed, int fill_w)
{
	draw_cut_btn(btn[i].x, btn[i].y, btn[i].w, btn[i].h, btn[i].label,
		     i == B_EXIT && fill_w > 0 ? CRIMSON : ICE, pressed, fill_w);
}

static int button_at(int x, int y)
{
	for (int i = 0; i < N_BTN; i++) {
		if (x >= btn[i].x - 6 && x < btn[i].x + btn[i].w + 6 && y >= btn[i].y - 10 &&
		    y < btn[i].y + btn[i].h + 10) {
			return i;
		}
	}
	return -1;
}

static struct {
	bool down, long_sent;
	int64_t t0, up_since;
	int x0, y0, x, y, b, fill;
	uint8_t pend;                   /* a key to let go of at pend_at */
	int64_t pend_at;
} tc;

static void tap_key(uint8_t k, int64_t now)
{
	if (tc.pend) {
		key(tc.pend, false);
	}
	key(k, true);
	tc.pend = k;
	tc.pend_at = now + 80;
}

static void bal_touch(void)
{
	int64_t now = k_uptime_get();
	bool down = t_down;

	if (tc.pend && now >= tc.pend_at) {
		key(tc.pend, false);
		tc.pend = 0;
	}
	if (down) {
		tc.up_since = 0;
		if (!tc.down) {                         /* a new touch */
			tc.down = true;
			tc.long_sent = false;
			tc.t0 = now;
			tc.x0 = tc.x = t_x;
			tc.y0 = tc.y = t_y;
			tc.b = button_at(t_x, t_y);
			tc.fill = 0;
			if (tc.b >= 0 && btn[tc.b].key) {
				key(btn[tc.b].key, true);
				draw_button(tc.b, true, 0);
			}
			return;
		}
		tc.x = t_x;
		tc.y = t_y;
		if (tc.b == B_EXIT) {
			if (button_at(tc.x, tc.y) != B_EXIT) {
				if (tc.fill != 0) {
					tc.fill = 0;
					draw_button(B_EXIT, false, 0);
				}
				tc.t0 = now;
			} else {
				int64_t held = now - tc.t0;
				int f = (int)(btn[B_EXIT].w * MIN(held, EXIT_HOLD) / EXIT_HOLD) & ~3;

				if (f != tc.fill) {             /* redrawn as it fills, 4 px at a time */
					tc.fill = f;
					draw_button(B_EXIT, false, f);
				}
				if (held >= EXIT_HOLD) {
					atomic_set(&exit_req, 1);
				}
			}
		} else if (tc.b < 0 && !tc.long_sent && now - tc.t0 >= LONG_PRESS &&
			   abs(tc.x - tc.x0) < SWIPE_MIN && abs(tc.y - tc.y0) < SWIPE_MIN) {
			tap_key(K_B, now);              /* a long press: B */
			tc.long_sent = true;
			draw_text("B", 233, 28, ICE);
		}
		return;
	}
	if (!tc.down) {
		return;
	}
	if (!tc.up_since) {                     /* let go: only once it stays so for 30 ms */
		tc.up_since = now;
		return;
	}
	if (now - tc.up_since < 30) {
		return;
	}
	tc.down = false;
	if (tc.long_sent) {
		fill(220, 26, 28, 18, VOID);
	}
	if (tc.b >= 0) {
		if (btn[tc.b].key) {
			key(btn[tc.b].key, false);
		}
		draw_button(tc.b, false, 0);
	} else if (!tc.long_sent) {
		int dx = tc.x - tc.x0, dy = tc.y - tc.y0;

		if (abs(dx) >= SWIPE_MIN || abs(dy) >= SWIPE_MIN) {
			tap_key(abs(dx) >= abs(dy) ? (dx > 0 ? K_RIGHT : K_LEFT) : (dy > 0 ? K_DOWN : K_UP), now);
		} else {
			tap_key(K_A, now);
		}
	}
}

/* ---- loading: the design over JTAG, from the slot ---- */
static int load_design(void)
{
	uint8_t *buf = m->io;
	struct w1_gowin_jtag g;
	int64_t t0 = k_uptime_get();
	uint32_t id;
	int e;

	pins(true);
	id = w1_gowin_jtag_id(&g, &jops);
	if (id != W1_GJ_ID_GW5A_25) {
		LOG_ERR("FPGA id %08x over JTAG: check the J7 wires and its EN jumper", id);
		pins(false);
		return -1;
	}
	e = w1_gowin_jtag_begin(&g, &jops);
	for (uint32_t off = 0; e == 0 && off < hdr.bit_len; off += sizeof(m->io)) {
		uint32_t n = MIN(hdr.bit_len - off, sizeof(m->io));

		e = flash_read(flash, area + 0x1000 + off, buf, n);
		if (e == 0) {
			w1_gowin_jtag_data(&g, buf, n);
		}
		if ((off & 0xFFFF) == 0) {
			draw_load_pct(NULL, (int)((uint64_t)off * 50 / hdr.bit_len));
		}
	}
	if (e == 0) {
		e = w1_gowin_jtag_end(&g, hdr.bit_sum);
	}
	LOG_INF("FPGA design: %u bytes over JTAG in %lld ms, status %08x (%d)", hdr.bit_len,
		(long long)(k_uptime_get() - t0), g.status, e);
	pins(false);                            /* JTAG's pull-ups hold TMS high meanwhile */
	return e;
}

static void erase_design(void)
{
	struct w1_gowin_jtag g;

	pins(true);
	if (w1_gowin_jtag_erase(&g, &jops) != 0) {
		LOG_WRN("FPGA erase over JTAG did not finish (status %08x)", g.status);
	}
	pins(false);
}

static uint32_t game_at(void)
{
	return area + 0x1000 + ROUND_UP(hdr.bit_len, 0x1000);
}

/* ---- BAL: the game to the design's serial loader ---- */
static int bal_send(uint32_t gap_us)
{
	uint8_t *buf = m->io;

	seen_ok = seen_bad = false;
	for (uint32_t off = 0; off < hdr.pkt_len; off += sizeof(m->io)) {
		uint32_t n = MIN(hdr.pkt_len - off, sizeof(m->io));

		if (flash_read(flash, game_at() + off, buf, n) != 0) {
			return -1;
		}
		for (uint32_t i = 0; i < n; i += 16) {
			tx(buf + i, MIN(n - i, 16u));   /* the loader: a 16-byte FIFO, no flow control */
			k_busy_wait(gap_us);
		}
		if ((off & 0x7FFF) == 0) {
			draw_load_pct(NULL, 50 + (int)((uint64_t)off * 50 / hdr.pkt_len));
		}
	}
	for (int i = 0; i < 40 && !seen_ok && !seen_bad; i++) {
		k_msleep(50);
		pump_rx();
	}
	LOG_INF("game: %u bytes, the loader said %s", hdr.pkt_len, seen_ok ? "OK" : seen_bad ? "BAD" : "nothing");
	return seen_ok ? 0 : -1;
}

static void bal_run(void)
{
	int64_t hb = 0, ref = 0, stat = 0, fps_t = 0, start = k_uptime_get();
	bool picture = false;
	int tries = 0;

	geometry(240, 160, 42, 104, 384, 256);  /* 1.6 x: the game's own 3:2 */
	for (int i = 0; i < 256; i++) {
		uint8_t r = (i >> 5) * 36, g = ((i >> 2) & 7) * 36, b = (i & 3) * 85;

		pal565[i] = ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
	}
	memset(&tc, 0, sizeof(tc));
	draw_load_pct("SENDING GAME", 50);
	while (!atomic_get(&exit_req)) {
		int64_t now = k_uptime_get();

		pump_rx();
		if (now - hb >= 200) {
			static const uint8_t s[2] = {'s', 1};

			tx(s, 2);               /* full-size lines; keeps the stream going */
			hb = now;
		}
		if (picture) {
			bal_touch();
		}
		if (got_valid) {
			got_valid = false;
			if (!picture) {
				uint8_t all[3] = {'z', 0, (uint8_t)(sh - 1)};

				LOG_INF("the picture is coming in");
				picture = true;
				fill(0, 0, 466, 466, VOID);
				draw_frame();
				for (int i = 0; i < N_BTN; i++) {
					draw_button(i, false, 0);
				}
				tx(all, 3);
				ref = now;
			}
		}
		if (req_lo != 0xFF) {           /* lines lost to CRC errors: again */
			uint8_t z[3] = {'z', req_lo, req_hi};

			tx(z, 3);
			req_lo = 0xFF;
			req_hi = 0;
		}
		if (picture && now - ref > 5000) {
			uint8_t all[3] = {'z', 0, (uint8_t)(sh - 1)};

			tx(all, 3);
			ref = now;
		}
		if (!picture && now - start > 1000 * (tries + 1)) {
			if (++tries > 4) {
				LOG_ERR("no picture from the FPGA: check the UART wires");
				draw_error_card("NO FPGA PICTURE", "CHECK UART WIRES");
				return;
			}
			bal_send(MIN(80u * tries, 480u));   /* the design's loader waits for it */
			start = k_uptime_get();
		}
		if (picture && now - last_valid_ms > 3000) {
			LOG_WRN("the picture stopped");
			picture = false;
			start = now;
			tries = 0;
		}
		if (picture && now - fps_t >= 1000) {
			char fb_txt[16];

			fps_t = now;
			snprintf(fb_txt, sizeof(fb_txt), "%2u FPS", (unsigned)(fps10 / 10));
			draw_text(fb_txt, 233, 422, STEEL);
		}
		if (now - stat >= 5000) {
			stat = now;
			LOG_INF("game: frames %u, %u.%u fps, bad packets %u, rx overflow %u", n_frames,
				fps10 / 10, fps10 % 10, n_bad, rx_overflow);
		}
		if (picture) {
			present();
		}
		k_msleep(2);
	}
}

/* ---- GB: what tools/gbc_dev.py does, in this chip ---- */
static void gb_tx(char cmd, const uint8_t *p, unsigned n)
{
	uint8_t h[3] = {(uint8_t)cmd, (uint8_t)n, (uint8_t)(n >> 8)};
	uint16_t c = crc_add(crc_add(0xFFFF, h, 3), p, n);
	uint8_t w1[2] = {'W', '1'}, t[2] = {(uint8_t)c, (uint8_t)(c >> 8)};

	tx(w1, 2), tx(h, 3), tx(p, n), tx(t, 2);
}

/* a command and its answer ('A' with status 0, or want); NULL after 4 tries */
static const uint8_t *gb_call(char cmd, const uint8_t *p, unsigned n, char want, int timeout_ms)
{
	for (int tries = 0; tries < 4; tries++) {
		int64_t until = k_uptime_get() + timeout_ms;

		reply_type = 0;
		gb_tx(cmd, p, n);
		while (k_uptime_get() < until) {
			pump_rx();
			if (reply_type == (uint8_t)want && (want != 'A' || m->reply[0] == 0)) {
				return m->reply;
			}
			if (reply_type == 'A' && want == 'A') {
				break;                  /* answered with an error: again */
			}
			k_busy_wait(200);
		}
	}
	LOG_ERR("the console did not answer '%c' (%u bytes heard so far, %u bad packets)", cmd, rx_bytes, n_bad);
	return NULL;
}

static unsigned gb_ram_bytes(const uint8_t *rom)
{
	static const unsigned sz[6] = {0, 2048, 8192, 32768, 131072, 65536};

	if (rom[0x147] == 0x05 || rom[0x147] == 0x06) {
		return 512;                     /* MBC2 */
	}
	return rom[0x149] < 6 ? sz[rom[0x149]] : 0;
}

static bool gb_rtc_cart(const uint8_t *rom)
{
	return rom[0x147] == 0x0F || rom[0x147] == 0x10;
}

static uint64_t now_ms(void)
{
	return hal.unix_ms(hal.ctx);
}

/* the save's MBC3 clock moved on by the time since it was saved (as gbc_dev.py) */
static void gb_rtc_restore(const uint8_t *tail, uint8_t out[6])
{
	uint32_t s = tail[0], mi = tail[1], h = tail[2], d = tail[3] | (tail[4] & 1) << 8;
	uint8_t flags = tail[4] & 0xC0;
	uint64_t saved = 0, now = now_ms(), add = 0, total;

	for (int i = 0; i < 8; i++) {
		saved |= (uint64_t)tail[6 + i] << (8 * i);
	}
	if (!(flags & 0x40) && now && now > saved) {
		add = (now - saved) / 1000;
	}
	total = s + 60 * mi + 3600 * h + add;
	d += (uint32_t)(total / 86400);
	total %= 86400;
	if (d > 511) {
		d &= 511;
		flags |= 0x80;
	}
	out[0] = total % 60, out[1] = total / 60 % 60, out[2] = total / 3600;
	out[3] = d & 0xFF, out[4] = (d >> 8 & 1) | flags, out[5] = 0;
}

static int gb_start(const uint8_t *rom_hdr, unsigned ram_n)
{
	uint8_t p[1024 + 4];
	const uint8_t *r = NULL;
	uint32_t sv[2] = {0};
	bool have_save;
	int64_t t0 = k_uptime_get();

	for (int i = 0; i < 5; i++) {           /* the SDRAM up */
		r = gb_call('s', NULL, 0, 'S', 200);
		if (r && (r[0] & 1)) {
			break;
		}
		k_msleep(100);
	}
	memset(p, 0, 4);
	if (!r || !gb_call('c', p, 4, 'A', 300)) {
		return -1;
	}
	for (uint32_t off = 0; off < hdr.pkt_len; off += 1024) {
		uint32_t n = MIN(hdr.pkt_len - off, 1024u);

		sys_put_le32(off, p);
		if (flash_read(flash, game_at() + off, p + 4, n) != 0 || !gb_call('w', p, n + 4, 'A', 300)) {
			return -1;
		}
		if ((off & 0xFFFF) == 0) {
			draw_load_pct(NULL, 50 + (int)((uint64_t)off * 50 / hdr.pkt_len));
		}
	}
	/* the save, or a blank cartridge RAM */
	flash_read(flash, SAVE_AREA + cur_slot * SAVE_SLOT, sv, sizeof(sv));
	have_save = sv[0] == SV_MAGIC && sv[1] >= ram_n && sv[1] <= SAVE_CAP;
	if (have_save) {
		flash_read(flash, SAVE_AREA + cur_slot * SAVE_SLOT + 8, m->save, ROUND_UP(sv[1], 4));
	} else {
		memset(m->save, 0xFF, ram_n);
	}
	for (uint32_t off = 0; off < ram_n; off += 1024) {
		uint32_t n = MIN(ram_n - off, 1024u);

		sys_put_le32(0x800000 + off, p);
		memcpy(p + 4, m->save + off, n);
		if (!gb_call('w', p, n + 4, 'A', 300)) {
			return -1;
		}
	}
	{
		uint8_t cgb = rom_hdr[0x143], t = rom_hdr[0x147];
		uint8_t c[4] = {(uint8_t)(1 | (cgb & 0x80 ? 2 : 0)), t, rom_hdr[0x148], rom_hdr[0x149]};

		/* MBC1 multicarts (1 MB, the header again at 256 KB) are not told apart here */
		if (!gb_call('c', c, 4, 'A', 300)) {
			return -1;
		}
	}
	if (gb_rtc_cart(rom_hdr) && have_save && sv[1] >= ram_n + 14) {
		uint8_t clk[6];

		gb_rtc_restore(m->save + ram_n, clk);
		gb_call('t', clk, 6, 'A', 300);
	}
	gb_tx('z', NULL, 0);
	p[0] = 0;
	gb_tx('b', p, 1);
	LOG_INF("GB: %s, %u KB%s, loaded in %lld ms", hdr.title, hdr.pkt_len / 1024,
		have_save ? " with its save" : "", (long long)(k_uptime_get() - t0));
	return 0;
}

/* the cartridge RAM back (and the MBC3 clock), into the save area */
static void gb_save(const uint8_t *rom_hdr, unsigned ram_n)
{
	uint8_t p[6], buf[256];
	unsigned len = ram_n;
	const uint8_t *r;
	uint32_t base = SAVE_AREA + cur_slot * SAVE_SLOT;

	if (!ram_n) {
		gb_call('c', (uint8_t[4]){0}, 4, 'A', 300);
		return;
	}
	if (gb_rtc_cart(rom_hdr) && (r = gb_call('s', NULL, 0, 'S', 300)) != NULL) {
		uint64_t now = now_ms();

		memcpy(m->save + ram_n, r + 3, 6);
		for (int i = 0; i < 8; i++) {
			m->save[ram_n + 6 + i] = (uint8_t)(now >> (8 * i));
		}
		len += 14;
	}
	gb_call('c', (uint8_t[4]){0}, 4, 'A', 300);    /* the core stopped: the RAM holds still */
	for (uint32_t off = 0; off < ram_n; off += 4096) {
		uint32_t n = MIN(ram_n - off, 4096u);

		sys_put_le32(0x800000 + off, p);
		sys_put_le16(n, p + 4);
		gb_d_len = n;
		r = gb_call('r', p, 6, 'D', 500 + n / 100);
		if (!r || reply_len != n) {
			LOG_ERR("save: the console's RAM did not come back; the old save stays");
			return;
		}
		memcpy(m->save + off, r, n);
	}
	/* to flash through a buffer in internal RAM (the flash is written with
	 * the cache off, and the PSRAM goes through the cache) */
	if (flash_erase(flash, base, ROUND_UP(len + 8, 4096)) != 0) {
		LOG_ERR("save: the flash would not erase");
		return;
	}
	sys_put_le32(SV_MAGIC, buf);
	sys_put_le32(len, buf + 4);
	flash_write(flash, base, buf, 8);
	for (uint32_t off = 0; off < ROUND_UP(len, 4); off += sizeof(buf)) {
		uint32_t n = MIN(ROUND_UP(len, 4) - off, sizeof(buf));

		memcpy(buf, m->save + off, n);
		flash_write(flash, base + 8 + off, buf, n);
	}
	LOG_INF("save: %u bytes kept", len);
	slot_save[cur_slot] = true;
}

/* non-overlapping side & bottom GB HUD controls with tactile press highlights */
static void gb_draw_hud(uint16_t btns, uint16_t prev, int exit_fill)
{
	if (prev == 0xFFFF || exit_fill >= 0) {
		draw_cut_btn(148, 36, 170, 34, "HOLD TO EXIT",
			     exit_fill > 0 ? CRIMSON : STEEL, false, MAX(exit_fill, 0));
	}
	if (prev == 0xFFFF || ((btns ^ prev) & W1_BTN_SELECT)) {
		draw_cut_btn(112, 386, 114, 34, "SELECT", STEEL, (btns & W1_BTN_SELECT) != 0, 0);
	}
	if (prev == 0xFFFF || ((btns ^ prev) & W1_BTN_START)) {
		draw_cut_btn(240, 386, 114, 34, "START", STEEL, (btns & W1_BTN_START) != 0, 0);
	}
	/* right outer arc: A (top) and B (bottom) badges outside the 320x288 window */
	if (prev == 0xFFFF || ((btns ^ prev) & W1_BTN_A)) {
		draw_cut_btn(406, 166, 42, 48, "A", ICE, (btns & W1_BTN_A) != 0, 0);
	}
	if (prev == 0xFFFF || ((btns ^ prev) & W1_BTN_B)) {
		draw_cut_btn(406, 250, 42, 48, "B", ICE, (btns & W1_BTN_B) != 0, 0);
	}
	/* left outer arc: compact 4-way D-pad indicators outside the 320x288 window */
	if (prev == 0xFFFF || ((btns ^ prev) & (W1_BTN_UP | W1_BTN_DOWN | W1_BTN_LEFT | W1_BTN_RIGHT))) {
		fill(30, 186, 16, 22, (btns & W1_BTN_UP) ? ICE : STEEL);
		fill(30, 256, 16, 22, (btns & W1_BTN_DOWN) ? ICE : STEEL);
		fill(14, 218, 20, 28, (btns & W1_BTN_LEFT) ? ICE : STEEL);
		fill(42, 218, 20, 28, (btns & W1_BTN_RIGHT) ? ICE : STEEL);
	}
}

static void gb_run(void)
{
	static struct w1_console_touch pad;
	uint8_t rom_hdr[0x150];
	unsigned ram_n;
	uint16_t sent = 0xFFFF, hud_prev = 0xFFFF;
	int64_t key_t = 0, stat = 0, up_since = 0;
	bool db_down = false;
	int db_x = 0, db_y = 0;
	int bar = 0;

	geometry(160, 144, 72, 88, 320, 288);   /* the watch's own 2x window */
	draw_load_pct("LOADING ROM", 50);
	flash_read(flash, game_at(), rom_hdr, sizeof(rom_hdr));
	ram_n = gb_ram_bytes(rom_hdr);
	if (gb_start(rom_hdr, ram_n) != 0) {
		LOG_ERR("GB: the console would not take the game: check the UART wires");
		draw_error_card("CONSOLE NO REPLY", "CHECK UART WIRES");
		return;
	}
	fill(0, 0, 466, 466, VOID);
	draw_frame();
	gb_draw_hud(0, 0xFFFF, 0);
	hud_prev = 0;
	memset(&pad, 0, sizeof(pad));
	while (!atomic_get(&exit_req)) {
		int64_t now = k_uptime_get();
		uint16_t b = 0, g;
		bool ex = false;

		pump_rx();
		/* 30 ms release debounce so micro-drops never break holds or cause double taps */
		if (t_down) {
			db_down = true;
			db_x = t_x;
			db_y = t_y;
			up_since = 0;
		} else if (db_down) {
			if (!up_since) {
				up_since = now;
			} else if (now - up_since >= 30) {
				db_down = false;
			}
		}
		w1_console_touch(&pad, db_down, (uint16_t)db_x, (uint16_t)db_y, (uint32_t)now, &b, &ex);
		/* the watch's BUTTONS bits to the core's {Start Select B A Down Up Left Right} */
		g = (pad.buttons & W1_BTN_RIGHT ? 1 : 0) | (pad.buttons & W1_BTN_LEFT ? 2 : 0) |
		    (pad.buttons & W1_BTN_UP ? 4 : 0) | (pad.buttons & W1_BTN_DOWN ? 8 : 0) |
		    (pad.buttons & W1_BTN_A ? 16 : 0) | (pad.buttons & W1_BTN_B ? 32 : 0) |
		    (pad.buttons & W1_BTN_SELECT ? 64 : 0) | (pad.buttons & W1_BTN_START ? 128 : 0);
		if (g != sent || now - key_t > 250) {   /* changes at once; again as a keep-alive */
			uint8_t k = (uint8_t)g;

			gb_tx('b', &k, 1);
			sent = g;
			key_t = now;
		}
		{       /* the top HOLD TO EXIT pill fills while held */
			int f = pad.top_held ? (int)MIN(170, ((uint32_t)now - pad.top_t0) * 170 / W1_CONSOLE_EXIT_MS) & ~3 : 0;

			if (f != bar || pad.buttons != hud_prev) {
				gb_draw_hud(pad.buttons, hud_prev, f != bar ? f : -1);
				hud_prev = pad.buttons;
				bar = f;
			}
		}
		if (ex) {
			break;
		}
		if (req_lo != 0xFF) {                   /* lines lost to CRC errors: again */
			uint8_t z[2] = {req_lo, req_hi};

			gb_tx('z', z, 2);
			req_lo = 0xFF;
			req_hi = 0;
		}
		if (now - stat >= 5000) {
			stat = now;
			LOG_INF("GB: frames %u, bad packets %u, rx overflow %u", n_frames, n_bad, rx_overflow);
		}
		present();
		k_msleep(2);
	}
	draw_load_card(hdr.title, ram_n ? "SAVING RAM" : "CLOSING", 100);
	gb_save(rom_hdr, ram_n);
}

/* ---- the game's thread ---- */
static K_SEM_DEFINE(go, 0, 1);

static void game_thread(void *a, void *b, void *c)
{
	ARG_UNUSED(a), ARG_UNUSED(b), ARG_UNUSED(c);
	for (;;) {
		k_sem_take(&go, K_FOREVER);
		cur_slot = (int)atomic_get(&start_slot);
		hdr = hdrs[cur_slot];
		area = slot_at[cur_slot];
		lite_set_active(false);
		k_msleep(240);                  /* the face's thread has stopped drawing */
		fill(0, 0, 466, 466, VOID);
		draw_load_card(hdr.title, "FPGA JTAG", 2);
		ring_buf_reset(&rxring);
		atomic_set(&exit_req, 0);
		n_frames = n_bad = rx_overflow = 0;
		req_lo = 0xFF;
		if (load_design() == 0) {
			if (hdr.kind == K_GB) {
				gb_run();
			} else {
				bal_run();
			}
			LOG_INF("leaving the game");
			erase_design();
		} else {
			draw_error_card("FPGA NOT FOUND", "CHECK J7 WIRES");
		}
		fill(0, 0, 466, 466, VOID);
		atomic_set(&running, 0);
		lite_set_active(true);
	}
}
K_THREAD_DEFINE(devkit_game_tid, 4096, game_thread, NULL, NULL, NULL, 8, 0, 0);

int devkit_game_init(struct w1_asset *a, int max)
{
	int n = 0;

	m = shared_multi_heap_alloc(SMH_REG_ATTR_EXTERNAL, sizeof(*m));
	if (!m) {
		LOG_ERR("no PSRAM for the devkit game's buffers");
		return 0;
	}
	memset(m, 0, sizeof(*m));
	ring_buf_init(&rxring, RX_CAP, m->rx);
	for (int i = 0; i < 256; i++) {
		uint16_t c = (uint16_t)(i << 8);

		for (int k = 0; k < 8; k++) {
			c = (c & 0x8000) ? (c << 1) ^ 0x1021 : c << 1;
		}
		crc_tab[i] = c;
	}
	for (int s = 0; s < DEVKIT_SLOTS && n < max; s++) {
		struct dk_hdr *h = &hdrs[s];

		if (flash_read(flash, slot_at[s], h, sizeof(*h)) != 0 || h->magic != DK_MAGIC ||
		    h->bit_len == 0 || h->bit_len > 0x200000 ||
		    0x1000 + ROUND_UP(h->bit_len, 0x1000) + h->pkt_len > slot_len[s]) {
			continue;
		}
		if (h->kind == 0xFFFFFFFFu) {   /* written before there were kinds */
			h->kind = K_BAL;
			strcpy(h->title, "Balatro");
		}
		h->title[sizeof(h->title) - 1] = 0;
		slot_valid[s] = true;
		{
			uint32_t sv[2] = {0};

			flash_read(flash, SAVE_AREA + s * SAVE_SLOT, sv, sizeof(sv));
			slot_save[s] = (sv[0] == SV_MAGIC && sv[1] > 0 && sv[1] <= SAVE_CAP);
		}
		memset(&a[n], 0, sizeof(a[n]));
		a[n].id = DEVKIT_GAME_ID + s;
		a[n].kind = W1_ASSET_GB;
		snprintf(a[n].name, sizeof(a[n].name), "%s", h->title);
		LOG_INF("devkit slot %d: %s (%s), design %u bytes, game %u bytes", s, h->title,
			h->kind == K_GB ? "Game Boy" : "Balatro", h->bit_len, h->pkt_len);
		n++;
	}
	if (n == 0) {
		LOG_INF("no devkit game in flash (make esp32_devkit_game)");
		return 0;
	}
	uart_irq_callback_user_data_set(uart, uart_cb, NULL);
	uart_irq_rx_enable(uart);
	return n;
}

/* the shell's "dk" command: the FPGA over JTAG, without starting a game */
#include <zephyr/shell/shell.h>

static int cmd_dk(const struct shell *sh, size_t argc, char **argv)
{
	struct w1_gowin_jtag g;
	uint32_t id, st;

	if (atomic_get(&running)) {
		shell_print(sh, "a game is running");
		return -1;
	}
	pins(true);
	id = w1_gowin_jtag_id(&g, &jops);
	st = w1_gowin_jtag_status(&g);
	if (argc > 1 && strcmp(argv[1], "erase") == 0) {      /* the loader's start: RELOAD, recovery, erase */
		int e = w1_gowin_jtag_erase(&g, &jops);

		shell_print(sh, "  erase: %d, last status %08x", e, g.status);
	}
	if (argc > 1 && strcmp(argv[1], "steps") == 0) {      /* the start one instruction at a time */
		static const struct {
			uint8_t op;
			const char *name;
		} seq[] = {{0x3C, "RELOAD"}, {0x02, "NOOP"}, {0x15, "CFG_ENABLE"}, {0x3F, "REINIT"},
			   {0x3A, "CFG_DISABLE"}, {0x02, "NOOP"}, {0x11, "READ_ID"}, {0x02, "NOOP"},
			   {0x15, "CFG_ENABLE"}, {0x05, "ERASE_SRAM"}, {0x02, "NOOP"}};

		for (size_t i = 0; i < ARRAY_SIZE(seq); i++) {
			w1_gowin_jtag_ir(&g, seq[i].op);
			shell_print(sh, "  %-12s now %08x", seq[i].name, w1_gowin_jtag_status(&g));
			k_msleep(100);
			shell_print(sh, "  %-12s 100 ms %08x", "", w1_gowin_jtag_status(&g));
		}
	}
	if (argc > 1 && strcmp(argv[1], "reload") == 0) {     /* RELOAD, then the status over time */
		int64_t t0 = k_uptime_get();

		w1_gowin_jtag_ir(&g, 0x3C), w1_gowin_jtag_ir(&g, 0x02);
		for (int i = 0; i < 12; i++) {
			uint32_t v = w1_gowin_jtag_status(&g);
			uint32_t idn = w1_gowin_jtag_id(&g, &jops);

			shell_print(sh, "  +%3lld ms: status %08x, id %08x", (long long)(k_uptime_get() - t0), v, idn);
			k_msleep(i < 6 ? 10 : 100);
		}
	}
	pins(false);
	shell_print(sh, "FPGA over JTAG: id %08x%s, status %08x (DONE %d, edit mode %d, errors %x)", id,
		    id == W1_GJ_ID_GW5A_25 ? " (GW5A-25)" : " (check the J7 wires)", st, !!(st & W1_GJ_ST_DONE),
		    !!(st & BIT(7)), st & 0x1F);
	return 0;
}
SHELL_CMD_ARG_REGISTER(dk, NULL, "the Dock's FPGA over JTAG: id and status; dk reload: RELOAD, then the status over time", cmd_dk, 1, 1);

bool devkit_game_running(void)
{
	return atomic_get(&running);
}

void devkit_game_start(uint32_t id)
{
	if (id - DEVKIT_GAME_ID < DEVKIT_SLOTS && atomic_cas(&running, 0, 1)) {
		atomic_set(&start_slot, (atomic_val_t)(id - DEVKIT_GAME_ID));
		k_sem_give(&go);
	}
}

bool devkit_game_meta(uint32_t id, bool *is_gb, bool *has_save)
{
	uint32_t s = id - DEVKIT_GAME_ID;

	if (s >= DEVKIT_SLOTS || !slot_valid[s]) {
		return false;
	}
	if (is_gb) {
		*is_gb = hdrs[s].kind == K_GB;
	}
	if (has_save) {
		*has_save = slot_save[s];
	}
	return true;
}

int devkit_game_count(void)
{
	int c = 0;

	for (int s = 0; s < DEVKIT_SLOTS; s++) {
		if (slot_valid[s]) {
			c++;
		}
	}
	return c;
}

bool devkit_game_info(int idx, uint32_t *id, const char **title, bool *is_gb, bool *has_save)
{
	int seen = 0;

	for (int s = 0; s < DEVKIT_SLOTS; s++) {
		if (!slot_valid[s]) {
			continue;
		}
		if (seen++ == idx) {
			if (id) {
				*id = DEVKIT_GAME_ID + (uint32_t)s;
			}
			if (title) {
				*title = hdrs[s].title;
			}
			if (is_gb) {
				*is_gb = hdrs[s].kind == K_GB;
			}
			if (has_save) {
				*has_save = slot_save[s];
			}
			return true;
		}
	}
	return false;
}
