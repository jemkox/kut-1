/*
 * w1_magcal.h — takes the crown's magnet out of the compass reading.
 *
 * The magnet on the crown's axle puts 200-330 uT on the compass (U606), five
 * times the earth's field, and that field turns with the crown, so one fixed
 * offset cannot remove it. The crown's own Hall sensor (U603) sees the same
 * magnet much more strongly. Both fields are linear in the direction the
 * magnet points, so the part at the compass is K times the part at the Hall
 * sensor, with K a fixed 3x2 matrix for one assembled watch.
 *
 * Two steps, once per watch, kept in flash:
 *  1. the watch lies still, the crown is turned a full turn or more: K by
 *     least squares (the earth's field and the rest are a constant there);
 *  2. the crown is left alone, the watch is turned in every direction: the
 *     fixed offset (haptic motor, speaker, coil) as the centre of a sphere.
 *
 * The Hall sensor also sees the earth's field, on two of the compass's axes;
 * w1_magcal_apply solves for that instead of ignoring it.
 *
 * Plain C, tested on the PC against a dipole model of the A10 case
 * (tests/esp32/test_magcal.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_MAGCAL_H
#define W1_MAGCAL_H

#include <stdbool.h>
#include <stdint.h>

#define W1_MAGCAL_VER 1

/* kept in flash as is ("w1/mag") */
struct w1_magcal {
	uint8_t ver;            /* W1_MAGCAL_VER, else not used */
	uint8_t have_k;         /* step 1 done */
	uint8_t have_c;         /* step 2 done (after step 1) */
	uint8_t rsv;
	float k[3][2];          /* uT at the compass (x, y, z) per uT at the Hall sensor (Y, Z) */
	float c[3];             /* the fixed offset, uT */
	float field_ut;         /* the earth's field step 2 found, uT */
};

/* sums for either step; about 250 bytes, not on a small stack */
struct w1_magfit {
	uint32_t n;
	float b0[3], h0[2];     /* the first sample: the sums are about it */
	double s[5];            /* sum of the inputs */
	double q[5][5];         /* sum of their products */
	double r2, xr2[3], r4;  /* sphere: |x|^2, x|x|^2, |x|^4 */
};

/* b: the compass's field; h: the Hall sensor's Y and Z; e: the earth's field
 * (or, with no step done, b as it is). All in uT, in the compass's axes. */
void w1_magcal_apply(const struct w1_magcal *cal, const float b[3], const float h[2], float e[3]);

void w1_magfit_reset(struct w1_magfit *f);

/* step 1. solve: 0; -ENODATA (under 30 samples, or the crown was not turned
 * far enough); -ERANGE (it does not fit: the watch moved). *rms_ut: what is
 * left on the worst axis. On 0 the calibration needs step 2 again. */
void w1_magfit_crown_add(struct w1_magfit *f, const float b[3], const float h[2]);
int w1_magfit_crown_solve(const struct w1_magfit *f, struct w1_magcal *cal, float *rms_ut);

/* step 2, with cal from step 1. solve: 0; -ENODATA (under 60 samples, or
 * the watch was not turned in enough directions); -ERANGE (not a sphere, or
 * not the earth's field: iron or a magnet near) */
void w1_magfit_turn_add(struct w1_magfit *f, const struct w1_magcal *cal, const float b[3],
			const float h[2]);
int w1_magfit_turn_solve(const struct w1_magfit *f, struct w1_magcal *cal, float *rms_ut);

#endif
