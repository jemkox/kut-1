/*
 * w1_console.c — touch as a game's buttons (w1_console.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_console.h"

#include <stdlib.h>

static uint16_t zone(uint16_t x, uint16_t y)
{
	int dx, dy;

	if (y < 88) {
		return 0;                       /* the exit band */
	}
	if (y > 375) {
		return x < 233 ? W1_BTN_SELECT : W1_BTN_START;
	}
	if (x >= 233) {
		return y < 232 ? W1_BTN_A : W1_BTN_B;
	}
	dx = (int)x - 150;
	dy = (int)y - 232;
	if (abs(dx) < 16 && abs(dy) < 16) {
		return 0;
	}
	if (abs(dx) >= abs(dy)) {
		return dx < 0 ? W1_BTN_LEFT : W1_BTN_RIGHT;
	}
	return dy < 0 ? W1_BTN_UP : W1_BTN_DOWN;
}

bool w1_console_touch(struct w1_console_touch *c, bool down, uint16_t x, uint16_t y,
		      uint32_t now_ms, uint16_t *buttons, bool *exit)
{
	uint16_t b = down ? zone(x, y) : 0;

	*exit = false;
	if (down && y < 88) {
		if (!c->top_held) {
			c->top_held = true;
			c->top_t0 = now_ms;
		} else if (!c->exit_sent && now_ms - c->top_t0 >= W1_CONSOLE_EXIT_MS) {
			c->exit_sent = true;
			*exit = true;
		}
	} else {
		c->top_held = false;
		c->exit_sent = false;
	}
	*buttons = b;
	if (b == c->buttons) {
		return false;
	}
	c->buttons = b;
	return true;
}
