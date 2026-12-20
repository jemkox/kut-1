/*
 * w1_crown.c — the TMAG5273A1 crown sensor (w1_crown.h).
 * Registers: TI SLYS045C, section 8.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_crown.h"

#include <errno.h>
#include <math.h>
#include <stddef.h>

#define R_DEVICE_CONFIG_1 0x00
#define R_DEVICE_CONFIG_2 0x01
#define R_SENSOR_CONFIG_1 0x02
#define R_SENSOR_CONFIG_2 0x03
#define R_Y_THR           0x05
#define R_Z_THR           0x06
#define R_INT_CONFIG_1    0x08
#define R_DEVICE_ID       0x0D   /* [1:0] VER: 1 = +-40/80 mT (A1) */
#define R_MFR_LSB         0x0E   /* 0x49 */
#define R_MFR_MSB         0x0F   /* 0x54: "TI" */
#define R_Y_MSB           0x14   /* Y, Z results, then CONV_STATUS */
#define R_CONV_STATUS     0x18   /* [4] POR, write 1 to clear */

/*
 * DEVICE_CONFIG_1 0x30: MAG_TEMPCO 1 (0.12 %/C, NdFeB magnet), CONV_AVG 4
 *   (16x: about 0.8 kSPS for the two axes, less noise on a 2-4 mT field),
 *   standard 3-byte I2C reads, no CRC.
 * SENSOR_CONFIG_1 0x67: MAG_CH_EN 6 (Y and Z: the plane the crown's field
 *   turns in), SLEEPTIME 7 (100 ms between conversions in W&S mode).
 * SENSOR_CONFIG_2 0x00: no on-chip angle (the sensor is off-axis, so the
 *   angle is taken here after the ellipse is learned), +-40 mT on both,
 *   threshold interrupt for a field above the threshold.
 * DEVICE_CONFIG_2 awake 0x12: low-noise mode, continuous conversions;
 *   asleep 0x03: low-current mode, wake-up and sleep. THR_HYST 0 (one
 *   two's-complement threshold per axis; 0 = that axis not compared).
 * INT_CONFIG_1 awake 0x00 (no interrupt); asleep 0x44: THRSLD_INT, latched
 *   until the ESP32 addresses the chip, through the INT pin.
 */
#define CFG1        0x30
#define SENS1       0x67
#define SENS2       0x00
#define CFG2_AWAKE  0x12
#define CFG2_ASLEEP 0x03
#define INT_ASLEEP  0x44

/* a raw code is 40 mT / 32768; a threshold code is 40 mT / 128 = 256 raw */
#define RAW_PER_THR 256
/* both axes must have swung at least this far (0.6 mT) before steps are
 * given out: under that the angle is mostly noise */
#define MIN_SPAN    492
/* a wake threshold at least 0.5 mT past the present field: well above the
 * chip's noise with 16x averaging, which stays on in W&S mode */
#define WAKE_MIN    410

static int wr(struct w1_crown *c, uint8_t reg, uint8_t v)
{
	return c->ops->write(c->ops->ctx, reg, v);
}

static int rd(struct w1_crown *c, uint8_t reg, uint8_t *b, uint8_t n)
{
	return c->ops->read(c->ops->ctx, reg, b, n);
}

static int setup_awake(struct w1_crown *c)
{
	static const uint8_t regs[][2] = {
		{R_DEVICE_CONFIG_1, CFG1}, {R_SENSOR_CONFIG_1, SENS1},
		{R_SENSOR_CONFIG_2, SENS2}, {R_Y_THR, 0}, {R_Z_THR, 0},
		{R_INT_CONFIG_1, 0x00}, {R_DEVICE_CONFIG_2, CFG2_AWAKE},
	};
	uint8_t v;

	for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
		if (wr(c, regs[i][0], regs[i][1]) != 0) {
			return -EIO;
		}
	}
	for (size_t i = 0; i < sizeof(regs) / sizeof(regs[0]); i++) {
		if (rd(c, regs[i][0], &v, 1) != 0) {
			return -EIO;
		}
		if (v != regs[i][1]) {
			return -EINVAL;
		}
	}
	/* clear POR, so a later chip reset shows in CONV_STATUS */
	if (wr(c, R_CONV_STATUS, 0x10) != 0) {
		return -EIO;
	}
	c->asleep = false;
	c->have_angle = false;
	return 0;
}

int w1_crown_init(struct w1_crown *c, const struct w1_crown_ops *ops)
{
	uint8_t id[3];
	int r;

	c->ops = ops;
	c->ready = false;
	c->ymin = c->zmin = INT16_MAX;
	c->ymax = c->zmax = INT16_MIN;
	c->acc_deg = 0;
	if (rd(c, R_DEVICE_ID, id, 3) != 0) {
		return -EIO;
	}
	if (id[1] != 0x49 || id[2] != 0x54 || (id[0] & 3) != 1) {
		return -ENODEV;
	}
	r = setup_awake(c);
	c->ready = r == 0;
	return r;
}

bool w1_crown_calibrated(const struct w1_crown *c)
{
	return c->ymax - c->ymin >= MIN_SPAN && c->zmax - c->zmin >= MIN_SPAN;
}

/* the pair normalised to the learned ellipse: about -1..1 each */
static void norm(const struct w1_crown *c, int16_t y, int16_t z, float *yn, float *zn)
{
	*yn = (2.0f * y - c->ymax - c->ymin) / (float)(c->ymax - c->ymin);
	*zn = (2.0f * z - c->zmax - c->zmin) / (float)(c->zmax - c->zmin);
}

int w1_crown_poll(struct w1_crown *c, int *steps)
{
	uint8_t b[5];
	int16_t y, z;
	float yn, zn, deg, d;

	*steps = 0;
	if (rd(c, R_Y_MSB, b, 5) != 0) {
		return -EIO;
	}
	if (b[4] & 0x10) {
		/* power-on reset: settings gone; the learned ellipse still holds */
		int r = setup_awake(c);

		c->ready = r == 0;
		return r == 0 ? 0 : -EIO;
	}
	y = (int16_t)((uint16_t)b[0] << 8 | b[1]);
	z = (int16_t)((uint16_t)b[2] << 8 | b[3]);
	c->y = y;
	c->z = z;
	if (w1_crown_calibrated(c)) {
		norm(c, y, z, &yn, &zn);
		/* far outside the ellipse: another magnet (charger, speaker) is
		 * near; neither learn from it nor turn on it */
		if (yn * yn + zn * zn > 4.0f) {
			c->have_angle = false;
			return 0;
		}
	}
	if (y < c->ymin) c->ymin = y;
	if (y > c->ymax) c->ymax = y;
	if (z < c->zmin) c->zmin = z;
	if (z > c->zmax) c->zmax = z;
	if (!w1_crown_calibrated(c)) {
		return 0;
	}
	norm(c, y, z, &yn, &zn);
	deg = atan2f(zn, yn) * (180.0f / 3.14159265f);
	if (deg < 0) {
		deg += 360.0f;
	}
	if (c->have_angle) {
		d = deg - c->last_deg;
		if (d > 180.0f) d -= 360.0f;
		if (d < -180.0f) d += 360.0f;
		c->acc_deg += d;
		while (c->acc_deg >= W1_CROWN_DETENT_DEG) {
			c->acc_deg -= W1_CROWN_DETENT_DEG;
			(*steps)++;
		}
		while (c->acc_deg <= -W1_CROWN_DETENT_DEG) {
			c->acc_deg += W1_CROWN_DETENT_DEG;
			(*steps)--;
		}
	}
	c->last_deg = deg;
	c->have_angle = true;
	return 0;
}

int w1_crown_sleep(struct w1_crown *c)
{
	/* the chip compares each axis against its own threshold, in one
	 * direction for both (MAG_THR_DIR). Of the four choices (Y or Z, above
	 * or below) take the one with the most room left in the learned swing
	 * and put the threshold an eighth of the way in (at least 0.5 mT past the
	 * present field), so a short turn that way crosses it */
	const int16_t v[2] = {c->y, c->z};
	const int16_t lo[2] = {c->ymin, c->zmin}, hi[2] = {c->ymax, c->zmax};
	int best = -1, best_room = 0, code = 0;
	bool below = false;

	for (int i = 0; i < 4; i++) {
		int ax = i >> 1, dn = i & 1;
		int room = w1_crown_calibrated(c) ? (dn ? v[ax] - lo[ax] : hi[ax] - v[ax])
						  : RAW_PER_THR * 3;
		int m = room / 8 > WAKE_MIN ? room / 8 : WAKE_MIN;
		int t = dn ? v[ax] - m : v[ax] + m;
		/* to a whole code, rounded away from the present field */
		int k = dn ? (t >= 0 ? t / RAW_PER_THR : -((-t + RAW_PER_THR - 1) / RAW_PER_THR))
			   : (t >= 0 ? (t + RAW_PER_THR - 1) / RAW_PER_THR : -(-t / RAW_PER_THR));

		if (!dn && k * RAW_PER_THR <= v[ax]) k++;
		if (dn && k * RAW_PER_THR >= v[ax]) k--;
		if (k == 0) k = dn ? -1 : 1;    /* 0 turns the comparison off */
		if (k > 127 || k < -128) continue;
		/* the threshold must lie inside the swing, or no turn reaches it */
		if (w1_crown_calibrated(c) && (dn ? k * RAW_PER_THR < lo[ax] : k * RAW_PER_THR > hi[ax])) {
			continue;
		}
		if (room > best_room) {
			best_room = room;
			best = ax;
			below = dn;
			code = k;
		}
	}
	if (best < 0) {
		return -EINVAL;                 /* field too weak to arm a wake */
	}
	if (wr(c, R_DEVICE_CONFIG_2, 0x00) != 0 ||          /* standby while set up */
	    wr(c, R_SENSOR_CONFIG_2, (uint8_t)(SENS2 | (below ? 0x20 : 0))) != 0 ||
	    wr(c, best == 0 ? R_Y_THR : R_Z_THR, (uint8_t)(int8_t)code) != 0 ||
	    wr(c, best == 0 ? R_Z_THR : R_Y_THR, 0) != 0 ||
	    wr(c, R_INT_CONFIG_1, INT_ASLEEP) != 0 ||
	    wr(c, R_DEVICE_CONFIG_2, CFG2_ASLEEP) != 0) {
		return -EIO;
	}
	c->asleep = true;
	return 0;
}

int w1_crown_wake(struct w1_crown *c)
{
	/* the turn that woke the watch is not given out as steps */
	c->acc_deg = 0;
	return setup_awake(c) == 0 ? 0 : -EIO;
}
