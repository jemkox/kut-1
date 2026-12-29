/*
 * w1_crown.c — the TMAG5273A1 crown sensor (w1_crown.h).
 * Registers: TI SLYS045C, section 8.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_crown.h"

#include <errno.h>
#include <math.h>
#include <stddef.h>
#include <stdlib.h>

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
#define R_X_MSB           0x12   /* X, Y, Z results, then CONV_STATUS */
#define R_Y_MSB           0x14
#define R_CONV_STATUS     0x18   /* [4] POR, write 1 to clear */

/*
 * DEVICE_CONFIG_1 0x10: MAG_TEMPCO 0 (the true field: the compass sees the
 *   same magnet weaken as it warms, and w1_magcal.c needs the two to keep
 *   their ratio; the angle does not depend on the strength), CONV_AVG 4
 *   (16x: well over the 50 polls a second, less noise on a 2-4 mT field),
 *   standard 3-byte I2C reads, no CRC.
 * SENSOR_CONFIG_1 awake 0x77: MAG_CH_EN 7 (Y and Z: the plane the crown's
 *   field turns in; X as well for the press); asleep 0x67: Y and Z only.
 *   SLEEPTIME 7 (100 ms between conversions in W&S mode).
 * SENSOR_CONFIG_2 0x00: no on-chip angle (the sensor is off-axis, so the
 *   angle is taken here after the ellipse is learned), +-40 mT on both,
 *   threshold interrupt for a field above the threshold.
 * DEVICE_CONFIG_2 awake 0x12: low-noise mode, continuous conversions;
 *   asleep 0x03: low-current mode, wake-up and sleep. THR_HYST 0 (one
 *   two's-complement threshold per axis; 0 = that axis not compared).
 * INT_CONFIG_1 awake 0x00 (no interrupt); asleep 0x44: THRSLD_INT, latched
 *   until the ESP32 addresses the chip, through the INT pin.
 */
#define CFG1        0x10
#define SENS1       0x77
#define SENS1_ASLEEP 0x67
#define SENS2       0x00
#define CFG2_AWAKE  0x12
#define CFG2_ASLEEP 0x03
#define INT_ASLEEP  0x44

/* a raw code is 40 mT / 32768; a threshold code is 40 mT / 128 = 256 raw */
#define RAW_PER_THR 256
/* both axes must have swung at least this far (0.6 mT) before steps are
 * given out: under that the angle is mostly noise */
#define MIN_SPAN    492
/* 8 mT: the crown's own field is 2 to 4 */
#define FIELD_MAX   6554
/* a wake threshold at least 0.5 mT past the present field: well above the
 * chip's noise with 16x averaging, which stays on in W&S mode */
#define WAKE_MIN    410

/* pressing: times in ms, angles in degrees, strengths in raw codes */
#define PRESS_THR_MIN  66       /* 0.08 mT: never trigger under this */
#define MOVE_DEG       8.0f     /* turned this far: it is turning, not noise */
#define MOVE_HOLD_MS   400      /* "turning" lasts this long after a move */
#define STILL_MS       80       /* a press starts only on a crown held still */
#define SETTLE_MS      300      /* rest level taken over this long */
#define CANCEL_DEG     14.0f    /* turned this far while down: not a click */
#define STUCK_MS       5000     /* "down" this long: something else, start over */
#define RELEARN_POLLS  25       /* turning this long far off the learned field */
#define RELEARN_RAW    410.0f   /* 0.5 mT */
#define GROWN_MAX      800      /* the ellipse grew this much: relearn strengths */
#define SAVE_AFTER     72       /* readings on top of a full table before saving */
#define ALL_BINS       ((1u << W1_CROWN_BINS) - 1)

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
	c->s_ok = false;
	return 0;
}

/* drop what was learned about the magnet */
static void forget(struct w1_crown *c)
{
	c->cal.ymin = c->cal.zmin = c->cal.xmin = INT16_MAX;
	c->cal.ymax = c->cal.zmax = c->cal.xmax = INT16_MIN;
	c->bins = 0;
	c->grown = 0;
	c->have_angle = false;
}

int w1_crown_init(struct w1_crown *c, const struct w1_crown_ops *ops)
{
	uint8_t id[3];
	int r;

	c->ops = ops;
	c->ready = false;
	forget(c);
	c->moving = true;
	c->down = c->cancelled = c->long_sent = false;
	c->have_ref = false;
	c->high = 0;
	c->far_n = 0;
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

int w1_crown_field(struct w1_crown *c, float *y_ut, float *z_ut)
{
	uint8_t b[5];

	if (!c->ready) {
		return -ENODEV;
	}
	if (rd(c, R_Y_MSB, b, 5) != 0) {
		return -EIO;
	}
	if (b[4] & 0x10) {
		return -EAGAIN;                 /* reset: the next poll sets it up again */
	}
	/* a code is 40 mT / 32768 */
	*y_ut = (int16_t)((uint16_t)b[0] << 8 | b[1]) * (40000.0f / 32768.0f);
	*z_ut = (int16_t)((uint16_t)b[2] << 8 | b[3]) * (40000.0f / 32768.0f);
	return 0;
}

bool w1_crown_calibrated(const struct w1_crown *c)
{
	return c->cal.ymax - c->cal.ymin >= MIN_SPAN && c->cal.zmax - c->cal.zmin >= MIN_SPAN;
}

/* the pair normalised to the learned ellipse: about -1..1 each */
static void norm(const struct w1_crown *c, int16_t y, int16_t z, float *yn, float *zn)
{
	*yn = (2.0f * y - c->cal.ymax - c->cal.ymin) / (float)(c->cal.ymax - c->cal.ymin);
	*zn = (2.0f * z - c->cal.zmax - c->cal.zmin) / (float)(c->cal.zmax - c->cal.zmin);
}

static int widen(int16_t *lo, int16_t *hi, int16_t v)
{
	int g = 0;

	if (*lo > *hi) {                        /* the first sample */
		*lo = *hi = v;
		return 0;
	}
	if (v < *lo) {
		g = *lo - v;
		*lo = v;
	}
	if (v > *hi) {
		g = v - *hi;
		*hi = v;
	}
	return g;
}

int w1_crown_poll(struct w1_crown *c, int *steps)
{
	uint8_t b[7];
	int16_t x, y, z;
	float yn, zn, deg, d, dx, dy, dz;

	*steps = 0;
	c->s_ok = false;
	if (rd(c, R_X_MSB, b, 7) != 0) {
		return -EIO;
	}
	if (b[6] & 0x10) {
		/* power-on reset: settings gone; the learned ellipse still holds */
		int r = setup_awake(c);

		c->ready = r == 0;
		return r == 0 ? 0 : -EIO;
	}
	x = (int16_t)((uint16_t)b[0] << 8 | b[1]);
	y = (int16_t)((uint16_t)b[2] << 8 | b[3]);
	z = (int16_t)((uint16_t)b[4] << 8 | b[5]);
	c->y = y;
	c->z = z;
	/* far outside what the crown's magnet can do: another magnet (charger,
	 * speaker) is near; neither learn from it nor turn on it. Until every
	 * angle is known only the size can tell: a part-learned ellipse would
	 * reject the crown's own field. */
	if (abs(y) > FIELD_MAX || abs(z) > FIELD_MAX) {
		c->have_angle = false;
		return 0;
	}
	if (c->bins == ALL_BINS) {
		norm(c, y, z, &yn, &zn);
		if (yn * yn + zn * zn > 4.0f) {
			c->have_angle = false;
			return 0;
		}
	}
	/* once every angle is known, only a turning crown may widen the ellipse:
	 * a press also makes the field stronger */
	if (!c->down && (c->bins != ALL_BINS || (c->moving && c->high == 0))) {
		int g = 0;

		g += widen(&c->cal.ymin, &c->cal.ymax, y);
		g += widen(&c->cal.zmin, &c->cal.zmax, z);
		g += widen(&c->cal.xmin, &c->cal.xmax, x);
		c->grown += g;
		/* the centre moved: strengths learned so far are stale. (Once all
		 * are known they are kept: learn_rest follows small changes.) */
		if (c->bins != ALL_BINS && c->grown > GROWN_MAX) {
			c->bins = 0;
			c->grown = 0;
		}
	}
	if (!w1_crown_calibrated(c)) {
		return 0;
	}
	norm(c, y, z, &yn, &zn);
	deg = atan2f(zn, yn) * (180.0f / 3.14159265f);
	if (deg < 0) {
		deg += 360.0f;
	}
	/* the field's strength around its centre, for w1_crown_press */
	dx = x - 0.5f * (c->cal.xmin + c->cal.xmax);
	dy = y - 0.5f * (c->cal.ymin + c->cal.ymax);
	dz = z - 0.5f * (c->cal.zmin + c->cal.zmax);
	c->s = sqrtf(dx * dx + dy * dy + dz * dz);
	c->s_ok = true;
	if (c->have_angle) {
		d = deg - c->last_deg;
		if (d > 180.0f) d -= 360.0f;
		if (d < -180.0f) d += 360.0f;
		c->turned += d;
		if (!c->down) {                 /* a push is not a turn */
			c->acc_deg += d;
			if (!c->moving) {       /* creep does not pile up */
				c->acc_deg = fmaxf(-W1_CROWN_DETENT_DEG,
						   fminf(W1_CROWN_DETENT_DEG, c->acc_deg));
			}
		}
		/* a detent counts only while turning: noise or a push next to a
		 * detent's edge must not scroll */
		while (c->moving && c->acc_deg >= W1_CROWN_DETENT_DEG) {
			c->acc_deg -= W1_CROWN_DETENT_DEG;
			(*steps)++;
		}
		while (c->moving && c->acc_deg <= -W1_CROWN_DETENT_DEG) {
			c->acc_deg += W1_CROWN_DETENT_DEG;
			(*steps)--;
		}
	}
	c->last_deg = deg;
	c->have_angle = true;
	return 0;
}

/* the resting strength learned for this angle, between the two nearest bins */
static float rest_at(const struct w1_crown *c, float deg)
{
	float p = deg / W1_CROWN_BIN_DEG;
	int i = (int)p;
	float f = p - i;

	return c->cal.rest[i % W1_CROWN_BINS] * (1.0f - f) +
	       c->cal.rest[(i + 1) % W1_CROWN_BINS] * f;
}

static void learn_rest(struct w1_crown *c)
{
	int i = (int)(c->last_deg / W1_CROWN_BIN_DEG + 0.5f);
	float off = c->last_deg - i * (float)W1_CROWN_BIN_DEG;
	int16_t *r;

	if (fabsf(off) > 5.5f) {
		return;
	}
	i %= W1_CROWN_BINS;
	r = &c->cal.rest[i];
	if (c->bins & (1u << i)) {
		*r = (int16_t)lroundf(*r + (c->s - *r) * 0.25f);
		if (c->bins == ALL_BINS && c->learn_n <= SAVE_AFTER && ++c->learn_n == SAVE_AFTER) {
			c->learned = true;
		}
	} else {
		*r = (int16_t)lroundf(c->s);
		c->bins |= 1u << i;
		if (c->bins == ALL_BINS) {
			c->have_ref = false;    /* the level now means something else */
			c->learn_n = 0;
		}
	}
}

static void rest_again(struct w1_crown *c)
{
	c->have_ref = false;
	c->settle_n = 0;
	c->high = 0;
	c->down = false;
}

enum w1_crown_ev w1_crown_press(struct w1_crown *c, uint32_t now)
{
	const struct w1_crown_cal *k = &c->cal;
	float e, thr, over;

	if (!c->s_ok) {                         /* no reading, or a strange magnet */
		rest_again(c);
		c->s_prev_ok = false;
		return W1_CROWN_NONE;
	}
	if (!c->s_prev_ok) {
		c->s_prev_ok = true;
		c->e_prev_ok = false;
		c->turned = 0;
		c->move_t = now;
	}
	if (!c->down && fabsf(c->turned) >= MOVE_DEG) {
		c->turned = 0;
		c->move_t = now;
		c->moving = true;
	} else if (now - c->move_t > MOVE_HOLD_MS) {
		c->moving = false;
		if (!c->down && c->high == 0) {
			c->turned *= 0.98f;     /* slow creep and noise are not a turn */
		}
	}

	e = c->s;
	if (c->bins == ALL_BINS) {
		e -= rest_at(c, c->last_deg);
		/* turning, and nowhere near what was learned: the case was opened,
		 * or the learning went wrong. Start over. */
		if (c->moving && !c->down && fabsf(e) > RELEARN_RAW) {
			if (++c->far_n >= RELEARN_POLLS) {
				c->far_n = 0;
				forget(c);
				rest_again(c);
				return W1_CROWN_NONE;
			}
		} else {
			c->far_n = 0;
		}
	} else if (c->move_t == now) {
		c->have_ref = false;            /* strength at the new angle not known */
		c->settle_n = 0;
	}
	/* the mean of two readings: less noise */
	{
		float raw = e;

		e = c->e_prev_ok ? 0.5f * (e + c->e_prev) : e;
		c->e_prev = raw;
		c->e_prev_ok = true;
	}

	/* a full push is about 10 % of the field; trigger at half of that */
	thr = 0.05f / 6.0f * ((k->xmax - k->xmin) + (k->ymax - k->ymin) + (k->zmax - k->zmin));
	if (thr < PRESS_THR_MIN) {
		thr = PRESS_THR_MIN;
	}

	if (!c->have_ref) {
		if (c->settle_n == 0) {
			c->settle_t = now;
			c->ref = 0;
		}
		c->settle_n++;
		c->ref += (e - c->ref) / c->settle_n;
		if (now - c->settle_t >= SETTLE_MS && c->settle_n >= 5) {
			c->have_ref = true;
			c->settle_n = 0;
			c->high = 0;
		}
		if (c->moving && !c->down) {
			learn_rest(c);
		}
		return W1_CROWN_NONE;
	}
	over = e - c->ref;

	if (c->down) {
		if (now - c->down_t > STUCK_MS) {
			rest_again(c);
			return W1_CROWN_NONE;
		}
		if (fabsf(c->turned) > CANCEL_DEG) {
			c->cancelled = true;
		}
		if (over > c->peak) {
			c->peak = over;
		}
		/* let go = half of the push is gone (not half of thr: the Earth's
		 * field alone can leave that much after a turn) */
		c->low = over < 0.5f * c->peak ? c->low + 1 : 0;
		if (c->low >= 2) {
			bool click = !c->cancelled && !c->long_sent;

			c->down = false;
			c->high = 0;
			c->turned = 0;
			if (c->cancelled) {
				c->move_t = now; /* take the level here as resting */
			}
			return click ? W1_CROWN_SHORT : W1_CROWN_NONE;
		}
		if (!c->cancelled && !c->long_sent && now - c->down_t >= W1_CROWN_LONG_MS) {
			c->long_sent = true;
			return W1_CROWN_LONG;
		}
		return W1_CROWN_NONE;
	}

	if (over > thr && now - c->move_t >= STILL_MS) {
		if (++c->high >= 3) {
			c->down = true;
			c->cancelled = c->long_sent = false;
			c->down_t = now;
			c->peak = over;
			c->low = 0;
			c->turned = 0;
			return W1_CROWN_DOWN;
		}
		return W1_CROWN_NONE;
	}
	c->high = 0;
	/* the rest level follows the wrist turning in the Earth's field, and the
	 * magnet warming; slower while something may be pushing */
	if (now - c->move_t < STILL_MS) {
		c->ref += over * 0.3f;          /* turning: be level when it stops */
	} else {
		c->ref += over * (over > 0.5f * thr ? 0.02f : over < -thr ? 0.2f : 0.05f);
	}
	if (c->moving) {
		learn_rest(c);
	}
	return W1_CROWN_NONE;
}

void w1_crown_load(struct w1_crown *c, const struct w1_crown_cal *cal)
{
	for (int i = 0; i < W1_CROWN_BINS; i++) {
		if (cal->rest[i] <= 0) {
			return;                 /* nothing saved yet */
		}
	}
	if (cal->ymax - cal->ymin < MIN_SPAN || cal->zmax - cal->zmin < MIN_SPAN ||
	    cal->xmax < cal->xmin) {
		return;
	}
	c->cal = *cal;
	c->learn_n = SAVE_AFTER + 1;            /* already saved */
	c->bins = ALL_BINS;
	c->grown = 0;
	c->have_angle = false;
	rest_again(c);
}

bool w1_crown_learned(struct w1_crown *c, struct w1_crown_cal *cal)
{
	if (!c->learned || c->bins != ALL_BINS || c->moving || c->down) {
		return false;
	}
	c->learned = false;
	*cal = c->cal;
	return true;
}

int w1_crown_sleep(struct w1_crown *c)
{
	/* Arm BOTH Y and Z thresholds simultaneously (OR-ed into INT) in the
	 * single direction (MAG_THR_DIR: above or below) that arms the most
	 * quadrature axes with the best combined headroom. Arming both axes
	 * eliminates the single-axis dead arc so a turn in either direction
	 * crosses a threshold quickly. */
	const int16_t v[2] = {c->y, c->z};
	const int16_t lo[2] = {c->cal.ymin, c->cal.zmin}, hi[2] = {c->cal.ymax, c->cal.zmax};
	int best_dn = -1, best_cnt = 0, best_score = -1;
	int best_code[2] = {0, 0};

	for (int dn = 0; dn <= 1; dn++) {
		int code[2] = {0, 0};
		int cnt = 0, score = 0;

		for (int ax = 0; ax < 2; ax++) {
			int room = w1_crown_calibrated(c) ? (dn ? v[ax] - lo[ax] : hi[ax] - v[ax])
							  : RAW_PER_THR * 3;
			int m = room / 8 > WAKE_MIN ? room / 8 : WAKE_MIN;
			int t = dn ? v[ax] - m : v[ax] + m;
			int k = dn ? (t >= 0 ? t / RAW_PER_THR : -((-t + RAW_PER_THR - 1) / RAW_PER_THR))
				   : (t >= 0 ? (t + RAW_PER_THR - 1) / RAW_PER_THR : -(-t / RAW_PER_THR));

			if (!dn && k * RAW_PER_THR <= v[ax]) k++;
			if (dn && k * RAW_PER_THR >= v[ax]) k--;
			if (k == 0) k = dn ? -1 : 1;    /* 0 turns the comparison off */
			if (k > 127 || k < -128) continue;
			if (w1_crown_calibrated(c) && (dn ? k * RAW_PER_THR < lo[ax] : k * RAW_PER_THR > hi[ax])) {
				continue;
			}
			code[ax] = k;
			cnt++;
			score += room;
		}
		if (cnt > best_cnt || (cnt == best_cnt && cnt > 0 && score > best_score)) {
			best_dn = dn;
			best_cnt = cnt;
			best_score = score;
			best_code[0] = code[0];
			best_code[1] = code[1];
		}
	}
	if (best_dn < 0) {
		return -EINVAL;                 /* field too weak to arm a wake */
	}
	if (wr(c, R_DEVICE_CONFIG_2, 0x00) != 0 ||          /* standby while set up */
	    wr(c, R_SENSOR_CONFIG_1, SENS1_ASLEEP) != 0 ||
	    wr(c, R_SENSOR_CONFIG_2, (uint8_t)(SENS2 | (best_dn ? 0x20 : 0))) != 0 ||
	    wr(c, R_Y_THR, (uint8_t)(int8_t)best_code[0]) != 0 ||
	    wr(c, R_Z_THR, (uint8_t)(int8_t)best_code[1]) != 0 ||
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
