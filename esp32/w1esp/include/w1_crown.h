/*
 * w1_crown.h — the turning crown: a TI TMAG5273A1 (U603, I2C 0x35) reading
 * the diametrically magnetised ring on the A10 crown's axle. Plain C over
 * two I2C callbacks, tested on the PC against a register model of the chip
 * with a turning magnet (tests/esp32/test_crown.c).
 *
 * Geometry (A10 / P127): the crown turns about the watch's X axis, so the
 * magnet's field turns in the Y-Z plane. U603 sits about 8.6 mm along that
 * axis and about 2.5 mm off it, so the Y and Z components it sees trace an
 * ellipse with an offset, not a circle; the driver learns the offset and
 * the two amplitudes from the turns themselves (min/max per axis) and takes
 * the angle as atan2 of the normalised pair. The field there is only about
 * 2 to 4 mT (estimate, STATUS.md), against the A1's +-40 mT range, so it
 * runs in the chip's low-noise mode with 16x averaging while awake.
 *
 * Awake: continuous conversions, polled; every W1_CROWN_DETENT_DEG of turn
 * is one step (+ = clockwise seen from the crown's end, TBC on the bench).
 * Pressing: the crown moves in 0.2 mm and the magnet with it, towards the
 * sensor, which makes the whole field about 10 % stronger (0.21 to 0.28 mT in
 * the model). The driver learns the resting strength at 24 angles while the
 * crown turns, and takes a quick rise above it on a crown held still as a
 * push. A crown never turned since its first start does not know its field
 * yet: turn it about five times (kept in flash after that).
 * Asleep: the chip's wake-up and sleep mode (a conversion every 100 ms, a
 * few uA) with one threshold placed a little past the present field, on
 * the axis and side with the most room; in the PC model a turn of 20 to
 * 115 degrees (median about 50) crosses it and pulls INT (HALL_INT_N,
 * through the TCA6416A's P0_3 and EXP_INT_N) low. A press is too small a
 * change for that threshold (0.31 mT a step): it does not wake a sleeping
 * watch, a turn does.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_CROWN_H
#define W1_CROWN_H

#include <stdbool.h>
#include <stdint.h>

#define W1_CROWN_ADDR 0x35
#define W1_CROWN_DETENT_DEG 15          /* 24 steps per turn */

#define W1_CROWN_LONG_MS 600
#define W1_CROWN_BINS 24
#define W1_CROWN_BIN_DEG (360 / W1_CROWN_BINS)

enum w1_crown_ev {
	W1_CROWN_NONE = 0,
	W1_CROWN_DOWN,                  /* just pushed: give the click */
	W1_CROWN_SHORT,                 /* let go before W1_CROWN_LONG_MS */
	W1_CROWN_LONG,                  /* still held at W1_CROWN_LONG_MS */
};

/* what the turns taught, raw codes; saved in flash */
struct w1_crown_cal {
	int16_t xmin, xmax, ymin, ymax, zmin, zmax;
	int16_t rest[W1_CROWN_BINS];    /* resting strength per angle */
};

struct w1_crown_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);              /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n);   /* auto-increment */
};

struct w1_crown {
	const struct w1_crown_ops *ops;
	bool ready, asleep;
	bool have_angle;
	struct w1_crown_cal cal;
	float last_deg;                 /* last angle, 0..360 */
	float acc_deg;                  /* turn not yet given out as steps */
	int16_t y, z;                   /* last raw field */
	/* pressing */
	uint32_t bins;                  /* angles whose resting strength is known */
	int grown;                      /* how far the ellipse widened since */
	bool learned;                   /* a new calibration to save */
	bool s_ok, s_prev_ok, e_prev_ok, have_ref, moving;
	bool down, cancelled, long_sent;
	float s, e_prev, ref, peak;     /* strength now; the resting level; the push */
	float turned;                   /* degrees since the last move or push */
	uint32_t move_t, settle_t, down_t;
	int settle_n, high, low, far_n, learn_n;
};

/* 0, -EIO (no answer), -ENODEV (not a TMAG5273A1) */
int w1_crown_init(struct w1_crown *c, const struct w1_crown_ops *ops);
/* awake: *steps = detents turned since the last poll (signed); re-inits the
 * chip after a power-on reset. 0 or -EIO */
int w1_crown_poll(struct w1_crown *c, int *steps);
/* right after each good w1_crown_poll: is the crown pushed? */
enum w1_crown_ev w1_crown_press(struct w1_crown *c, uint32_t now_ms);
/* after init: the saved calibration (all zero = none) */
void w1_crown_load(struct w1_crown *c, const struct w1_crown_cal *cal);
/* true once per learning: *cal is worth saving */
bool w1_crown_learned(struct w1_crown *c, struct w1_crown_cal *cal);
/* the field at the sensor now, uT, for the compass (w1_magcal.h); leaves the
 * turning alone. 0, -EIO, -EAGAIN (just reset), -ENODEV */
int w1_crown_field(struct w1_crown *c, float *y_ut, float *z_ut);
/* true once the magnet has been seen turning through a usable field */
bool w1_crown_calibrated(const struct w1_crown *c);
/* screen off: arm the wake-on-turn interrupt (INT latched low until read) */
int w1_crown_sleep(struct w1_crown *c);
/* screen on: continuous conversions again, INT released */
int w1_crown_wake(struct w1_crown *c);

#endif
