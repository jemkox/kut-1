/*
 * test_crown_press.c — pressing the crown (w1_crown_press) against a field
 * computed from the A10's geometry: the N52 ring (OD 4.9, ID 2.84, 0.82 mm,
 * magnetised across) as 216 dipoles on an axle that turns, slides in 0.218 mm
 * and wobbles in its bushing, the sensor 3.1 mm above the axis, the Earth's
 * field turning with the wrist, and sensor noise. A model, not a
 * measurement: how a real push feels is for the bench.
 * Part of `make esp_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_crown.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define PI 3.14159265358979
#define REST 0.06                        /* mm along the axle; negative = pushed in */
#define PUSHED -0.158

static struct {
	uint8_t r[0x1D];
	double th, dx, dy, dz;           /* the axle: degrees, mm */
	double e[3], stray[3];           /* mT */
	double strength, gap, noise;
} M;
static uint32_t now;

static double uni(void) { return 2.0 * rand() / RAND_MAX - 1.0; }
static double gauss(void) { double s = 0; for (int i = 0; i < 12; i++) s += uni(); return s / 2; }

static void convert(void)
{
	static double pa[24], pr[3] = {1.6, 1.95, 2.3}, px[3] = {-0.27, 0, 0.27};
	double vol = PI * (2.45 * 2.45 - 1.42 * 1.42) * 0.82 * 1e-9;
	double m = 1.43 / (4e-7 * PI) * vol * M.strength, b[3] = {0, 0, 0};
	double my = m * cos(M.th * PI / 180), mz = m * sin(M.th * PI / 180), wsum = 24 * 3 * (1.6 + 1.95 + 2.3);

	for (int i = 0; i < 24; i++) {
		pa[i] = i * PI / 12;
		for (int j = 0; j < 3; j++) for (int k = 0; k < 3; k++) {
			double x = (16.6 - (23.03 + px[k] + M.dx)) * 1e-3;
			double y = -(pr[j] * cos(pa[i]) + M.dy) * 1e-3;
			double z = (M.gap - pr[j] * sin(pa[i]) - M.dz) * 1e-3;
			double n = sqrt(x * x + y * y + z * z), um = (y * my + z * mz) / n;
			double w = pr[j] / wsum * 1e-7 * 1e3 / (n * n * n);

			b[0] += w * 3 * x / n * um;
			b[1] += w * (3 * y / n * um - my);
			b[2] += w * (3 * z / n * um - mz);
		}
	}
	for (int i = 0; i < 3; i++) {
		double v = (b[i] + M.e[i] + M.stray[i] + gauss() * M.noise * (i == 2 ? 0.4 : 1)) * 32768 / 40;
		int16_t q = (int16_t)lround(v > 32767 ? 32767 : v < -32768 ? -32768 : v);

		M.r[0x12 + 2 * i] = (uint8_t)((uint16_t)q >> 8);
		M.r[0x13 + 2 * i] = (uint8_t)q;
	}
}

static int m_write(void *c, uint8_t reg, uint8_t v)
{
	(void)c;
	if (reg == 0x18) M.r[0x18] &= (uint8_t)~(v & 0x10);
	else M.r[reg] = v;
	return 0;
}
static int m_read(void *c, uint8_t reg, uint8_t *b, uint8_t n)
{
	(void)c;
	convert();
	memcpy(b, &M.r[reg], n);
	return 0;
}
static const struct w1_crown_ops ops = {NULL, m_write, m_read};

static struct w1_crown c;
static int n_down, n_short, n_long, n_steps, n_abs;

static void clear(void) { n_down = n_short = n_long = n_steps = n_abs = 0; }
static void tick(void)
{
	int s;

	now += 20;
	CHECK(w1_crown_poll(&c, &s) == 0);
	n_steps += s;
	n_abs += abs(s);
	switch (w1_crown_press(&c, now)) {
	case W1_CROWN_DOWN: n_down++; break;
	case W1_CROWN_SHORT: n_short++; break;
	case W1_CROWN_LONG: n_long++; break;
	default: break;
	}
}
static void wait_ms(int ms) { for (int t = 0; t < ms; t += 20) tick(); }
static void slide(double to, int ms)
{
	double from = M.dx;
	int n = ms / 20;

	for (int i = 1; i <= n; i++) { M.dx = from + (to - from) * i / n; tick(); }
}
static void push(int hold_ms) { slide(PUSHED, 60); wait_ms(hold_ms); slide(REST, 60); wait_ms(400); }
static void turn(double deg, double per)
{
	int n = (int)lround(fabs(deg) / per);

	for (int i = 0; i < n; i++) {
		M.th += deg > 0 ? per : -per;
		M.dy = 0.02 * uni(); M.dz = 0.02 * uni();
		tick();
	}
}
/* the wrist: the Earth's 0.05 mT as seen by the watch */
static void earth(double a, double b)
{
	M.e[0] = 0.05 * cos(a) * cos(b); M.e[1] = 0.05 * sin(a) * cos(b); M.e[2] = 0.05 * sin(b);
}
static void start(double strength, double gap, double noise)
{
	memset(&M, 0, sizeof(M));
	M.r[0x0D] = 1; M.r[0x0E] = 0x49; M.r[0x0F] = 0x54; M.r[0x18] = 0x10;
	M.dx = REST; M.strength = strength; M.gap = gap; M.noise = noise;
	earth(1, 0.5);
	CHECK(w1_crown_init(&c, &ops) == 0);
	clear();
}

/* pushes at 72 angles, short and long; returns how many were misread */
static int all_angles(const char *what)
{
	int bad = 0;

	for (int i = 0; i < 72; i++) {
		turn(5, 5);
		wait_ms(500);
		clear();
		push(100);
		bad += !(n_down == 1 && n_short == 1 && n_long == 0 && n_abs == 0);
		clear();
		push(800);
		bad += !(n_down == 1 && n_short == 0 && n_long == 1 && n_abs == 0);
	}
	printf("%-44s 144 pushes, %d misread\n", what, bad);
	return bad;
}

int main(int argc, char **argv)
{
	struct w1_crown_cal cal;
	double a = 0, b = 0, va = 0, vb = 0;

	srand(argc > 1 ? (unsigned)atoi(argv[1]) : 3);
	/* not turned yet: no false events */
	start(1, 3.1, 0.03);
	push(100);
	wait_ms(2000);
	CHECK(n_down == 0 && n_abs == 0);
	/* learn from turning, then every angle */
	turn(1800, 7);
	CHECK(n_down == 0);
	CHECK(!w1_crown_learned(&c, &cal));     /* not while it turns */
	wait_ms(1000);
	CHECK(w1_crown_learned(&c, &cal));
	CHECK(!w1_crown_learned(&c, &cal));     /* once */
	CHECK(all_angles("as designed") <= 1);

	/* turning at three speeds with side play: steps right, no clicks */
	for (int k = 0; k < 3; k++) {
		static const double sp[3] = {2, 6, 18};

		clear();
		turn(3600, sp[k]);
		printf("ten turns at %2.0f deg a poll: %d steps, %d clicks\n", sp[k], n_steps, n_down);
		CHECK(n_steps >= 236 && n_steps <= 244 && n_down == 0);
		clear();
		turn(-3600, sp[k]);
		CHECK(n_steps <= -236 && n_steps >= -244 && n_down == 0);
	}

	/* 10 minutes still on a table */
	clear();
	wait_ms(600000);
	printf("10 min still: %d clicks, %d steps\n", n_down, n_abs);
	CHECK(n_down == 0 && n_abs == 0);

	/* 10 minutes of a busy arm, the axle rattling in its bushing */
	clear();
	for (int i = 0; i < 30000; i++) {
		if (i % 25 == 0) { va = 6 * uni(); vb = 6 * uni(); }
		a += va * 0.02; b += vb * 0.02;
		earth(a, b);
		M.dy = 0.02 * uni(); M.dz = 0.02 * uni();
		tick();
	}
	printf("10 min of a waving arm: %d clicks, %d steps\n", n_down, n_abs);
	CHECK(n_down <= 1);
	CHECK(all_angles("after all that") <= 1);

	/* pushes while the arm moves */
	{
		int ok = 0;

		for (int i = 0; i < 200; i++) {
			clear();
			for (int j = 0; j < 40; j++) {
				if (j % 25 == 0) { va = 3 * uni(); vb = 3 * uni(); }
				a += va * 0.02; b += vb * 0.02;
				earth(a, b);
				M.dx = j >= 20 && j < 28 ? PUSHED : REST;
				tick();
			}
			ok += n_down == 1 && n_short == 1;
		}
		printf("pushes with the arm moving: %d of 200 read\n", ok);
		CHECK(ok >= 196);
	}

	/* 300 random turns with the arm in a new place each time: no clicks */
	clear();
	for (int i = 0; i < 300; i++) {
		static const double sp[4] = {1.5, 4, 9, 20};
		double a0 = a, b0 = b, a1 = 3 * uni(), b1 = 1.5 * uni();
		int n = 10 + rand() % 40;

		for (int j = 0; j < n; j++) {
			a = a0 + (a1 - a0) * j / n; b = b0 + (b1 - b0) * j / n;
			earth(a, b);
			turn(sp[i % 4] * (i % 3 ? 1 : -1), sp[i % 4]);
		}
		wait_ms(200 + rand() % 800);
	}
	printf("300 turns with the arm moving: %d clicks\n", n_down);
	CHECK(n_down == 0);

	/* pushed and turned: neither a click nor a long press */
	{
		int wrong = 0, after = 0;

		for (int i = 0; i < 300; i++) {
			turn(35, 7);
			wait_ms(1000);
			clear();
			slide(PUSHED, 60);
			wait_ms(60);
			turn(60, 5);
			wait_ms(800);
			slide(REST, 60);
			wait_ms(400);
			wrong += n_short || n_long;
			clear();
			push(100);
			after += !(n_down == 1 && n_short == 1);
		}
		printf("300 pushes with a turn: %d read as clicks, next push missed %d times\n", wrong, after);
		CHECK(wrong <= 9 && after <= 6);
	}

	/* a strong magnet close by: nothing, and pushes work once it is gone */
	wait_ms(1000);
	clear();
	M.stray[1] = 24;
	wait_ms(3000);
	CHECK(n_down == 0);
	M.stray[1] = 0;
	wait_ms(1000);
	clear();
	push(100);
	CHECK(n_down == 1 && n_short == 1);

	/* a weak one that comes and stays: at worst one wrong press, then it works */
	{
		int wrong = 0, after = 0;

		for (int i = 0; i < 100; i++) {
			turn(35, 7);
			wait_ms(1000);
			clear();
			M.stray[1] = 0.3;
			wait_ms(7000);
			wrong += n_down > 1;
			clear();
			push(100);
			after += !(n_down == 1 && n_short == 1);
			M.stray[1] = 0;
			wait_ms(6000);
		}
		printf("0.3 mT from another magnet: %d of 100 next pushes missed, %d read twice\n", after, wrong);
		CHECK(wrong <= 5 && after <= 6);
	}

	/* the saved calibration after a restart: a push works without a turn */
	start(1, 3.1, 0.03);
	w1_crown_load(&c, &cal);
	M.th = 77;
	wait_ms(600);
	push(100);
	CHECK(n_down == 1 && n_short == 1);
	memset(&cal, 0, sizeof(cal));
	start(1, 3.1, 0.03);
	w1_crown_load(&c, &cal);                /* nothing saved */
	CHECK(!w1_crown_calibrated(&c));

	/* parts at their limits */
	{
		static const struct { double s, g, n; const char *w; } v[] = {
			{0.8, 3.1, 0.03, "magnet 20 % weaker"},
			{1.0, 3.3, 0.03, "sensor 0.2 mm further"},
			{1.0, 2.9, 0.03, "sensor 0.2 mm closer"},
			{0.9, 3.3, 0.04, "weak, far and a third more noise"},
		};

		for (size_t i = 0; i < sizeof(v) / sizeof(v[0]); i++) {
			start(v[i].s, v[i].g, v[i].n);
			turn(1080, 7);
			wait_ms(1000);
			CHECK(n_down == 0);
			CHECK(all_angles(v[i].w) <= 7);
		}
	}

	printf("%d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("TEST PASSED\n");
	}
	return fails != 0;
}
