/* kws.c — int8 keyword-spotting network on the CPU, plain C or with the
 * Xw1ai DOT4 instruction (-DUSE_DOT4), the same arithmetic either way.
 *
 * The shape of the small fully connected speech-command models: 49 audio
 * frames x 10 features (padded to 496), then 496 -> 256 -> 256 -> 12 with
 * ReLU, int8 weights and activations, int32 sums, requantised by a shift.
 * About 195 000 multiply-adds per inference. The weights and the input are
 * made up (a fixed pseudo-random sequence): this measures speed, not
 * accuracy. REPS inferences run; both builds print the same checksum and the
 * winning class, and the harness reports the cycles.
 *
 * -DKWS_TRAINED: the trained model instead (kws_model.h from
 * tools/kws_train.py and tools/kws_export.py, Speech Commands' 10 words plus
 * silence and unknown) on its built-in test clips; prints each clip's class
 * and the count right. -DKWS_HOST: the same model on the PC, over the whole
 * test split (kws_test.bin), for its accuracy; with -DKWS_CLIPS_ONLY, the
 * built-in clips with the core's output, to compare line for line.
 */
#include <stdint.h>
#ifndef KWS_HOST
#include "w1/custom_isa.h"
#endif
#ifdef KWS_TRAINED
#include "kws_model.h"
#endif

#ifndef REPS
#define REPS 1
#endif

#define N_IN  496                  /* 490 features, padded to an even number of words */
#define N_H   256
#define N_OUT 12

#ifndef KWS_TRAINED
static int8_t w1[N_H][N_IN] __attribute__((aligned(4)));
static int8_t w2[N_H][N_H] __attribute__((aligned(4)));
static int8_t w3[N_OUT][N_H] __attribute__((aligned(4)));
static int32_t b1[N_H], b2[N_H], b3[N_OUT];
#endif
static int8_t x0[N_IN] __attribute__((aligned(4)));
static int8_t h1[N_H] __attribute__((aligned(4)));
static int8_t h2[N_H] __attribute__((aligned(4)));
static int32_t out[N_OUT];

#ifdef KWS_HOST
#include <stdio.h>
#include <stdlib.h>
static void put(char c) { putchar(c); }
#else
/* the core testbench's console byte port */
static void put(char c) { *(volatile unsigned char *)0x1FF00000u = (unsigned char)c; }
#endif
__attribute__((unused)) static void puts_(const char *s) { while (*s) put(*s++); }
__attribute__((unused)) static void puthex(uint32_t v)
{
	for (int i = 28; i >= 0; i -= 4)
		put("0123456789abcdef"[(v >> i) & 15]);
}

__attribute__((unused)) static void putdec(uint32_t v)
{
	char b[10];
	int n = 0;

	do {
		b[n++] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	while (n)
		put(b[--n]);
}

static uint32_t seed = 0x1234567u;
__attribute__((unused)) static int8_t rnd8(int range)
{
	seed = seed * 1664525u + 1013904223u;
	return (int8_t)((int)((seed >> 16) % (2 * range + 1)) - range);
}

/* one layer: y[o] = relu((b[o] + sum w[o][i] * x[i]) >> sh), saturated to int8 */
static void layer(const int8_t *w, const int32_t *b, const int8_t *x, int8_t *y,
		  int n_in, int n_out, int sh, int relu, int32_t *raw)
{
	for (int o = 0; o < n_out; o++) {
		const int8_t *wr = w + o * n_in;
		int32_t s = b[o];
#ifdef USE_DOT4
		const uint32_t *wp = (const uint32_t *)wr, *xp = (const uint32_t *)x;
		for (int i = 0; i < n_in / 4; i += 2)
			s += w1_dot4(wp[i], xp[i]) + w1_dot4(wp[i + 1], xp[i + 1]);
#else
		for (int i = 0; i < n_in; i++)
			s += wr[i] * x[i];
#endif
		if (raw)
			raw[o] = s;
		if (y) {
			s >>= sh;
			if (relu && s < 0)
				s = 0;
			y[o] = (int8_t)(s > 127 ? 127 : s < -128 ? -128 : s);
		}
	}
}

#ifdef KWS_TRAINED
static int classify(const int8_t *x)
{
	int best = 0;

	layer(kws_w1, kws_b1, x, h1, N_IN, N_H, KWS_SH1, 1, 0);
	layer(kws_w2, kws_b2, h1, h2, N_H, N_H, KWS_SH2, 1, 0);
	layer(kws_w3, kws_b3, h2, 0, N_H, N_OUT, 0, 0, out);
	for (int o = 1; o < N_OUT; o++)
		if (out[o] > out[best])
			best = o;
	return best;
}

#if defined(KWS_HOST) && !defined(KWS_CLIPS_ONLY)
int main(int argc, char **argv)
{
	FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
	int32_t n;
	int8_t *xs;
	uint8_t *ys;
	int right = 0, per[N_OUT] = {0}, tot[N_OUT] = {0};

	if (!f || fread(&n, 4, 1, f) != 1)
		return 2;
	xs = malloc((size_t)n * N_IN);
	ys = malloc((size_t)n);
	if (fread(xs, N_IN, (size_t)n, f) != (size_t)n || fread(ys, 1, (size_t)n, f) != (size_t)n)
		return 2;
	for (int i = 0; i < n; i++) {
		for (int k = 0; k < N_IN; k++)
			x0[k] = xs[(size_t)i * N_IN + k];
		int c = classify(x0);
		right += c == ys[i];
		per[ys[i]] += c == ys[i];
		tot[ys[i]]++;
	}
	printf("KWS host: %d of %d test clips right (%.2f %%)\n", right, n, 100.0 * right / n);
	for (int c = 0; c < N_OUT; c++)
		printf("  class %2d: %4d of %4d\n", c, per[c], tot[c]);
	return 0;
}
#else
int main(void)
{
	uint32_t sum = 0;
	int right = 0;

	for (int i = 0; i < KWS_N_CLIPS; i++) {
		for (int k = 0; k < N_IN; k++)
			x0[k] = kws_clip_x[i * N_IN + k];
		int c = classify(x0);
		for (int o = 0; o < N_OUT; o++)
			sum = sum * 31u + (uint32_t)out[o];
		right += c == kws_clip_y[i];
		puts_("KWS clip ");
		putdec((uint32_t)i);
		puts_(" class ");
		putdec((uint32_t)c);
		puts_(c == kws_clip_y[i] ? " right\n" : " wrong\n");
	}
	puts_("KWS trained: ");
	putdec((uint32_t)right);
	puts_(" of ");
	putdec(KWS_N_CLIPS);
	puts_(" right sum=");
	puthex(sum);
	put('\n');
	return 0;
}
#endif
#else
int main(void)
{
	for (int o = 0; o < N_H; o++)
		for (int i = 0; i < N_IN; i++)
			w1[o][i] = rnd8(60);
	for (int o = 0; o < N_H; o++)
		for (int i = 0; i < N_H; i++)
			w2[o][i] = rnd8(60);
	for (int o = 0; o < N_OUT; o++)
		for (int i = 0; i < N_H; i++)
			w3[o][i] = rnd8(60);
	for (int o = 0; o < N_H; o++) {
		b1[o] = rnd8(100) * 16;
		b2[o] = rnd8(100) * 16;
	}
	for (int o = 0; o < N_OUT; o++)
		b3[o] = rnd8(100);

	uint32_t sum = 0;
	int best = 0;
	for (int r = 0; r < REPS; r++) {
		for (int i = 0; i < N_IN; i++)
			x0[i] = rnd8(100);
		layer(&w1[0][0], b1, x0, h1, N_IN, N_H, 10, 1, 0);
		layer(&w2[0][0], b2, h1, h2, N_H, N_H, 9, 1, 0);
		layer(&w3[0][0], b3, h2, 0, N_H, N_OUT, 0, 0, out);
		best = 0;
		for (int o = 0; o < N_OUT; o++) {
			sum = sum * 31u + (uint32_t)out[o];
			if (out[o] > out[best])
				best = o;
		}
	}
	puts_("KWS class=");
	puthex((uint32_t)best);
	puts_(" sum=");
	puthex(sum);
	put('\n');
	return 0;
}
#endif
