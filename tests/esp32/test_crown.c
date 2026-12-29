/*
 * test_crown.c — the crown driver (esp32/w1esp/w1_crown.c) against a
 * register model of the TMAG5273A1 (SLYS045C section 8): the IDs, auto-
 * increment reads, a power-on reset seen in CONV_STATUS, and the wake-up
 * and sleep threshold interrupt; the field is a turning, diametrically
 * magnetised ring seen off-axis (an ellipse with an offset) plus noise.
 * Part of `make esp_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_crown.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define PI 3.14159265358979

static struct {
	uint8_t r[0x1D];
	bool present;
	double th;                       /* magnet angle, degrees */
	double oy, oz, ay, az;           /* field: offset and amplitude, raw codes */
	double stray;                    /* another magnet, added to Y */
	double noise;                    /* raw codes, peak */
	bool int_low;                    /* INT latched */
} M;

static void m_reset(void)
{
	memset(M.r, 0, sizeof(M.r));
	M.r[0x0C] = 0x6A;
	M.r[0x0D] = 0x01;                /* A1 */
	M.r[0x0E] = 0x49;
	M.r[0x0F] = 0x54;
	M.r[0x18] = 0x10;                /* POR */
	M.r[0x1C] = 0x10;
}

static int16_t field(int axis)
{
	double n = M.noise * (2.0 * rand() / RAND_MAX - 1.0);
	double v = axis == 0 ? M.oy + M.ay * cos(M.th * PI / 180) + M.stray
			     : M.oz + M.az * sin(M.th * PI / 180);

	v += n;
	if (v > 32767) v = 32767;
	if (v < -32768) v = -32768;
	return (int16_t)lround(v);
}

/* one conversion: results, and in W&S mode the threshold check */
static void convert(void)
{
	int16_t y = field(0), z = field(1);

	M.r[0x14] = (uint8_t)((uint16_t)y >> 8);
	M.r[0x15] = (uint8_t)y;
	M.r[0x16] = (uint8_t)((uint16_t)z >> 8);
	M.r[0x17] = (uint8_t)z;
	if ((M.r[0x01] & 3) == 3 && (M.r[0x08] & 0x40) && ((M.r[0x08] >> 2) & 7) == 1) {
		int8_t ty = (int8_t)M.r[0x05], tz = (int8_t)M.r[0x06];

		/* THR_HYST 0; MAG_THR_DIR (SENSOR_CONFIG_2[5]): 0 above, 1 below */
		bool dn = M.r[0x03] & 0x20;

		if ((ty && (dn ? y <= ty * 256 : y >= ty * 256)) ||
		    (tz && (dn ? z <= tz * 256 : z >= tz * 256))) {
			M.int_low = true;
		}
	}
}

static int m_write(void *c, uint8_t reg, uint8_t v)
{
	(void)c;
	if (!M.present || reg > 0x1C) {
		return -EIO;
	}
	M.int_low = false;               /* addressing the device clears it */
	if (reg == 0x18) {
		M.r[0x18] &= (uint8_t)~(v & 0x10);
	} else if (reg < 0x0D) {
		M.r[reg] = v;
	}
	return 0;
}

static int m_read(void *c, uint8_t reg, uint8_t *b, uint8_t n)
{
	(void)c;
	if (!M.present || reg + n > 0x1D) {
		return -EIO;
	}
	M.int_low = false;
	if ((M.r[0x01] & 3) == 2) {      /* continuous: a fresh result */
		convert();
	}
	memcpy(b, &M.r[reg], n);
	return 0;
}

static const struct w1_crown_ops ops = {NULL, m_write, m_read};

/* turn by deg in small moves, polling after each; returns the steps */
static int turn(struct w1_crown *c, double deg, double per_poll)
{
	int total = 0, s;
	double done = 0, d = deg > 0 ? per_poll : -per_poll;

	while (fabs(done) < fabs(deg) - 1e-9) {
		M.th += d;
		done += d;
		CHECK(w1_crown_poll(c, &s) == 0);
		total += s;
	}
	return total;
}

/* asleep: turn until INT goes low; the angle it took, or -1 */
static double turn_to_wake(double dir, double limit)
{
	for (double a = 0; a <= limit; a += 1) {
		convert();
		if (M.int_low) {
			return a;
		}
		M.th += dir;
	}
	return -1;
}

static void setup_field(double oy, double oz, double ay, double az, double noise)
{
	M.oy = oy; M.oz = oz; M.ay = ay; M.az = az; M.noise = noise; M.stray = 0; M.th = 10;
}

int main(void)
{
	struct w1_crown c;
	int s, n;

	srand(1);
	/* absent, wrong maker, the A2 (+-133 mT) part */
	m_reset();
	M.present = false;
	CHECK(w1_crown_init(&c, &ops) == -EIO);
	M.present = true;
	M.r[0x0F] = 0x00;
	CHECK(w1_crown_init(&c, &ops) == -ENODEV);
	m_reset();
	M.r[0x0D] = 0x02;
	CHECK(w1_crown_init(&c, &ops) == -ENODEV);

	/* the expected field: about 2 mT (1640 codes), off-axis ellipse and offset */
	m_reset();
	setup_field(-3000, 700, 1640, 900, 25);
	CHECK(w1_crown_init(&c, &ops) == 0);
	CHECK(c.ready && !c.asleep);
	CHECK(M.r[0x00] == 0x10 && M.r[0x01] == 0x12 && M.r[0x02] == 0x77 && M.r[0x08] == 0x00);
	CHECK((M.r[0x18] & 0x10) == 0);  /* POR cleared */
	{
		/* the field in uT, for the compass; the turning is not touched */
		struct w1_crown was = c;
		float y, z;

		CHECK(w1_crown_field(&c, &y, &z) == 0 && memcmp(&was, &c, sizeof(c)) == 0);
		CHECK(fabsf(y - (int16_t)(M.r[0x14] << 8 | M.r[0x15]) * 1.220703f) < 0.01f);
		CHECK(fabsf(z - (int16_t)(M.r[0x16] << 8 | M.r[0x17]) * 1.220703f) < 0.01f);
		M.r[0x18] |= 0x10;
		CHECK(w1_crown_field(&c, &y, &z) == -EAGAIN);
		M.r[0x18] &= (uint8_t)~0x10;
		M.present = false;
		CHECK(w1_crown_field(&c, &y, &z) == -EIO);
		M.present = true;
	}

	/* nothing until the magnet has swung through enough field */
	CHECK(!w1_crown_calibrated(&c));
	n = turn(&c, 360, 3);
	CHECK(w1_crown_calibrated(&c));
	printf("first turn (learning): %d steps\n", n);
	CHECK(n >= 0 && n <= 24);

	/* then 24 steps a turn, both ways, at slow and fast turning */
	n = turn(&c, 360, 3);
	printf("one turn forward: %d steps\n", n);
	CHECK(n >= 23 && n <= 25);
	n = turn(&c, 720, 20);
	printf("two fast turns forward: %d steps\n", n);
	CHECK(n >= 47 && n <= 49);
	n = turn(&c, -360, 3);
	printf("one turn back: %d steps\n", n);
	CHECK(n >= -25 && n <= -23);

	/* never a backward step while turning forward */
	{
		int neg = 0;

		for (int i = 0; i < 120; i++) {
			M.th += 3;
			CHECK(w1_crown_poll(&c, &s) == 0);
			if (s < 0) neg++;
		}
		CHECK(neg == 0);
	}

	/* held still with noise: no steps */
	n = 0;
	for (int i = 0; i < 500; i++) {
		CHECK(w1_crown_poll(&c, &s) == 0);
		n += abs(s);
	}
	CHECK(n == 0);

	/* another magnet close by (the charger dock): ignored, no steps, no
	 * damage to the learned ellipse */
	M.stray = 20000;
	n = turn(&c, 90, 3);
	CHECK(n == 0);
	M.stray = 0;
	n = turn(&c, 360, 3);
	printf("after the stray field: %d steps a turn\n", n);
	CHECK(n >= 23 && n <= 25);

	/* a chip reset: re-set, then turning goes on */
	m_reset();
	CHECK(w1_crown_poll(&c, &s) == 0 && s == 0);
	CHECK(M.r[0x01] == 0x12 && M.r[0x02] == 0x77 && (M.r[0x18] & 0x10) == 0);
	n = turn(&c, 360, 3);
	CHECK(n >= 23 && n <= 25);

	/* asleep: W&S, no wake while still, wake after a turn either way */
	for (int dir = -1; dir <= 1; dir += 2) {
		for (double start = 0; start < 360; start += 45) {
			M.th = start;
			CHECK(w1_crown_poll(&c, &s) == 0);
			CHECK(w1_crown_sleep(&c) == 0);
			CHECK(c.asleep && (M.r[0x01] & 3) == 3 && M.r[0x02] == 0x67 && M.r[0x08] == 0x44);
			M.int_low = false;
			for (int i = 0; i < 50; i++) convert();
			CHECK(!M.int_low);
			double a = turn_to_wake(dir, 360);
			printf("asleep at %3.0f deg, turned %s: woke after %3.0f deg\n",
			       start, dir > 0 ? "forward" : "back", a);
			CHECK(a > 0 && a <= 200);
			CHECK(w1_crown_wake(&c) == 0);
			CHECK(!c.asleep && M.r[0x01] == 0x12 && M.r[0x02] == 0x77 && M.r[0x08] == 0x00);
			CHECK(w1_crown_poll(&c, &s) == 0 && s == 0);   /* the wake turn is not steps */
		}
	}

	/* a strong magnet (4 mT, on-axis-like): still 24 a turn */
	m_reset();
	setup_field(500, -200, 3300, 3100, 25);
	CHECK(w1_crown_init(&c, &ops) == 0);
	turn(&c, 360, 3);
	n = turn(&c, 360, 3);
	CHECK(n >= 23 && n <= 25);

	printf("%d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("TEST PASSED\n");
	}
	return fails != 0;
}
