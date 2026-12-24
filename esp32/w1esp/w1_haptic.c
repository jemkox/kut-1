/*
 * w1_haptic.c — the DRV2605L and its LRA (w1_haptic.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_haptic.h"

#include <errno.h>

/* registers (DRV2605L datasheet, section 8) */
#define R_STATUS     0x00   /* [7:5] device ID (7 = DRV2605L), [3] DIAG_RESULT, [0] OC_DETECT */
#define R_MODE       0x01   /* [7] DEV_RESET, [6] STANDBY, [2:0] MODE */
#define R_LIBRARY    0x03
#define R_WAVESEQ1   0x04   /* 0x04-0x0B: effect IDs, 0 ends; bit 7 = a wait of n x 10 ms */
#define R_GO         0x0C
#define R_RATED      0x16
#define R_OD_CLAMP   0x17
#define R_CAL_COMP   0x18
#define R_CAL_BEMF   0x19
#define R_FEEDBACK   0x1A   /* [7] N_ERM_LRA, [6:4] brake, [3:2] loop gain, [1:0] BEMF gain */
#define R_CONTROL1   0x1B   /* [7] STARTUP_BOOST, [4:0] DRIVE_TIME */
#define R_CONTROL2   0x1C
#define R_CONTROL3   0x1D
#define R_CONTROL4   0x1E   /* [5:4] AUTO_CAL_TIME */

#define MODE_INTERNAL 0x00
#define MODE_AUTOCAL  0x07
#define MODE_STANDBY  0x40
#define MODE_RESET    0x80
#define LIB_LRA       6
#define ID_DRV2605L   7

/*
 * A 6 x 2.5 mm coin LRA (INEED LRA0625 / Vybronics VG0625002U class): 0.7
 * Vrms rated, 0.1-0.75 Vrms operating, 260 Hz. With the default 300 us
 * sample time:
 *   RATED_VOLTAGE = V_rms x sqrt(1 - (4 x 300 us + 300 us) x f) / 20.58 mV
 *                 = 0.7 x sqrt(1 - 0.0015 x 260) / 0.02058          = 27
 *   OD_CLAMP      = V_max / (21.32 mV x sqrt(1 - 800 us x f))
 *                 = 0.75 / (0.02132 x sqrt(1 - 0.208))              = 39
 *   DRIVE_TIME    = (half a period - 0.5 ms) / 0.1 ms
 *                 = (1.923 - 0.5) / 0.1                             = 14
 * Check them against the real part at bring-up: auto-calibration fails
 * (DIAG_RESULT) if they are far off.
 */
const struct w1_haptic_lra w1_haptic_lra0625 = {
	.rated_voltage = 27, .od_clamp = 39, .drive_time = 14,
};

/*
 * Vybronics VG0415001W-240H (A10's 4.0 x 1.5 mm coin LRA): 0.40 Vrms rated,
 * 0.1-0.42 Vrms operating, 240 Hz. With the default 300 us sample time:
 *   RATED_VOLTAGE = 0.40 x sqrt(1 - 0.0015 x 240) / 0.02058 = 15.55 -> 16
 *   OD_CLAMP      = 0.42 / (0.02132 x sqrt(1 - 0.0008 x 240)) = 21.92 -> 22
 *   DRIVE_TIME    = (2.083 - 0.5) / 0.1                      = 15.83 -> 16
 */
const struct w1_haptic_lra w1_haptic_vg0415 = {
	.rated_voltage = 16, .od_clamp = 22, .drive_time = 16,
};

static int wr(struct w1_haptic *h, uint8_t reg, uint8_t v)
{
	return h->ops->write(h->ops->ctx, reg, v);
}

static int rd(struct w1_haptic *h, uint8_t reg, uint8_t *v)
{
	return h->ops->read(h->ops->ctx, reg, v);
}

/* wait for GO to clear; 0, or -ETIMEDOUT after ms */
static int wait_go(struct w1_haptic *h, uint32_t ms)
{
	uint8_t go = 1;

	for (uint32_t t = 0; t < ms; t += 10) {
		if (rd(h, R_GO, &go) != 0) {
			return -EIO;
		}
		if (!(go & 1)) {
			return 0;
		}
		h->ops->sleep_ms(h->ops->ctx, 10);
	}
	return -ETIMEDOUT;
}

int w1_haptic_init(struct w1_haptic *h, const struct w1_haptic_ops *ops,
		   const struct w1_haptic_lra *lra)
{
	uint8_t st = 0, fb = 0;

	h->ops = ops;
	h->ready = false;
	h->active = false;
	h->left = 0;
	h->forever = false;
	if (wr(h, R_MODE, MODE_RESET) != 0) {
		return -EIO;
	}
	h->ops->sleep_ms(h->ops->ctx, 2);
	if (rd(h, R_STATUS, &st) != 0 || (st >> 5) != ID_DRV2605L) {
		return -EIO;
	}
	/* auto-calibration for the LRA (datasheet 8.5.6) */
	if (wr(h, R_MODE, MODE_AUTOCAL) != 0 ||
	    wr(h, R_FEEDBACK, 0x80 | 2 << 4 | 1 << 2 | 2) != 0 ||   /* LRA, brake x3, gain */
	    wr(h, R_RATED, lra->rated_voltage) != 0 ||
	    wr(h, R_OD_CLAMP, lra->od_clamp) != 0 ||
	    wr(h, R_CONTROL1, 0x80 | (lra->drive_time & 0x1F)) != 0 ||
	    wr(h, R_CONTROL4, 2 << 4) != 0 ||                       /* 500-700 ms */
	    wr(h, R_GO, 1) != 0) {
		return -EIO;
	}
	if (wait_go(h, 2000) != 0 || rd(h, R_STATUS, &st) != 0) {
		return -EIO;
	}
	if (st & 0x08) {
		wr(h, R_MODE, MODE_STANDBY);
		return -EAGAIN;
	}
	rd(h, R_CAL_COMP, &h->cal_comp);
	rd(h, R_CAL_BEMF, &h->cal_bemf);
	rd(h, R_FEEDBACK, &fb);
	h->bemf_gain = fb & 3;
	/* the LRA library, internal trigger, then standby until an effect */
	if (wr(h, R_LIBRARY, LIB_LRA) != 0 || wr(h, R_MODE, MODE_STANDBY | MODE_INTERNAL) != 0) {
		return -EIO;
	}
	h->ready = true;
	return 0;
}

/* up to four plays of the effect in one sequence: fx, 100 ms, fx, ...;
 * a later group starts with the 100 ms gap */
static int start(struct w1_haptic *h, bool first)
{
	uint8_t n = h->left > 4 ? 4 : h->left, r = R_WAVESEQ1;

	if (!first && n == 4) {
		n = 3;                  /* room for the leading gap */
	}
	if (wr(h, R_MODE, MODE_INTERNAL) != 0) {
		return -EIO;
	}
	for (uint8_t i = 0; i < n; i++) {
		if ((i || !first) && wr(h, r++, 0x80 | 10) != 0) {   /* wait 10 x 10 ms */
			return -EIO;
		}
		if (wr(h, r++, h->effect) != 0) {
			return -EIO;
		}
	}
	if (r <= R_WAVESEQ1 + 7 && wr(h, r, 0) != 0) {
		return -EIO;
	}
	if (!h->forever) {
		h->left -= n;
	}
	return wr(h, R_GO, 1);
}

int w1_haptic_play(struct w1_haptic *h, uint8_t effect, uint8_t repeat)
{
	if (!h->ready) {
		return -EIO;
	}
	if (effect < 1 || effect > 123) {
		return -EINVAL;
	}
	if (w1_haptic_busy(h)) {
		wr(h, R_GO, 0);
	}
	h->effect = effect;
	h->forever = repeat == W1_HAPTIC_FOREVER;
	h->left = (uint8_t)(h->forever ? 4 : repeat + 1);
	int r = start(h, true);
	h->active = (r == 0);
	return r;
}

int w1_haptic_stop(struct w1_haptic *h)
{
	if (!h->ready) {
		return -EIO;
	}
	h->left = 0;
	h->forever = false;
	h->active = false;
	if (wr(h, R_GO, 0) != 0) {
		return -EIO;
	}
	return wr(h, R_MODE, MODE_STANDBY | MODE_INTERNAL);
}

bool w1_haptic_busy(struct w1_haptic *h)
{
	uint8_t go = 0;

	return h->ready && h->active && (h->left > 0 || (rd(h, R_GO, &go) == 0 && (go & 1)));
}

void w1_haptic_poll(struct w1_haptic *h)
{
	uint8_t go = 0, mode = 0;

	if (!h->ready || !h->active || rd(h, R_GO, &go) != 0 || (go & 1)) {
		return;
	}
	if (h->left) {
		start(h, false);
	} else {
		if (rd(h, R_MODE, &mode) == 0 && !(mode & MODE_STANDBY)) {
			wr(h, R_MODE, MODE_STANDBY | MODE_INTERNAL);
		}
		h->active = false;
	}
}
