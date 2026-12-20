/*
 * w1_imu.c — ST LSM6DSV16X driver (w1_imu.h).
 * Register map per ST DS13510 (LSM6DSV16X).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_imu.h"

#include <errno.h>
#include <stddef.h>

/* User bank registers */
#define R_FUNC_CFG_ACCESS 0x01 /* [7] EMB_FUNC_REG_ACCESS */
#define R_WHO_AM_I        0x0F /* fixed 0x70 */
#define R_CTRL1           0x10 /* [6:4] OP_MODE_XL, [3:0] ODR_XL */
#define R_CTRL2           0x11 /* [6:4] OP_MODE_G,  [3:0] ODR_G */
#define R_CTRL3           0x12 /* [6] BDU, [2] IF_INC, [0] SW_RESET */
#define R_CTRL6           0x15 /* [3:0] FS_G (0=125, 1=250, 2=500, 3=1000, 4=2000 dps) */
#define R_CTRL8           0x17 /* [1:0] FS_XL (0=2g, 1=4g, 2=8g, 3=16g) */
#define R_OUTX_L_G        0x22 /* 6 bytes: GX, GY, GZ (int16 LE) */
#define R_OUTX_L_A        0x28 /* 6 bytes: AX, AY, AZ (int16 LE) */
#define R_EMB_FUNC_STAT_M 0x35 /* [5] IS_TILT, [3] IS_STEP_DET */
#define R_TAP_SRC         0x46 /* [6] TAP_IA, [5] SINGLE_TAP, [4] DOUBLE_TAP */
#define R_FUNCTIONS_EN    0x50 /* [7] INTERRUPTS_ENABLE */
#define R_TAP_CFG0        0x56 /* [3:1] TAP_X/Y/Z_EN, [0] LIR */
#define R_TAP_CFG1        0x57 /* [4:0] TAP_THS_X */
#define R_TAP_CFG2        0x58 /* [4:0] TAP_THS_Y */
#define R_TAP_THS_6D      0x59 /* [4:0] TAP_THS_Z */
#define R_TAP_DUR         0x5A /* [7:4] DUR, [3:2] QUIET, [1:0] SHOCK */
#define R_WAKE_UP_THS     0x5B /* [7] SINGLE_DOUBLE_TAP */
#define R_MD1_CFG         0x5E /* [3] INT1_DOUBLE_TAP, [1] INT1_EMB_FUNC */

/* Embedded functions bank (FUNC_CFG_ACCESS = 0x80) */
#define E_EMB_FUNC_EN_A   0x04 /* [4] TILT_EN, [3] PEDO_EN */
#define E_EMB_FUNC_INT1   0x0A /* [4] INT1_TILT, [3] INT1_STEP_DETECTOR */
#define E_STEP_COUNTER_L  0x62 /* 2 bytes: uint16 LE */
#define E_EMB_FUNC_SRC    0x64 /* [7] PEDO_RST_STEP */

#define WHO_AM_I_VAL      0x70

/* ODR codes (DS13510 Table 48 / 50): 0x0=off, 0x4=30 Hz, 0x5=60 Hz */
#define ODR_OFF           0x00
#define ODR_30HZ          0x04
#define ODR_60HZ          0x05
/* OP_MODE_XL: 0x0=High-Perf, 0x4=Low-Power 1 (2 mean) */
#define XL_MODE_LP1       0x40
#define XL_MODE_HP        0x00

/* Full-scale settings & sensitivities:
 * FS_XL = ±4 g -> 0.122 mg/LSB (122 ug/LSB)
 * FS_G  = ±500 dps -> 17.50 mdps/LSB (175 / 10 mdps/LSB) */
#define FS_XL_4G          0x01
#define FS_G_500DPS       0x02

static int wr(struct w1_imu *imu, uint8_t reg, uint8_t val)
{
	return imu->ops->write(imu->ops->ctx, reg, val);
}

static int rd(struct w1_imu *imu, uint8_t reg, uint8_t *buf, uint8_t n)
{
	return imu->ops->read(imu->ops->ctx, reg, buf, n);
}

static int rd1(struct w1_imu *imu, uint8_t reg, uint8_t *val)
{
	return rd(imu, reg, val, 1);
}

static int16_t le16s(const uint8_t *b)
{
	return (int16_t)((uint16_t)b[0] | ((uint16_t)b[1] << 8));
}

int w1_imu_set_mode(struct w1_imu *imu, enum w1_imu_mode mode)
{
	uint8_t c1, c2;

	switch (mode) {
	case W1_IMU_SLEEP_WATCH:
		c1 = XL_MODE_LP1 | ODR_30HZ;
		c2 = ODR_OFF;
		break;
	case W1_IMU_ACTIVE:
		c1 = XL_MODE_HP | ODR_60HZ;
		c2 = ODR_60HZ;
		break;
	case W1_IMU_POWER_DOWN:
		c1 = ODR_OFF;
		c2 = ODR_OFF;
		break;
	default:
		return -EINVAL;
	}
	if (wr(imu, R_CTRL1, c1) != 0 || wr(imu, R_CTRL2, c2) != 0) {
		return -EIO;
	}
	imu->mode = mode;
	return 0;
}

int w1_imu_init(struct w1_imu *imu, const struct w1_imu_ops *ops)
{
	uint8_t id = 0, c3 = 0;

	if (!imu || !ops || !ops->write || !ops->read) {
		return -EINVAL;
	}
	imu->ops = ops;
	imu->ready = false;
	imu->steps = 0;

	/* Ensure user register bank */
	if (wr(imu, R_FUNC_CFG_ACCESS, 0x00) != 0) {
		return -EIO;
	}
	if (rd1(imu, R_WHO_AM_I, &id) != 0) {
		return -EIO;
	}
	if (id != WHO_AM_I_VAL) {
		return -ENODEV;
	}

	/* Software reset */
	if (wr(imu, R_CTRL3, 0x01) != 0) {
		return -EIO;
	}
	for (int i = 0; i < 16; i++) {
		if (rd1(imu, R_CTRL3, &c3) != 0) {
			return -EIO;
		}
		if ((c3 & 0x01) == 0) {
			break;
		}
	}
	if (c3 & 0x01) {
		return -ETIMEDOUT;
	}

	/* BDU = 1, IF_INC = 1 */
	if (wr(imu, R_CTRL3, 0x44) != 0) {
		return -EIO;
	}
	/* Full-scale: ±4 g accel, ±500 dps gyro */
	if (wr(imu, R_CTRL8, FS_XL_4G) != 0 || wr(imu, R_CTRL6, FS_G_500DPS) != 0) {
		return -EIO;
	}

	/* Double-tap on Z/Y/X (threshold ~0.75 g @ ±4 g: code 6/32 * 4g) */
	if (wr(imu, R_TAP_CFG0, 0x0E) != 0 ||  /* TAP_X/Y/Z_EN */
	    wr(imu, R_TAP_CFG1, 0x06) != 0 ||  /* TAP_THS_X = 6 */
	    wr(imu, R_TAP_CFG2, 0x06) != 0 ||  /* TAP_THS_Y = 6 */
	    wr(imu, R_TAP_THS_6D, 0x06) != 0 ||/* TAP_THS_Z = 6 */
	    wr(imu, R_TAP_DUR, 0x7F) != 0 ||   /* max double-tap gap, moderate quiet/shock */
	    wr(imu, R_WAKE_UP_THS, 0x80) != 0 || /* enable single + double tap */
	    wr(imu, R_FUNCTIONS_EN, 0x80) != 0) { /* global interrupts enable */
		return -EIO;
	}

	/* Embedded functions bank: enable pedometer + relative wrist tilt, route tilt to INT1 */
	if (wr(imu, R_FUNC_CFG_ACCESS, 0x80) != 0) {
		return -EIO;
	}
	if (wr(imu, E_EMB_FUNC_EN_A, 0x18) != 0 || /* TILT_EN | PEDO_EN */
	    wr(imu, E_EMB_FUNC_INT1, 0x10) != 0) { /* INT1_TILT */
		(void)wr(imu, R_FUNC_CFG_ACCESS, 0x00);
		return -EIO;
	}
	if (wr(imu, R_FUNC_CFG_ACCESS, 0x00) != 0) {
		return -EIO;
	}

	/* Route double-tap and embedded-function (tilt) interrupts to INT1 */
	if (wr(imu, R_MD1_CFG, 0x0A) != 0) {
		return -EIO;
	}

	if (w1_imu_set_mode(imu, W1_IMU_SLEEP_WATCH) != 0) {
		return -EIO;
	}
	imu->ready = true;
	return 0;
}

int w1_imu_read_sample(struct w1_imu *imu, struct w1_imu_sample *out)
{
	uint8_t raw[12];

	if (!imu || !out) {
		return -EINVAL;
	}
	/* OUTX_L_G (0x22..0x27) followed immediately by OUTX_L_A (0x28..0x2D) */
	if (rd(imu, R_OUTX_L_G, raw, sizeof(raw)) != 0) {
		return -EIO;
	}
	out->gx_mdps = ((int32_t)le16s(raw + 0) * 175) / 10;
	out->gy_mdps = ((int32_t)le16s(raw + 2) * 175) / 10;
	out->gz_mdps = ((int32_t)le16s(raw + 4) * 175) / 10;
	out->ax_mg = ((int32_t)le16s(raw + 6) * 122) / 1000;
	out->ay_mg = ((int32_t)le16s(raw + 8) * 122) / 1000;
	out->az_mg = ((int32_t)le16s(raw + 10) * 122) / 1000;
	return 0;
}

int w1_imu_read_steps(struct w1_imu *imu, uint16_t *steps)
{
	uint8_t b[2];
	int r;

	if (!imu || !steps) {
		return -EINVAL;
	}
	if (wr(imu, R_FUNC_CFG_ACCESS, 0x80) != 0) {
		return -EIO;
	}
	r = rd(imu, E_STEP_COUNTER_L, b, 2);
	if (wr(imu, R_FUNC_CFG_ACCESS, 0x00) != 0 || r != 0) {
		return -EIO;
	}
	imu->steps = (uint16_t)b[0] | ((uint16_t)b[1] << 8);
	*steps = imu->steps;
	return 0;
}

int w1_imu_reset_steps(struct w1_imu *imu)
{
	uint8_t src = 0;
	int r;

	if (!imu) {
		return -EINVAL;
	}
	if (wr(imu, R_FUNC_CFG_ACCESS, 0x80) != 0) {
		return -EIO;
	}
	r = rd1(imu, E_EMB_FUNC_SRC, &src);
	if (r == 0) {
		r = wr(imu, E_EMB_FUNC_SRC, (uint8_t)(src | 0x80));
	}
	if (wr(imu, R_FUNC_CFG_ACCESS, 0x00) != 0 || r != 0) {
		return -EIO;
	}
	imu->steps = 0;
	return 0;
}

int w1_imu_poll_events(struct w1_imu *imu, uint8_t *events)
{
	uint8_t tap = 0, emb = 0, ev = 0;

	if (!imu || !events) {
		return -EINVAL;
	}
	if (rd1(imu, R_TAP_SRC, &tap) != 0 || rd1(imu, R_EMB_FUNC_STAT_M, &emb) != 0) {
		return -EIO;
	}
	if (tap & 0x10) {
		ev |= W1_IMU_EVT_DOUBLE_TAP;
	}
	if (tap & 0x20) {
		ev |= W1_IMU_EVT_SINGLE_TAP;
	}
	if (emb & 0x20) {
		ev |= W1_IMU_EVT_TILT;
	}
	if (emb & 0x08) {
		ev |= W1_IMU_EVT_STEP;
	}
	*events = ev;
	return 0;
}
