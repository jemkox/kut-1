/*
 * w1_mfcc.c — MFCC for the voice model (w1_mfcc.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_mfcc.h"

#include <math.h>
#include <string.h>

#define SR     16000
#define FRAME  640
#define STRIDE 320
#define NFFT   1024
#define NBIN   (NFFT / 2 + 1)
#define NMEL   40

static float win[FRAME];
static float cosv[NFFT / 2], sinv[NFFT / 2];
static float fb[NMEL][NBIN];
static uint16_t fb_lo[NMEL], fb_hi[NMEL];   /* non-zero bins of each band */
static float dct[W1_MFCC_COEFFS][NMEL];

static float hz2mel(float f) { return 1127.0f * logf(1.0f + f / 700.0f); }
static float mel2hz(float m) { return 700.0f * (expf(m / 1127.0f) - 1.0f); }

void w1_mfcc_init(void)
{
	float pts[NMEL + 2], m0 = hz2mel(20.0f), m1 = hz2mel(4000.0f);
	const float pi = 3.14159265358979f;

	for (int n = 0; n < FRAME; n++) {
		win[n] = 0.5f - 0.5f * cosf(2.0f * pi * (float)n / (float)FRAME);
	}
	for (int k = 0; k < NFFT / 2; k++) {
		cosv[k] = cosf(2.0f * pi * (float)k / (float)NFFT);
		sinv[k] = -sinf(2.0f * pi * (float)k / (float)NFFT);
	}
	for (int i = 0; i < NMEL + 2; i++) {
		pts[i] = mel2hz(m0 + (m1 - m0) * (float)i / (float)(NMEL + 1));
	}
	for (int m = 0; m < NMEL; m++) {
		float lo = pts[m], c = pts[m + 1], hi = pts[m + 2];

		fb_lo[m] = NBIN;
		fb_hi[m] = 0;
		for (int b = 0; b < NBIN; b++) {
			float f = (float)b * SR / NFFT;
			float v = fminf((f - lo) / (c - lo), (hi - f) / (hi - c));

			fb[m][b] = v > 0.0f ? v : 0.0f;
			if (v > 0.0f) {
				fb_lo[m] = fb_lo[m] < b ? fb_lo[m] : (uint16_t)b;
				fb_hi[m] = (uint16_t)b;
			}
		}
	}
	for (int k = 0; k < W1_MFCC_COEFFS; k++) {
		for (int n = 0; n < NMEL; n++) {
			dct[k][n] = cosf(pi * (float)k * (float)(2 * n + 1) / (2.0f * NMEL)) *
				    sqrtf(2.0f / NMEL);
		}
	}
}

/* in-place radix-2 FFT of NFFT complex values */
static void fft(float *re, float *im)
{
	for (int i = 1, j = 0; i < NFFT; i++) {
		int bit = NFFT >> 1;

		for (; j & bit; bit >>= 1) {
			j ^= bit;
		}
		j ^= bit;
		if (i < j) {
			float t = re[i];

			re[i] = re[j];
			re[j] = t;
			t = im[i];
			im[i] = im[j];
			im[j] = t;
		}
	}
	for (int len = 2; len <= NFFT; len <<= 1) {
		int step = NFFT / len;

		for (int i = 0; i < NFFT; i += len) {
			for (int k = 0; k < len / 2; k++) {
				float wr = cosv[k * step], wi = sinv[k * step];
				int a = i + k, b = a + len / 2;
				float xr = re[b] * wr - im[b] * wi, xi = re[b] * wi + im[b] * wr;

				re[b] = re[a] - xr;
				im[b] = im[a] - xi;
				re[a] += xr;
				im[a] += xi;
			}
		}
	}
}

void w1_mfcc(const int16_t *audio, float *out)
{
	static float re[NFFT], im[NFFT];
	float pw[NBIN], lm[NMEL];

	for (int f = 0; f < W1_MFCC_FRAMES; f++) {
		for (int n = 0; n < NFFT; n++) {
			re[n] = n < FRAME ? (float)audio[f * STRIDE + n] / 32768.0f * win[n] : 0.0f;
			im[n] = 0.0f;
		}
		fft(re, im);
		for (int b = 0; b < NBIN; b++) {
			pw[b] = re[b] * re[b] + im[b] * im[b];
		}
		for (int m = 0; m < NMEL; m++) {
			float s = 0.0f;

			for (int b = fb_lo[m]; b <= fb_hi[m]; b++) {
				s += pw[b] * fb[m][b];
			}
			lm[m] = logf(s + 1e-6f);
		}
		for (int k = 0; k < W1_MFCC_COEFFS; k++) {
			float s = 0.0f;

			for (int m = 0; m < NMEL; m++) {
				s += lm[m] * dct[k][m];
			}
			out[f * W1_MFCC_COEFFS + k] = s;
		}
	}
}

void w1_mfcc_q8(const int16_t *audio, float in_scale, int8_t out[W1_MFCC_OUT])
{
	float f[W1_MFCC_FRAMES * W1_MFCC_COEFFS];

	w1_mfcc(audio, f);
	memset(out, 0, W1_MFCC_OUT);
	for (int i = 0; i < W1_MFCC_FRAMES * W1_MFCC_COEFFS; i++) {
		float q = roundf(f[i] / in_scale);

		out[i] = (int8_t)(q > 127.0f ? 127 : q < -128.0f ? -128 : q);
	}
}
