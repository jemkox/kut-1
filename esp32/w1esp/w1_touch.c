/*
 * w1_touch.c — CST820 reports to TOUCH_EVENTs (w1_touch.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_touch.h"
#include "w1proto.h"

#include <stdlib.h>

bool w1_touch_parse(const uint8_t r[W1_TOUCH_REPORT_LEN], uint8_t *fingers, uint16_t *x,
		    uint16_t *y)
{
	/* Hynitron layout: [2] fingers, then per point [3] event<<6 | x[11:8],
	 * [4] x[7:0], [5] id<<4 | y[11:8], [6] y[7:0] */
	*fingers = r[2] & 0x0F;
	*x = (uint16_t)((r[3] & 0x0F) << 8 | r[4]);
	*y = (uint16_t)((r[5] & 0x0F) << 8 | r[6]);
	return *fingers <= 2 && *x < 466 && *y < 466;
}

bool w1_touch_parse_chsc6540(const uint8_t r[W1_TOUCH_CHSC_LEN], uint8_t *fingers, uint16_t *x,
			     uint16_t *y)
{
	/* CHSC6540 (0x2E) 7-byte read from reg 0x02:
	 * [2] fingers (0xFF on idle bus quirk), [3] x_h, [4] x_l, [5] y_h, [6] y_l */
	if (r[2] == 0xFFu) {
		*fingers = 0;
		*x = 0;
		*y = 0;
		return true;
	}
	*fingers = r[2] & 0x0Fu;
	*x = (uint16_t)(((r[3] & 0x0Fu) << 8) | r[4]);
	*y = (uint16_t)(((r[5] & 0x0Fu) << 8) | r[6]);
	return *fingers <= 2 && *x < 466 && *y < 466;
}

void w1_touch_turn(uint16_t rot, uint16_t *x, uint16_t *y)
{
	uint16_t px = *x, py = *y;

	switch (rot) {
	case 90:
		*x = py;
		*y = 465u - px;
		break;
	case 180:
		*x = 465u - px;
		*y = 465u - py;
		break;
	case 270:
		*x = 465u - py;
		*y = px;
		break;
	default:
		break;
	}
}

static struct w1_touch_event ev_at(uint8_t event, uint16_t x, uint16_t y, uint32_t t)
{
	struct w1_touch_event e = {event, (uint8_t)(x / 2), (uint8_t)(y / 2), t};

	return e;
}

int w1_touch_sample(struct w1_touch *t, bool pressed, uint16_t x, uint16_t y, uint32_t now_ms,
		    struct w1_touch_event ev[2])
{
	int n = 0;

	if (pressed && !t->down) {
		t->down = true;
		t->long_sent = false;
		t->x0 = t->x = t->mx = x;
		t->y0 = t->y = t->my = y;
		t->t0 = t->tm = now_ms;
		ev[n++] = ev_at(W1_TOUCH_DOWN, x, y, now_ms);
	} else if (pressed) {
		t->x = x;
		t->y = y;
		if ((abs(x - t->mx) >= W1_TOUCH_MOVE_PX || abs(y - t->my) >= W1_TOUCH_MOVE_PX) &&
		    now_ms - t->tm >= W1_TOUCH_MOVE_MS) {
			t->mx = x;
			t->my = y;
			t->tm = now_ms;
			ev[n++] = ev_at(W1_TOUCH_MOVE, x, y, now_ms);
		}
		if (!t->long_sent && now_ms - t->t0 >= W1_TOUCH_LONG_MS &&
		    abs(x - t->x0) < W1_TOUCH_LONG_PX && abs(y - t->y0) < W1_TOUCH_LONG_PX) {
			t->long_sent = true;
			ev[n++] = ev_at(W1_TOUCH_LONG, x, y, now_ms);
		}
	} else if (t->down) {
		int dx = t->x - t->x0, dy = t->y - t->y0;

		t->down = false;
		ev[n++] = ev_at(W1_TOUCH_UP, t->x, t->y, now_ms);
		if (!t->long_sent && now_ms - t->t0 < W1_TOUCH_SWIPE_MS &&
		    (abs(dx) >= W1_TOUCH_SWIPE_PX || abs(dy) >= W1_TOUCH_SWIPE_PX)) {
			uint8_t s = abs(dx) > abs(dy) ? (dx < 0 ? W1_SWIPE_LEFT : W1_SWIPE_RIGHT)
						      : (dy < 0 ? W1_SWIPE_UP : W1_SWIPE_DOWN);

			ev[n++] = ev_at(s, t->x0, t->y0, now_ms);
		}
	}
	return n;
}

void w1_touch_payload(const struct w1_touch_event *ev, uint8_t p[7])
{
	p[0] = ev->event;
	p[1] = ev->x;
	p[2] = ev->y;
	w1_put32(p + 3, ev->t_ms);
}
