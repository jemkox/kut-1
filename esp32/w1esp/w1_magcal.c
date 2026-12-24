/*
 * w1_magcal.c — the crown's magnet out of the compass reading (w1_magcal.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_magcal.h"

#include <errno.h>
#include <math.h>
#include <string.h>

/* step 1: the crown's field must have swung at least this much (standard
 * deviation) in every direction of the Hall sensor's Y-Z plane. A full turn
 * at 2 mT gives 1400 uT; a quarter turn does not reach it. */
#define CROWN_MIN_SD_UT  300.0
#define CROWN_MIN_N      30u
#define CROWN_MAX_RMS_UT 8.0
#define TURN_MIN_N       60u
#define TURN_MAX_RMS_UT  6.0
/* the earth's field is 25-65 uT anywhere on it */
#define FIELD_MIN_UT     20.0
#define FIELD_MAX_UT     75.0
/* spread of the directions, 1 = the whole sphere evenly */
#define TURN_MIN_SPREAD  0.02

void w1_magcal_apply(const struct w1_magcal *cal, const float b[3], const float h[2], float e[3])
{
	float d[3], a, bb, cc, dd, det;

	if (cal->ver != W1_MAGCAL_VER || !cal->have_k) {
		memcpy(e, b, 3 * sizeof(e[0]));
		return;
	}
	for (int i = 0; i < 3; i++) {
		d[i] = b[i] - cal->k[i][0] * h[0] - cal->k[i][1] * h[1];
	}
	/* h holds the earth's field too: Hall Y lies along the compass's x and
	 * Hall Z along its z (KUT-1 P127-P130, both chips at 0 degrees; from
	 * the axis drawings in SLYS045C fig. 6-1 and BST-BMM150-DS001 fig. 21).
	 * So d = e - K (e.x, e.z), solved here for e. */
	a = 1.0f - cal->k[0][0];
	bb = -cal->k[0][1];
	cc = -cal->k[2][0];
	dd = 1.0f - cal->k[2][1];
	det = a * dd - bb * cc;
	if (fabsf(det) > 0.1f) {
		e[0] = (dd * d[0] - bb * d[2]) / det;
		e[2] = (a * d[2] - cc * d[0]) / det;
		e[1] = d[1] + cal->k[1][0] * e[0] + cal->k[1][1] * e[2];
	} else {
		memcpy(e, d, sizeof(d));
	}
	if (cal->have_c) {
		for (int i = 0; i < 3; i++) {
			e[i] -= cal->c[i];
		}
	}
}

void w1_magfit_reset(struct w1_magfit *f)
{
	memset(f, 0, sizeof(*f));
}

static void add(struct w1_magfit *f, const double *v, int n)
{
	for (int i = 0; i < n; i++) {
		f->s[i] += v[i];
		for (int j = 0; j <= i; j++) {
			f->q[i][j] += v[i] * v[j];
		}
	}
	f->n++;
}

/* covariance of inputs i and j */
static double cov(const struct w1_magfit *f, int i, int j)
{
	double n = f->n;

	return (i >= j ? f->q[i][j] : f->q[j][i]) / n - f->s[i] / n * (f->s[j] / n);
}

void w1_magfit_crown_add(struct w1_magfit *f, const float b[3], const float h[2])
{
	double v[5];

	if (f->n == 0) {
		memcpy(f->b0, b, sizeof(f->b0));
		memcpy(f->h0, h, sizeof(f->h0));
	}
	v[0] = (double)h[0] - (double)f->h0[0];
	v[1] = (double)h[1] - (double)f->h0[1];
	for (int i = 0; i < 3; i++) {
		v[2 + i] = (double)b[i] - (double)f->b0[i];
	}
	add(f, v, 5);
}

int w1_magfit_crown_solve(const struct w1_magfit *f, struct w1_magcal *cal, float *rms_ut)
{
	double yy, zz, yz, det, low, worst = 0;
	struct w1_magcal c = {.ver = W1_MAGCAL_VER, .have_k = 1};

	*rms_ut = 0;
	if (f->n < CROWN_MIN_N) {
		return -ENODATA;
	}
	yy = cov(f, 0, 0);
	zz = cov(f, 1, 1);
	yz = cov(f, 0, 1);
	det = yy * zz - yz * yz;
	/* the smaller of the two spreads (eigenvalue of the covariance) */
	low = (yy + zz) / 2 - sqrt((yy - zz) * (yy - zz) / 4 + yz * yz);
	if (low < CROWN_MIN_SD_UT * CROWN_MIN_SD_UT) {
		return -ENODATA;
	}
	for (int i = 0; i < 3; i++) {
		double yb = cov(f, 0, 2 + i), zb = cov(f, 1, 2 + i);
		double k0 = (yb * zz - zb * yz) / det, k1 = (zb * yy - yb * yz) / det;
		double left = cov(f, 2 + i, 2 + i) - k0 * yb - k1 * zb;

		c.k[i][0] = (float)k0;
		c.k[i][1] = (float)k1;
		worst = left > worst ? left : worst;
	}
	*rms_ut = (float)sqrt(worst);
	if (*rms_ut > (float)CROWN_MAX_RMS_UT) {
		return -ERANGE;
	}
	*cal = c;
	return 0;
}

void w1_magfit_turn_add(struct w1_magfit *f, const struct w1_magcal *cal, const float b[3],
			const float h[2])
{
	struct w1_magcal k = *cal;
	float e[3];
	double v[3], r2;

	k.have_c = 0;
	w1_magcal_apply(&k, b, h, e);
	if (f->n == 0) {
		memcpy(f->b0, e, sizeof(f->b0));
	}
	for (int i = 0; i < 3; i++) {
		v[i] = (double)e[i] - (double)f->b0[i];
	}
	r2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
	f->r2 += r2;
	f->r4 += r2 * r2;
	for (int i = 0; i < 3; i++) {
		f->xr2[i] += v[i] * r2;
	}
	add(f, v, 3);
}

int w1_magfit_turn_solve(const struct w1_magfit *f, struct w1_magcal *cal, float *rms_ut)
{
	double m[3][3], g[3], inv[3][3], c[3], det, n = f->n, rad2, rad, left;

	*rms_ut = 0;
	if (!cal->have_k || cal->ver != W1_MAGCAL_VER) {
		return -EINVAL;
	}
	if (f->n < TURN_MIN_N) {
		return -ENODATA;
	}
	/* |x - c|^2 = R^2 as a linear fit of |x|^2: 2 C c = cov(x, |x|^2) */
	for (int i = 0; i < 3; i++) {
		g[i] = (f->xr2[i] / n - f->s[i] / n * (f->r2 / n)) / 2;
		for (int j = 0; j < 3; j++) {
			m[i][j] = cov(f, i, j);
		}
	}
	for (int i = 0; i < 3; i++) {
		for (int j = 0; j < 3; j++) {
			int a = (j + 1) % 3, b = (j + 2) % 3, p = (i + 1) % 3, q = (i + 2) % 3;

			inv[i][j] = m[a][p] * m[b][q] - m[a][q] * m[b][p];
		}
	}
	det = m[0][0] * inv[0][0] + m[0][1] * inv[1][0] + m[0][2] * inv[2][0];
	if (det < 1.0) {
		return -ENODATA;                /* the watch hardly turned */
	}
	left = f->r4 / n - (f->r2 / n) * (f->r2 / n);
	rad2 = f->r2 / n;
	for (int i = 0; i < 3; i++) {
		c[i] = (inv[i][0] * g[0] + inv[i][1] * g[1] + inv[i][2] * g[2]) / det;
	}
	for (int i = 0; i < 3; i++) {
		left -= 4 * c[i] * g[i];
		rad2 += c[i] * c[i] - 2 * c[i] * f->s[i] / n;
	}
	rad = rad2 > 0 ? sqrt(rad2) : 0;
	if (rad > 0 && det / (rad2 * rad2 * rad2 / 27) < TURN_MIN_SPREAD) {
		return -ENODATA;
	}
	if (rad < FIELD_MIN_UT || rad > FIELD_MAX_UT) {
		return -ERANGE;
	}
	*rms_ut = (float)(sqrt(left > 0 ? left : 0) / (2 * rad));
	if (*rms_ut > (float)TURN_MAX_RMS_UT) {
		return -ERANGE;
	}
	for (int i = 0; i < 3; i++) {
		cal->c[i] = (float)c[i] + f->b0[i];
	}
	cal->field_ut = (float)rad;
	cal->have_c = 1;
	return 0;
}
