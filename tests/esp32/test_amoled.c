/*
 * test_amoled.c — the picture turned on the panel (w1_amoled_set_rotation) and
 * the touch points turned back (w1_touch_turn), on a model panel in memory:
 * windows written in the watch's frame must land where the turned picture has
 * them, and a finger on a pixel must read back that pixel's watch position.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "w1_amoled.h"
#include "w1_touch.h"

#define N 466
static uint16_t panel[N][N];            /* [row][column], the panel's own frame */
static uint16_t x0, x1, y0, y1;
static size_t at;
static uint8_t cmd[16];
static size_t cmd_n;
static bool pixels;
static int fails;
static uint8_t seen[64];                /* commands sent, in order */
static size_t seen_n;
static uint8_t level;

#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static void byte_in(uint8_t b)
{
	size_t w = (size_t)(x1 - x0 + 1), px = at / 2;
	uint16_t *p = &panel[y0 + px / w][x0 - 6 + px % w];

	CHECK(px < w * (size_t)(y1 - y0 + 1));
	*p = at & 1 ? (uint16_t)((*p & 0xFF00) | b) : (uint16_t)(b << 8);
	at++;
}

/* split mode: commands and the pixel header on one line, pixels on four */
static int wr1(void *ctx, const uint8_t *b, size_t n, bool last)
{
	(void)ctx;
	memcpy(cmd, b, n);
	cmd_n = n;
	if (seen_n < sizeof(seen)) {
		seen[seen_n++] = cmd[2];
	}
	if (cmd[2] == 0x51) {
		level = b[4];
	}
	if (cmd[2] == 0x2A && n == 8) {
		x0 = (uint16_t)(b[4] << 8 | b[5]);
		x1 = (uint16_t)(b[6] << 8 | b[7]);
	} else if (cmd[2] == 0x2B && n == 8) {
		y0 = (uint16_t)(b[4] << 8 | b[5]);
		y1 = (uint16_t)(b[6] << 8 | b[7]);
	} else if (cmd[2] == 0x2C) {
		CHECK(!last);
		at = 0;
		pixels = true;
	}
	return 0;
}

static int wr(void *ctx, const uint8_t *b, size_t n, bool last)
{
	(void)ctx;
	CHECK(pixels);
	for (size_t i = 0; i < n; i++) {
		byte_in(b[i]);
	}
	if (last) {
		CHECK(at == 2u * (size_t)(x1 - x0 + 1) * (size_t)(y1 - y0 + 1));
		pixels = false;
	}
	return 0;
}

static void nap(void *ctx, uint32_t ms)
{
	(void)ctx;
	(void)ms;
}

/* the picture: every watch pixel its own value */
static uint16_t pic(unsigned x, unsigned y)
{
	return (uint16_t)(x * 151u + y * 40503u + 7u);
}

int main(void)
{
	static struct w1_amoled a;
	static const struct w1_amoled_ops ops = {NULL, wr, nap, NULL, NULL, wr1};
	static uint16_t buf[N * 100];
	static const uint16_t rots[] = {0, 90, 180, 270};

	w1_amoled_set_split(&a, true);
	CHECK(w1_amoled_init(&a, &ops, W1_AMOLED_CO5300, 6, 0) == 0);
	CHECK(w1_amoled_set_rotation(&a, 45) != 0 && w1_amoled_set_rotation(&a, 360) != 0);
	for (unsigned k = 0; k < 4; k++) {
		CHECK(w1_amoled_set_rotation(&a, rots[k]) == 0);
		memset(panel, 0, sizeof(panel));
		/* the whole picture in uneven windows, rows wider apart than the window */
		for (uint16_t y = 0; y < N; y = (uint16_t)(y + 58)) {
			uint16_t h = y + 58 > N ? (uint16_t)(N - y) : 58;

			for (uint16_t x = 0; x < N; x = (uint16_t)(x + 134)) {
				uint16_t w = x + 134 > N ? (uint16_t)(N - x) : 134, pitch = (uint16_t)(w + 3);

				memset(buf, 0xEE, sizeof(buf));
				for (unsigned r = 0; r < h; r++) {
					for (unsigned c = 0; c < w; c++) {
						buf[r * pitch + c] = pic(x + c, y + r);
					}
				}
				CHECK(w1_amoled_write(&a, x, y, w, h, buf, pitch) == 0);
			}
		}
		for (unsigned r = 0; r < N && fails < 5; r++) {
			for (unsigned c = 0; c < N && fails < 5; c++) {
				uint16_t x = (uint16_t)c, y = (uint16_t)r;

				w1_touch_turn(rots[k], &x, &y);         /* panel to watch */
				CHECK(x < N && y < N);
				CHECK(panel[r][c] == pic(x, y));
			}
		}
	}
	/* KUT-1, by hand: 12 o'clock of the watch is the panel's right-hand edge,
	 * 9 o'clock (where its flex leaves) the panel's top */
	w1_amoled_set_rotation(&a, 90);
	memset(panel, 0, sizeof(panel));
	for (unsigned i = 0; i < 4; i++) {
		buf[i] = 0xABCD;
	}
	CHECK(w1_amoled_write(&a, 232, 0, 2, 2, buf, 2) == 0);      /* watch: top middle */
	CHECK(panel[232][465] == 0xABCD && panel[233][464] == 0xABCD);
	CHECK(w1_amoled_write(&a, 0, 232, 2, 2, buf, 2) == 0);      /* watch: left middle */
	CHECK(panel[0][233] == 0xABCD && panel[1][232] == 0xABCD);
	CHECK(w1_amoled_write(&a, 1, 0, 2, 2, buf, 2) != 0);        /* odd: refused */
	/* sleep and wake: the maker's settings again, the brightness as it was (not
	 * full, which would flash), sleep out last, and display on left to the caller */
	CHECK(w1_amoled_brightness(&a, 40) == 0 && level == 40);
	seen_n = 0;
	CHECK(w1_amoled_sleep(&a, true) == 0 && seen_n == 1 && seen[0] == 0x10);
	seen_n = 0;
	level = 0;
	CHECK(w1_amoled_sleep(&a, false) == 0);
	CHECK(seen_n == 11 && seen[0] == 0xFE && seen[1] == 0x19 && seen[10] == 0x11);
	CHECK(level == 40);
	printf(fails ? "test_amoled: %d FAILED\n" : "test_amoled: TEST PASSED\n", fails);
	return fails != 0;
}
