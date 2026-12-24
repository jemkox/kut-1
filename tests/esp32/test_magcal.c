/*
 * test_magcal.c — the crown's magnet out of the compass reading
 * (esp32/w1esp/w1_magcal.c) against a dipole model of the A10 case: the ring
 * magnet on the axle, U603 and U606 at their P130 places, the earth's field
 * in Turin, a fixed offset, and both chips' noise. Part of `make esp_host_test`.
 * Axes: the compass's, x to 12 o'clock, y to 3 o'clock, z towards the wrist.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_compass.h"
#include "w1_magcal.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PI 3.14159265358979
static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* mm from the board's centre */
static const double MAG[3] = {0, 23.03, 3.0}, HALL[3] = {-0.4, 16.5, 0}, COMP[3] = {12, 10.5, 0.2};
static const double IRON[3] = {38, -61, 25};    /* motor, speaker, coil: fixed */
static double moment = 0.0114;                  /* A m2: 10.3 mm3 of N52 */
static bool noisy = true;

static double gauss(void)
{
	double u = (rand() + 1.0) / (RAND_MAX + 2.0), v = rand() / (double)RAND_MAX;

	return noisy ? sqrt(-2 * log(u)) * cos(2 * PI * v) : 0;
}

/* the magnet's field at p, uT, with the crown at th */
static void dipole(const double p[3], double th, double b[3])
{
	double m[3] = {moment * cos(th), 0, moment * sin(th)}, r[3], d = 0, mr = 0;

	for (int i = 0; i < 3; i++) {
		r[i] = (p[i] - MAG[i]) * 1e-3;
		d += r[i] * r[i];
	}
	d = sqrt(d);
	for (int i = 0; i < 3; i++) {
		mr += m[i] * r[i] / d;
	}
	for (int i = 0; i < 3; i++) {
		b[i] = 1e-7 * 1e6 * (3 * mr * r[i] / d - m[i]) / (d * d * d);
	}
}

/* what the two chips say; e: the earth's field in the watch's axes */
static void sense(const double e[3], double th, float b[3], float h[2])
{
	double c[3], s[3];

	dipole(COMP, th, c);
	dipole(HALL, th, s);
	for (int i = 0; i < 3; i++) {
		b[i] = (float)(e[i] + c[i] + IRON[i] + 0.6 * gauss());
	}
	/* 16x averaging in the chip, 8 readings: 11 and 6 uT rms */
	h[0] = (float)(s[0] + e[0] + 150 + 11 * gauss());
	h[1] = (float)(s[2] + e[2] - 90 + 6 * gauss());
}

/* the earth's field with the watch flat, 12 o'clock hd degrees from north */
static void flat(double hd, double e[3])
{
	e[0] = 23 * cos(hd * PI / 180);
	e[1] = -23 * sin(hd * PI / 180);
	e[2] = 42;
}

/* the watch in some direction, evenly over the sphere */
static void any(int i, int n, double e[3])
{
	double z = 1 - (2 * i + 1.0) / n, r = sqrt(1 - z * z), a = i * 2.399963;

	e[0] = 47.9 * r * cos(a);
	e[1] = 47.9 * r * sin(a);
	e[2] = 47.9 * z;
}

static double heading(const float e[3])
{
	const struct w1_compass_sample s = {.x_ut = e[0], .y_ut = e[1], .z_ut = e[2]};
	double d = w1_compass_heading_deg(&s) - 90;

	return d < 0 ? d + 360 : d;
}

/* the worst heading error over the crown's turn and the horizon */
static double worst(const struct w1_magcal *cal, double *rms)
{
	double top = 0, sum = 0, e[3];
	float b[3], h[2], out[3];
	int n = 0;

	for (int th = 0; th < 360; th += 15) {
		for (int hd = 0; hd < 360; hd += 10) {
			flat(hd, e);
			sense(e, th * PI / 180, b, h);
			w1_magcal_apply(cal, b, h, out);
			double d = fabs(heading(out) - hd);

			d = d > 180 ? 360 - d : d;
			top = d > top ? d : top;
			sum += d * d;
			n++;
		}
	}
	*rms = sqrt(sum / n);
	return top;
}

static int step1(struct w1_magcal *cal, double turn, bool moved, float *rms)
{
	static struct w1_magfit f;
	double e[3];
	float b[3], h[2];

	w1_magfit_reset(&f);
	for (int i = 0; i < 300; i++) {
		flat(moved ? 40 + i * 0.6 : 40, e);
		sense(e, 0.7 + turn * PI / 180 * i / 300, b, h);
		w1_magfit_crown_add(&f, b, h);
	}
	return w1_magfit_crown_solve(&f, cal, rms);
}

static int step2(struct w1_magcal *cal, bool all, double scale, float *rms)
{
	static struct w1_magfit f;
	double e[3];
	float b[3], h[2];

	w1_magfit_reset(&f);
	for (int i = 0; i < 500; i++) {
		if (all) {
			any(i, 500, e);
		} else {
			flat(i * 1.3, e);
		}
		for (int k = 0; k < 3; k++) {
			e[k] *= scale;
		}
		sense(e, 2.1, b, h);
		w1_magfit_turn_add(&f, cal, b, h);
	}
	return w1_magfit_turn_solve(&f, cal, rms);
}

int main(void)
{
	struct w1_magcal cal, none, bad;
	double c[3], lo[3] = {1e9, 1e9, 1e9}, hi[3] = {-1e9, -1e9, -1e9}, r, w, full;
	float rms, b[3] = {1, 2, 3}, h[2] = {4, 5}, e[3];

	srand(1);
	memset(&none, 0, sizeof(none));
	for (int a = 0; a < 360; a++) {
		dipole(COMP, a * PI / 180, c);
		for (int i = 0; i < 3; i++) {
			lo[i] = fmin(lo[i], c[i]);
			hi[i] = fmax(hi[i], c[i]);
		}
	}
	printf("the crown's magnet swings the compass by %.0f, %.0f, %.0f uT\n", hi[0] - lo[0],
	       hi[1] - lo[1], hi[2] - lo[2]);

	/* nothing saved: the reading goes through */
	w1_magcal_apply(&none, b, h, e);
	CHECK(e[0] == 1 && e[1] == 2 && e[2] == 3);
	w = worst(&none, &r);
	printf("no correction: heading off by up to %.0f deg\n", w);
	CHECK(w > 90);

	/* step 1 */
	cal = none;
	CHECK(step2(&cal, true, 1, &rms) == -EINVAL);           /* not before step 1 */
	CHECK(step1(&cal, 20, false, &rms) == -ENODATA && !cal.have_k);
	CHECK(step1(&cal, 540, true, &rms) == -ERANGE && !cal.have_k);
	CHECK(step1(&cal, 540, false, &rms) == 0 && cal.have_k && !cal.have_c);
	printf("step 1: %.2f uT left; K = (%.4f %.4f) (%.4f %.4f) (%.4f %.4f)\n", rms, cal.k[0][0],
	       cal.k[0][1], cal.k[1][0], cal.k[1][1], cal.k[2][0], cal.k[2][1]);
	CHECK(rms < 3);

	/* step 2 */
	bad = cal;
	CHECK(step2(&bad, false, 1, &rms) == -ENODATA && !bad.have_c);  /* only flat */
	CHECK(step2(&bad, true, 2.5, &rms) == -ERANGE && !bad.have_c);  /* a magnet near */
	CHECK(step2(&cal, true, 1, &rms) == 0 && cal.have_c);
	printf("step 2: %.2f uT left, earth %.1f uT\n", rms, cal.field_ut);
	CHECK(fabs(cal.field_ut - 47.9) < 2);

	w = worst(&cal, &r);
	printf("corrected: heading off by up to %.1f deg, %.1f rms\n", w, r);
	CHECK(w < 12 && r < 4);
	full = r;
	/* warmer: the magnet 3.6 %% weaker at both chips */
	moment *= 0.964;
	w = worst(&cal, &r);
	printf("magnet 30 C warmer: up to %.1f deg, %.1f rms\n", w, r);
	CHECK(w < 14 && r < full + 2);
	moment /= 0.964;

	/* without noise what is left is the method's own error */
	noisy = false;
	CHECK(step1(&cal, 540, false, &rms) == 0 && !cal.have_c && rms < 0.1f);
	CHECK(step2(&cal, true, 1, &rms) == 0 && rms < 0.1f);
	w = worst(&cal, &r);
	printf("no noise: up to %.2f deg\n", w);
	CHECK(w < 0.5);

	/* flash from another version: not used */
	cal.ver++;
	w1_magcal_apply(&cal, b, h, e);
	CHECK(e[0] == 1 && e[1] == 2 && e[2] == 3);

	printf("%d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("TEST PASSED\n");
	}
	return fails != 0;
}
