/*
 * amoled_drv.c — esp32/w1esp/w1_amoled.c driven as the ESP32 drives it,
 * its SPI transactions recorded for tb/amoled_tb.sv to replay into the
 * panel model: init, a full-screen gradient, a 100 x 50 window with a
 * wider pitch over it, and odd windows refused.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "w1_amoled.h"

static uint8_t *bytes;
static uint8_t *last;
static size_t n, cap, pos;
static int refused;

static int rec(void *ctx, const uint8_t *b, size_t k, int end)
{
	(void)ctx;
	if (n + k + 1 > cap) {
		cap = (n + k + 1) * 2;
		bytes = realloc(bytes, cap);
		last = realloc(last, cap);
	}
	memcpy(bytes + n, b, k);
	memset(last + n, 0, k);
	n += k;
	if (end && n) {
		last[n - 1] = 1;
	}
	return 0;
}

static int w(void *ctx, const uint8_t *b, size_t k, bool end) { return rec(ctx, b, k, end); }
static void sl(void *ctx, uint32_t ms) { (void)ctx; (void)ms; }

static const struct w1_amoled_ops ops = {NULL, w, sl, NULL, NULL, NULL};
static struct w1_amoled a;
static uint16_t fb[W1_AMOLED_WIDTH * W1_AMOLED_HEIGHT], win[100 * 60];

void amoled_tb_init(void)
{
	for (int y = 0; y < W1_AMOLED_HEIGHT; y++) {
		for (int x = 0; x < W1_AMOLED_WIDTH; x++) {
			fb[y * W1_AMOLED_WIDTH + x] = (uint16_t)((x * 31 / 465) << 11 | (y * 63 / 465) << 5 |
							   ((x + y) & 31));
		}
	}
	for (int y = 0; y < 50; y++) {
		for (int x = 0; x < 120; x++) {
			if (x < 100) {
				win[y * 120 + x] = (uint16_t)(0xF800 ^ (x * 0x0841) ^ (y << 5));
			}
		}
	}
	/* the SH8601 run uses the model's generic panel, whose first column is 0 */
	bool sh = getenv("AMOLED_SH8601") != NULL;

	if (w1_amoled_init(&a, &ops, sh ? W1_AMOLED_SH8601 : W1_AMOLED_CO5300, sh ? 0 : 6, 0) ||
	    w1_amoled_on(&a, true) ||
	    w1_amoled_write(&a, 0, 0, W1_AMOLED_WIDTH, W1_AMOLED_HEIGHT, fb, W1_AMOLED_WIDTH) ||
	    w1_amoled_write(&a, 120, 200, 100, 50, win, 120)) {
		printf("AMOLED driver error\n");
	}
	refused = w1_amoled_write(&a, 121, 200, 100, 50, win, 120) == -EINVAL &&
		  w1_amoled_write(&a, 120, 200, 99, 50, win, 120) == -EINVAL &&
		  w1_amoled_write(&a, 400, 0, 100, 2, win, 120) == -EINVAL;
	printf("AMOLED %zu bytes in the transactions; odd and outside windows %s\n", n,
	       refused ? "refused" : "NOT REFUSED");
}

/* the next byte, and whether CS rises after it; -1 at the end */
int amoled_tb_byte(int *end)
{
	if (pos >= n) {
		return -1;
	}
	*end = last[pos];
	return bytes[pos++];
}

int amoled_tb_refused(void)
{
	return refused;
}
