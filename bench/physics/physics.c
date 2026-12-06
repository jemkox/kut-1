/* physics.c — 2D particle micro-benchmark for Xw1game (contract §18).
 *
 * 256 particles fall under gravity, are damped (Q8.8 multiply), bounce off
 * the screen edges and off 8 round obstacles (approximate distance), and the
 * first 48 particles test each other for contact. Built twice:
 *   -DUSE_XGAME  packed (x, y) vectors and the custom instructions
 *   (default)    plain C, separate x / y arrays, the same arithmetic
 * Both print the same checksum; the harness reports the cycles.
 */
#include <stdint.h>
#include "w1/custom_isa.h"
#include "w1/tcm.h"                      /* -DW1_HAVE_TCM=1: loop in ITCM, arrays in DTCM */
#ifdef W1_SOC
#include "soc_bench.h"                   /* on the SoC, optionally with GFX rendering */
#endif

#define N      256
#define NPAIR  48
#define NOBS   8
#define STEPS  64
#define W      466
#define DAMP   251            /* 0.98 in Q8.8 */
#define R_OBS  24
#define R_PAIR 6

#ifdef W1_SOC
static void put(char c) { soc_putc(c); }
#else
static void put(char c) { *(volatile unsigned char *)0x1FF00000u = (unsigned char)c; }
#endif
static void puthex(uint32_t v)
{
	for (int i = 28; i >= 0; i -= 4)
		put("0123456789abcdef"[(v >> i) & 15]);
}

static uint32_t rng = 12345;
static int16_t rnd(int lim) { rng = rng * 1103515245u + 12345u; return (int16_t)((rng >> 16) % lim); }

static const int16_t obs_x[NOBS] W1_DTCM = { 60, 120, 180, 240, 300, 360, 420, 233 };
static const int16_t obs_y[NOBS] W1_DTCM = { 300, 250, 350, 200, 380, 260, 320, 150 };

#ifdef USE_XGAME
static uint32_t pos[N] W1_DTCM_BSS, vel[N] W1_DTCM_BSS, obs[NOBS] W1_DTCM_BSS;

W1_ITCM_FUNC static uint32_t run(void)
{
	const uint32_t grav = w1_pack16(0, 1), damp = w1_pack16(DAMP, DAMP), zero = 0;
	for (int i = 0; i < N; i++) {
		pos[i] = w1_pack16(rnd(W), rnd(W / 2));
		vel[i] = w1_pack16(rnd(9) - 4, rnd(5) - 2);
	}
	for (int k = 0; k < NOBS; k++)
		obs[k] = w1_pack16(obs_x[k], obs_y[k]);
	uint32_t hits = 0;
	for (int s = 0; s < STEPS; s++) {
		for (int i = 0; i < N; i++) {
			uint32_t v = w1_pmul16_shr(w1_padd16(vel[i], grav), damp, 8);
			uint32_t p = w1_padd16(pos[i], v);
			int16_t x = w1_x16(p), y = w1_y16(p);
			if (x < 0 || x >= W) v = w1_pack16(-w1_x16(v), w1_y16(v));
			if (y < 0 || y >= W) v = w1_pack16(w1_x16(v), -w1_y16(v));
			for (int k = 0; k < NOBS; k++)
				if (w1_dist_approx(p, obs[k]) < R_OBS) {
					v = w1_psub16(zero, v);
					hits++;
				}
			pos[i] = p; vel[i] = v;
		}
		for (int i = 0; i < NPAIR; i++)
			for (int j = i + 1; j < NPAIR; j++)
				if (w1_dist_approx(pos[i], pos[j]) < R_PAIR)
					hits += 0x10000;
	}
	uint32_t sum = hits;
	for (int i = 0; i < N; i++)
		sum = sum * 31 + pos[i] + (vel[i] << 3);
	return sum;
}

#else
static int16_t px[N] W1_DTCM_BSS, py[N] W1_DTCM_BSS, vx[N] W1_DTCM_BSS, vy[N] W1_DTCM_BSS;

static inline int16_t q88(int16_t a, int16_t b) { return (int16_t)(((int32_t)a * b) >> 8); }
static inline uint32_t dist(int16_t ax, int16_t ay, int16_t bx, int16_t by)
{
	int32_t dx = ax - bx, dy = ay - by;
	uint32_t ux = (uint32_t)(dx < 0 ? -dx : dx), uy = (uint32_t)(dy < 0 ? -dy : dy);
	uint32_t mx = ux > uy ? ux : uy, mn = ux > uy ? uy : ux;
	return mx + (mn >> 2) + (mn >> 3);
}

W1_ITCM_FUNC static uint32_t run(void)
{
	for (int i = 0; i < N; i++) {
		px[i] = rnd(W); py[i] = rnd(W / 2);
		vx[i] = rnd(9) - 4; vy[i] = rnd(5) - 2;
	}
	uint32_t hits = 0;
	for (int s = 0; s < STEPS; s++) {
		for (int i = 0; i < N; i++) {
			int16_t ux = q88(vx[i], DAMP), uy = q88((int16_t)(vy[i] + 1), DAMP);
			int16_t x = (int16_t)(px[i] + ux), y = (int16_t)(py[i] + uy);
			if (x < 0 || x >= W) ux = (int16_t)-ux;
			if (y < 0 || y >= W) uy = (int16_t)-uy;
			for (int k = 0; k < NOBS; k++)
				if (dist(x, y, obs_x[k], obs_y[k]) < R_OBS) {
					ux = (int16_t)-ux; uy = (int16_t)-uy;
					hits++;
				}
			px[i] = x; py[i] = y; vx[i] = ux; vy[i] = uy;
		}
		for (int i = 0; i < NPAIR; i++)
			for (int j = i + 1; j < NPAIR; j++)
				if (dist(px[i], py[i], px[j], py[j]) < R_PAIR)
					hits += 0x10000;
	}
	uint32_t sum = hits;
	for (int i = 0; i < N; i++)
		sum = sum * 31 + w1_pack16(px[i], py[i]) + (w1_pack16(vx[i], vy[i]) << 3);
	return sum;
}
#endif

int main(void)
{
#if W1_HAVE_TCM
	w1_tcm_init();
#endif
#ifdef W1_SOC
	soc_bench_begin();
	uint32_t c0 = soc_cycles();
	uint32_t sum = 0;
	for (int rep = 0; rep < 5; rep++)       /* long enough to span several frames */
		sum ^= run();
#else
	uint32_t sum = run();
#endif
#ifdef W1_SOC
	uint32_t c1 = soc_cycles();
#endif
	const char *m = "PHYSICS sum=";
	while (*m) put(*m++);
	puthex(sum);
	put('\n');
#ifdef W1_SOC
	soc_bench_end("PHYSBENCH", c1 - c0, sum);
#endif
	return 0;
}
