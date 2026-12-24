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
 * Asleep: the chip's wake-up and sleep mode (a conversion every 100 ms, a
 * few uA) with one threshold placed a little past the present field, on
 * the axis and side with the most room; in the PC model a turn of 20 to
 * 115 degrees (median about 50) crosses it and pulls INT (HALL_INT_N,
 * through the TCA6416A's P0_3 and EXP_INT_N) low.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_CROWN_H
#define W1_CROWN_H

#include <stdbool.h>
#include <stdint.h>

#define W1_CROWN_ADDR 0x35
#define W1_CROWN_DETENT_DEG 15          /* 24 steps per turn */

struct w1_crown_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);              /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n);   /* auto-increment */
};

struct w1_crown {
	const struct w1_crown_ops *ops;
	bool ready, asleep;
	bool have_angle;
	int16_t ymin, ymax, zmin, zmax; /* learned field extremes, raw codes */
	float last_deg;                 /* last angle, 0..360 */
	float acc_deg;                  /* turn not yet given out as steps */
	int16_t y, z;                   /* last raw field */
};

/* 0, -EIO (no answer), -ENODEV (not a TMAG5273A1) */
int w1_crown_init(struct w1_crown *c, const struct w1_crown_ops *ops);
/* awake: *steps = detents turned since the last poll (signed); re-inits the
 * chip after a power-on reset. 0 or -EIO */
int w1_crown_poll(struct w1_crown *c, int *steps);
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
