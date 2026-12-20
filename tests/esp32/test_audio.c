/*
 * test_audio.c — PC DSP test for w1_audio.c (380 Hz Butterworth HPF +
 * soft-knee peak limiter + windowed tone generator for Soberton SP-1308).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_audio.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int checks, fails;
#define CHECK(cond, msg) do { \
	checks++; \
	if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); fails++; } \
} while (0)

#define PI_F 3.14159265358979323846f

static float measure_gain_db(struct w1_audio_dsp *dsp, float freq_hz, float amp)
{
	enum { N = 4096 };
	static int16_t buf[N];

	w1_audio_reset(dsp);
	float step = 2.0f * PI_F * freq_hz / (float)dsp->sample_rate;
	for (int i = 0; i < N; i++) {
		buf[i] = (int16_t)lrintf(amp * sinf(step * (float)i));
	}
	w1_audio_process(dsp, buf, N);

	/* Measure steady-state RMS over second half */
	double sum2 = 0.0;
	for (int i = N / 2; i < N; i++) {
		double v = (double)buf[i];
		sum2 += v * v;
	}
	double out_rms = sqrt(sum2 / (double)(N / 2));
	double in_rms = (double)amp * 0.7071067811865475;
	return (float)(20.0 * log10((out_rms + 1e-6) / in_rms));
}

int main(void)
{
	struct w1_audio_dsp dsp;

	/* 1. Validation */
	CHECK(w1_audio_init(&dsp, 4000, 380.0f) == -EINVAL, "too-low sample rate rejected");
	CHECK(w1_audio_init(&dsp, 16000, 7500.0f) == -EINVAL, "cutoff near Nyquist rejected");
	CHECK(w1_audio_init(&dsp, 16000, 0.0f) == 0, "default 380 Hz HPF @ 16 kHz");

	/* 2. Frequency response below knee (amp = 10000) */
	float g_100  = measure_gain_db(&dsp, 100.0f, 10000.0f);
	float g_380  = measure_gain_db(&dsp, 380.0f, 10000.0f);
	float g_2000 = measure_gain_db(&dsp, 2000.0f, 10000.0f);
	printf("audio: HPF @ 16 kHz -> 100 Hz: %.2f dB, 380 Hz: %.2f dB, 2 kHz: %.2f dB\n",
	       g_100, g_380, g_2000);
	CHECK(g_100 < -20.0f, "100 Hz strongly attenuated (<-20 dB)");
	CHECK(fabsf(g_380 - (-3.01f)) < 0.4f, "380 Hz is -3 dB Butterworth corner");
	CHECK(fabsf(g_2000) < 0.25f, "2 kHz passes at unity (~0 dB)");

	/* 3. DC rejection */
	int16_t dc[512];
	w1_audio_reset(&dsp);
	for (int i = 0; i < 512; i++) {
		dc[i] = 12000;
	}
	w1_audio_process(&dsp, dc, 512);
	CHECK(abs(dc[511]) < 5, "DC offset rejected to ~0");

	/* 4. Soft-knee peak limiter bounds full-scale 2 kHz input below ceiling */
	int16_t loud[1024];
	w1_audio_reset(&dsp);
	w1_audio_gen_tone(&dsp, loud, 1024, 2000.0f, 1.0f);
	CHECK(loud[0] == 0 && abs(loud[1023]) <= 5, "windowed tone starts & ends click-free");
	w1_audio_process(&dsp, loud, 1024);
	int max_abs = 0;
	for (int i = 0; i < 1024; i++) {
		int a = abs(loud[i]);
		if (a > max_abs) {
			max_abs = a;
		}
	}
	printf("audio: full-scale 2 kHz limited peak = %d (ceiling %.0f)\n",
	       max_abs, dsp.ceiling);
	CHECK(max_abs <= (int)dsp.ceiling + 1, "peak stays within ceiling");
	CHECK(max_abs > (int)dsp.knee, "limiter compresses above knee without hard-muting");

	/* 5. Volume scaling + 48 kHz check */
	w1_audio_set_volume(&dsp, 0.0f);
	w1_audio_gen_tone(&dsp, loud, 256, 1500.0f, 0.8f);
	w1_audio_process(&dsp, loud, 256);
	int sum_abs = 0;
	for (int i = 0; i < 256; i++) {
		sum_abs += abs(loud[i]);
	}
	CHECK(sum_abs == 0, "volume=0 mutes output");

	CHECK(w1_audio_init(&dsp, 48000, 380.0f) == 0, "init @ 48 kHz");
	float g48_100 = measure_gain_db(&dsp, 100.0f, 10000.0f);
	float g48_380 = measure_gain_db(&dsp, 380.0f, 10000.0f);
	float g48_2k  = measure_gain_db(&dsp, 2000.0f, 10000.0f);
	CHECK(g48_100 < -20.0f && fabsf(g48_380 - (-3.01f)) < 0.4f && fabsf(g48_2k) < 0.25f,
	      "48 kHz HPF response accurate");

	printf("audio: %d checks, %d failed\n", checks, fails);
	if (fails != 0) {
		return 1;
	}
	printf("test_audio: TEST PASSED\n");
	return 0;
}
