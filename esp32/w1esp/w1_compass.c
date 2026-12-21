/*
 * w1_compass.c — Bosch BMM150 driver with factory trim compensation.
 * Register map & compensation formulas per Bosch BST-BMM150-DS001.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_compass.h"

#include <errno.h>
#include <math.h>
#include <stddef.h>

#define R_CHIP_ID       0x40 /* 0x32 (only readable when POWER_CONTROL.0 = 1) */
#define R_DATA_X_LSB    0x42 /* 8 bytes: X(13b), Y(13b), Z(15b), RHALL(14b)+DRDY */
#define R_POWER_CTRL    0x4B /* [0] power_ctl, [7]/[1] soft reset */
#define R_OP_MODE       0x4C /* [5:3] ODR (0=10 Hz), [2:1] OpMode (0=norm, 1=forced, 3=sleep) */
#define R_REP_XY        0x51 /* nXY = 1 + 2 * reg */
#define R_REP_Z         0x52 /* nZ  = 1 + reg */

/* Factory trim NVM registers */
#define R_DIG_X1        0x5D
#define R_DIG_Z4_LSB    0x62
#define R_DIG_Z2_LSB    0x68

#define CHIP_ID_VAL     0x32
#define XY_OVERFLOW_RAW (-4096)
#define Z_OVERFLOW_RAW  (-16384)
#define COMP_OVERFLOW   (-32768)

#define RAD_TO_DEG      57.295779513082320876f

static int wr(struct w1_compass *m, uint8_t reg, uint8_t val)
{
	return m->ops->write(m->ops->ctx, reg, val);
}

static int rd(struct w1_compass *m, uint8_t reg, uint8_t *buf, uint8_t n)
{
	return m->ops->read(m->ops->ctx, reg, buf, n);
}

static uint16_t le16u(const uint8_t *b)
{
	return (uint16_t)b[0] | ((uint16_t)b[1] << 8);
}

static int16_t le16s(const uint8_t *b)
{
	return (int16_t)le16u(b);
}

static int load_trim(struct w1_compass *m)
{
	uint8_t t1[2], t2[4], t3[10];

	if (rd(m, R_DIG_X1, t1, sizeof(t1)) != 0 ||
	    rd(m, R_DIG_Z4_LSB, t2, sizeof(t2)) != 0 ||
	    rd(m, R_DIG_Z2_LSB, t3, sizeof(t3)) != 0) {
		return -EIO;
	}
	m->trim.dig_x1 = (int8_t)t1[0];
	m->trim.dig_y1 = (int8_t)t1[1];
	m->trim.dig_z4 = le16s(t2 + 0);
	m->trim.dig_x2 = (int8_t)t2[2];
	m->trim.dig_y2 = (int8_t)t2[3];
	m->trim.dig_z2 = le16s(t3 + 0);
	m->trim.dig_z1 = le16u(t3 + 2);
	m->trim.dig_xyz1 = (uint16_t)(le16u(t3 + 4) & 0x7FFFu);
	m->trim.dig_z3 = le16s(t3 + 6);
	m->trim.dig_xy2 = (int8_t)t3[8];
	m->trim.dig_xy1 = t3[9];
	return 0;
}

/* Bosch fixed-point compensation returning 1/16 uT (so / 16.0f = uT). */
static int16_t comp_xy(int16_t raw, uint16_t rhall, int8_t d1, int8_t d2,
		       const struct w1_compass_trim *t)
{
	uint16_t r = rhall ? rhall : t->dig_xyz1;

	if (raw == XY_OVERFLOW_RAW || r == 0) {
		return COMP_OVERFLOW;
	}
	int32_t c0 = ((int32_t)((uint32_t)t->dig_xyz1 * 16384u / r)) - 16384;
	int32_t c1 = ((int32_t)t->dig_xy2 * ((c0 * c0) / 128)) / 256;
	int32_t c2 = c0 * ((int32_t)t->dig_xy1 * 128);
	int32_t c3 = ((c1 + c2) / 512) + 1048576;
	int32_t c4 = c3 * ((int32_t)d2 + 160);
	int32_t c5 = (c4 / 4096) + 4096;
	int32_t retval = ((int32_t)raw * c5) / 8192 + ((int32_t)d1 * 8);
	return (int16_t)retval;
}

static int16_t comp_z(int16_t raw, uint16_t rhall,
		      const struct w1_compass_trim *t)
{
	if (raw == Z_OVERFLOW_RAW || t->dig_z2 == 0 || t->dig_z1 == 0 ||
	    rhall == 0 || t->dig_xyz1 == 0) {
		return COMP_OVERFLOW;
	}
	int32_t num = (((int32_t)raw - (int32_t)t->dig_z4) * 131072) -
		      ((int32_t)t->dig_z3 * ((int32_t)rhall - (int32_t)t->dig_xyz1));
	int32_t den = ((int32_t)t->dig_z2 +
		       (int32_t)(((int64_t)t->dig_z1 * ((int64_t)rhall * 2)) / 65536)) * 4;
	if (den == 0) {
		return COMP_OVERFLOW;
	}
	int32_t retval = num / den;
	if (retval > 32767) {
		retval = 32767;
	} else if (retval < -32767) {
		retval = -32767;
	}
	return (int16_t)retval;
}

int w1_compass_init(struct w1_compass *m, const struct w1_compass_ops *ops)
{
	uint8_t id = 0;

	if (!m || !ops || !ops->write || !ops->read) {
		return -EINVAL;
	}
	m->ops = ops;
	m->ready = false;

	/* Exit suspend -> sleep so CHIP_ID and NVM trim registers respond (t_w,up = 3.0 ms per BST-BMM150-DS001) */
	if (wr(m, R_POWER_CTRL, 0x01) != 0) {
		return -EIO;
	}
	if (ops->sleep_ms) {
		ops->sleep_ms(ops->ctx, 5u);
	}
	if (rd(m, R_CHIP_ID, &id, 1) != 0) {
		return -EIO;
	}
	if (id != CHIP_ID_VAL) {
		return -ENODEV;
	}
	if (load_trim(m) != 0) {
		return -EIO;
	}
	/* Regular preset: 9 XY reps (reg=4), 15 Z reps (reg=14), sleep mode */
	if (wr(m, R_REP_XY, 0x04) != 0 ||
	    wr(m, R_REP_Z, 0x0E) != 0 ||
	    wr(m, R_OP_MODE, 0x06) != 0) {
		return -EIO;
	}
	m->ready = true;
	return 0;
}

int w1_compass_trigger(struct w1_compass *m)
{
	if (!m) {
		return -EINVAL;
	}
	/* OpMode = 01 (Forced), ODR = 000 */
	return wr(m, R_OP_MODE, 0x02) == 0 ? 0 : -EIO;
}

int w1_compass_set_normal(struct w1_compass *m, bool enable)
{
	if (!m) {
		return -EINVAL;
	}
	/* Normal 10 Hz = 0x00; Sleep = 0x06 */
	return wr(m, R_OP_MODE, enable ? 0x00 : 0x06) == 0 ? 0 : -EIO;
}

int w1_compass_suspend(struct w1_compass *m)
{
	if (!m) {
		return -EINVAL;
	}
	m->ready = false;
	return wr(m, R_POWER_CTRL, 0x00) == 0 ? 0 : -EIO;
}

void w1_compass_set_offset(struct w1_compass *m, float ox, float oy, float oz)
{
	if (!m) {
		return;
	}
	m->hard_iron_x = ox;
	m->hard_iron_y = oy;
	m->hard_iron_z = oz;
}

int w1_compass_read(struct w1_compass *m, struct w1_compass_sample *out)
{
	uint8_t b[8];

	if (!m || !out) {
		return -EINVAL;
	}
	if (rd(m, R_DATA_X_LSB, b, sizeof(b)) != 0) {
		return -EIO;
	}
	if ((b[6] & 0x01) == 0) {
		return -EAGAIN; /* DRDY bit not set */
	}
	/* Sign-extended 13-bit X/Y, 15-bit Z, unsigned 14-bit RHALL */
	int16_t raw_x = (int16_t)((int16_t)(((uint16_t)b[1] << 8) | (b[0] & 0xF8u)) / 8);
	int16_t raw_y = (int16_t)((int16_t)(((uint16_t)b[3] << 8) | (b[2] & 0xF8u)) / 8);
	int16_t raw_z = (int16_t)((int16_t)(((uint16_t)b[5] << 8) | (b[4] & 0xFEu)) / 2);
	uint16_t rhall = (uint16_t)(((uint16_t)b[7] << 6) | (b[6] >> 2));

	int16_t cx = comp_xy(raw_x, rhall, m->trim.dig_x1, m->trim.dig_x2, &m->trim);
	int16_t cy = comp_xy(raw_y, rhall, m->trim.dig_y1, m->trim.dig_y2, &m->trim);
	int16_t cz = comp_z(raw_z, rhall, &m->trim);

	out->rhall = rhall;
	out->overflow = (cx == COMP_OVERFLOW || cy == COMP_OVERFLOW || cz == COMP_OVERFLOW);
	out->x_ut = ((float)cx / 16.0f) - m->hard_iron_x;
	out->y_ut = ((float)cy / 16.0f) - m->hard_iron_y;
	out->z_ut = ((float)cz / 16.0f) - m->hard_iron_z;
	return 0;
}

float w1_compass_heading_deg(const struct w1_compass_sample *s)
{
	float deg = atan2f(s->x_ut, s->y_ut) * RAD_TO_DEG;

	if (deg < 0.0f) {
		deg += 360.0f;
	}
	return deg;
}
