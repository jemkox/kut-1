/*
 * w1_console.h — touch on the round panel as a game's buttons while a
 * console image runs (contract §13.5: BUTTONS; the ESP32 does all input
 * mapping), and the gesture that leaves the game. Plain C, panel pixels in.
 *
 * The game fills columns 72-391, rows 88-375 (2x); the zones lie over it and
 * the edges around it, one finger at a time (the touch chip reports one):
 *   - left half: the D-pad, the direction from (150, 232) to the finger
 *     (a 16 px dead zone in the middle)
 *   - right half: A above row 232, B below
 *   - the band under the game (rows 376+): Select on the left, Start on the
 *     right
 *   - the band over the game (rows 0-87): held W1_CONSOLE_EXIT_MS, the game
 *     ends (no button while it is held there)
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_CONSOLE_H
#define W1_CONSOLE_H

#include <stdbool.h>
#include <stdint.h>

#define W1_CONSOLE_EXIT_MS 1500

/* BUTTONS bits (§10.4) */
enum {
	W1_BTN_UP = 1u << 0, W1_BTN_DOWN = 1u << 1, W1_BTN_LEFT = 1u << 2, W1_BTN_RIGHT = 1u << 3,
	W1_BTN_A = 1u << 4, W1_BTN_B = 1u << 5, W1_BTN_START = 1u << 10, W1_BTN_SELECT = 1u << 11,
};

struct w1_console_touch {
	uint16_t buttons;         /* what was last reported */
	bool top_held, exit_sent;
	uint32_t top_t0;
};

/* one touch sample (down = a finger on the panel at x, y). Returns true when
 * *buttons changed (send BUTTONS); *exit is set once when the exit gesture
 * completes. */
bool w1_console_touch(struct w1_console_touch *c, bool down, uint16_t x, uint16_t y,
		      uint32_t now_ms, uint16_t *buttons, bool *exit);

#endif
