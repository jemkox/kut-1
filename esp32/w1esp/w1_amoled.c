/*
 * w1_amoled.c — the QSPI AMOLED from the ESP32 (w1_amoled.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_amoled.h"

#include <errno.h>
#include <string.h>

#define OP_CMD   0x02
#define OP_PIXEL 0x32

/* n bytes spelled out on D0: each bit a nibble, two bits a byte */
static size_t spell(const uint8_t *in, size_t n, uint8_t *out)
{
	size_t o = 0;

	for (size_t i = 0; i < n; i++) {
		for (int b = 7; b >= 0; b -= 2) {
			out[o++] = (uint8_t)(((in[i] >> b) & 1) << 4 | ((in[i] >> (b - 1)) & 1));
		}
	}
	return o;
}

void w1_amoled_set_single(struct w1_amoled *a, bool single)
{
	a->single = single;
}

void w1_amoled_set_split(struct w1_amoled *a, bool split)
{
	a->split = split;
}

int w1_amoled_set_rotation(struct w1_amoled *a, uint16_t degrees)
{
	if (degrees > 270 || degrees % 90) {
		return -EINVAL;
	}
	a->rot = degrees;
	return 0;
}

int w1_amoled_cmd(struct w1_amoled *a, uint8_t cmd, const uint8_t *p, size_t n)
{
	uint8_t raw[4 + 8], q[sizeof(raw) * 4];

	if (n > 8) {
		return -EINVAL;
	}
	raw[0] = OP_CMD;
	raw[1] = 0;
	raw[2] = cmd;
	raw[3] = 0;
	if (n) {
		memcpy(raw + 4, p, n);
	}
	if (a->split) {
		return a->ops->write1(a->ops->ctx, raw, 4 + n, true);
	}
	if (a->single) {
		return a->ops->write(a->ops->ctx, raw, 4 + n, true);
	}
	return a->ops->write(a->ops->ctx, q, spell(raw, 4 + n, q), true);
}

static int cmd4(struct w1_amoled *a, uint8_t cmd, uint16_t s, uint16_t e)
{
	uint8_t p[4] = {(uint8_t)(s >> 8), (uint8_t)s, (uint8_t)(e >> 8), (uint8_t)e};

	return w1_amoled_cmd(a, cmd, p, 4);
}

struct step {
	uint8_t cmd, n, p[2];
};

/* the module maker's QSPI init (Tailor Pixels, TOH143XRT-01CG2), as the
 * FPGA's display drivers send it: manufacturer page 20h settings, QSPI
 * mode, RGB565, TE on (V-blank), brightness control on, full brightness,
 * then sleep out */
static const struct step co5300[] = {
	{0xFE, 1, {0x20}}, {0x19, 1, {0x10}}, {0x1C, 1, {0xA0}}, {0xFE, 1, {0x00}},
	{0xC4, 1, {0x80}}, {0x3A, 1, {0x55}}, {0x35, 1, {0x00}}, {0x53, 1, {0x20}},
	{0x51, 1, {0xFF}}, {0x63, 1, {0xFF}}, {0x11, 0, {0}},
};

/* the SH8601, as Waveshare's demo starts it: sleep out first, then the
 * tear line (scan line 465), TE on, brightness control on, RGB565, full
 * brightness */
static const struct step sh8601[] = {
	{0x11, 0, {0}}, {0x44, 2, {0x01, 0xD1}}, {0x35, 1, {0x00}}, {0x53, 1, {0x20}},
	{0x3A, 1, {0x55}}, {0x51, 1, {0xFF}},
};

/* the Waveshare board's CO5300, as Waveshare's demo starts it (lcd_bsp.c
 * co5300_lcd_init_cmds, with the RGB565 COLMOD its panel driver sends):
 * sleep out first, then QSPI mode, brightness control on, HBM brightness,
 * RGB565, full brightness; no manufacturer page settings */
static const struct step co5300_ws[] = {
	{0x11, 0, {0}}, {0xC4, 1, {0x80}}, {0x53, 1, {0x20}}, {0x63, 1, {0xFF}},
	{0x3A, 1, {0x55}}, {0x51, 1, {0xFF}},
};

/* the chip's sequence, with the last brightness in place of full; out_ms after
 * sleep out */
static int start(struct w1_amoled *a, uint32_t out_ms)
{
	const struct step *seq = a->chip == W1_AMOLED_SH8601 ? sh8601
				 : a->chip == W1_AMOLED_CO5300_WS ? co5300_ws : co5300;
	size_t n = a->chip == W1_AMOLED_SH8601 ? sizeof(sh8601) / sizeof(sh8601[0])
		   : a->chip == W1_AMOLED_CO5300_WS ? sizeof(co5300_ws) / sizeof(co5300_ws[0])
						    : sizeof(co5300) / sizeof(co5300[0]);

	for (size_t i = 0; i < n; i++) {
		int r = seq[i].cmd == 0x51 ? w1_amoled_cmd(a, 0x51, &a->level, 1)
					   : w1_amoled_cmd(a, seq[i].cmd, seq[i].p, seq[i].n);

		if (r) {
			return r;
		}
		if (seq[i].cmd == 0x11) {
			a->ops->sleep_ms(a->ops->ctx, out_ms);
		}
	}
	return 0;
}

int w1_amoled_init(struct w1_amoled *a, const struct w1_amoled_ops *ops,
		   enum w1_amoled_chip chip, uint16_t col0, uint16_t row0)
{
	a->ops = ops;
	a->chip = chip;
	a->level = 0xFF;
	a->col0 = col0;
	a->row0 = row0;
	if (ops->power) {
		ops->power(ops->ctx, true);
		ops->sleep_ms(ops->ctx, 10);
	}
	if (ops->reset) {
		ops->reset(ops->ctx, true);
		ops->sleep_ms(ops->ctx, 10);
		ops->reset(ops->ctx, false);
		ops->sleep_ms(ops->ctx, 120);
	}
	return start(a, 120);           /* after sleep out: datasheet 9.2 */
}

int w1_amoled_on(struct w1_amoled *a, bool on)
{
	return w1_amoled_cmd(a, on ? 0x29 : 0x28, NULL, 0);
}

int w1_amoled_brightness(struct w1_amoled *a, uint8_t level)
{
	a->level = level;
	return w1_amoled_cmd(a, 0x51, &level, 1);
}

int w1_amoled_sleep(struct w1_amoled *a, bool sleep)
{
	int r;

	if (!sleep) {
		/* sleep out reloads the driver's defaults (CO5300 datasheet, 11h):
		 * the module's settings again. 60 ms: the maker's own code */
		return start(a, 60);
	}
	r = w1_amoled_cmd(a, 0x10, NULL, 0);
	a->ops->sleep_ms(a->ops->ctx, 5);
	return r;
}

int w1_amoled_write(struct w1_amoled *a, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		    const uint16_t *px, uint16_t pitch)
{
	const uint8_t hdr[4] = {a->single ? OP_CMD : OP_PIXEL, 0x00, 0x2C, 0x00};
	const uint16_t *start = px;     /* the window's first pixel, and the steps */
	ptrdiff_t dcol = 1, drow = pitch;   /* to the next column and row */
	size_t n = 0;
	int r;

	if (w == 0 || h == 0 || (x | y | w | h) & 1 || x + w > W1_AMOLED_WIDTH ||
	    y + h > W1_AMOLED_HEIGHT || pitch < w) {
		return -EINVAL;
	}
	if (a->rot == 90 || a->rot == 270) {
		uint16_t x0 = x, w0 = w;

		if (a->rot == 90) {
			start = px + (size_t)(h - 1) * pitch;
			dcol = -(ptrdiff_t)pitch;
			drow = 1;
			x = (uint16_t)(W1_AMOLED_WIDTH - y - h);
			y = x0;
		} else {
			start = px + (w - 1);
			dcol = pitch;
			drow = -1;
			x = y;
			y = (uint16_t)(W1_AMOLED_HEIGHT - x0 - w);
		}
		w = h;
		h = w0;
	} else if (a->rot == 180) {
		start = px + (size_t)(h - 1) * pitch + (w - 1);
		dcol = -1;
		drow = -(ptrdiff_t)pitch;
		x = (uint16_t)(W1_AMOLED_WIDTH - x - w);
		y = (uint16_t)(W1_AMOLED_HEIGHT - y - h);
	}
	r = cmd4(a, 0x2A, (uint16_t)(a->col0 + x), (uint16_t)(a->col0 + x + w - 1));
	if (r == 0) {
		r = cmd4(a, 0x2B, (uint16_t)(a->row0 + y), (uint16_t)(a->row0 + y + h - 1));
	}
	if (r) {
		return r;
	}
	/* one transaction: the RAMWR header on D0, then every pixel */
	if (a->split) {
		r = a->ops->write1(a->ops->ctx, hdr, sizeof(hdr), false);
		if (r) {
			a->ops->write(a->ops->ctx, a->buf, 0, true);
			return r;
		}
	} else if (a->single) {
		memcpy(a->buf, hdr, sizeof(hdr));
		n = sizeof(hdr);
	} else {
		n = spell(hdr, sizeof(hdr), a->buf);
	}
	for (uint16_t row = 0; row < h; row++) {
		const uint16_t *p = start + (ptrdiff_t)row * drow;

		for (uint16_t col = 0; col < w; col++) {
			uint16_t v = p[(ptrdiff_t)col * dcol];

			a->buf[n++] = (uint8_t)(v >> 8);
			a->buf[n++] = (uint8_t)v;
			if (n == sizeof(a->buf)) {
				r = a->ops->write(a->ops->ctx, a->buf, n, false);
				if (r) {
					a->ops->write(a->ops->ctx, a->buf, 0, true);
					return r;
				}
				n = 0;
			}
		}
	}
	return a->ops->write(a->ops->ctx, a->buf, n, true);
}
