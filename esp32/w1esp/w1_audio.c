/*
 * w1_audio.c — Speaker playback DSP for MAX98357A + Soberton SP-1308.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_audio.h"

#include <errno.h>
#include <math.h>

#define PI_F 3.14159265358979323846f
#define INV_SQRT2_F 0.70710678118654752440f

int w1_audio_init(struct w1_audio_dsp *dsp, uint32_t sample_rate, float hpf_hz)
{
	if (!dsp || sample_rate < 8000u || sample_rate > 96000u) {
		return -EINVAL;
	}
	if (hpf_hz <= 0.0f) {
		hpf_hz = W1_AUDIO_DEFAULT_HPF_HZ;
	}
	if (hpf_hz >= (float)sample_rate * 0.45f) {
		return -EINVAL;
	}

	/* Audio EQ Cookbook 2nd-order Butterworth HPF (Q = 1/sqrt(2)) */
	float w0 = 2.0f * PI_F * hpf_hz / (float)sample_rate;
	float cosw = cosf(w0);
	float sinw = sinf(w0);
	float alpha = sinw / (2.0f * INV_SQRT2_F);
	float a0 = 1.0f + alpha;

	dsp->sample_rate = sample_rate;
	dsp->b0 = ((1.0f + cosw) * 0.5f) / a0;
	dsp->b1 = (-(1.0f + cosw)) / a0;
	dsp->b2 = ((1.0f + cosw) * 0.5f) / a0;
	dsp->a1 = (-2.0f * cosw) / a0;
	dsp->a2 = (1.0f - alpha) / a0;

	dsp->knee = W1_AUDIO_DEFAULT_KNEE;
	dsp->ceiling = W1_AUDIO_DEFAULT_CEIL;
	/* Fast attack (~0.5 ms), gentle release (~40 ms) */
	dsp->attack_coeff = 1.0f - expf(-1.0f / (0.0005f * (float)sample_rate));
	dsp->release_coeff = 1.0f - expf(-1.0f / (0.040f * (float)sample_rate));
	dsp->gain = 1.0f;
	w1_audio_reset(dsp);
	return 0;
}

void w1_audio_reset(struct w1_audio_dsp *dsp)
{
	if (!dsp) {
		return;
	}
	dsp->z1 = 0.0f;
	dsp->z2 = 0.0f;
	dsp->env = 0.0f;
}

void w1_audio_set_volume(struct w1_audio_dsp *dsp, float vol)
{
	if (!dsp) {
		return;
	}
	if (vol < 0.0f) {
		vol = 0.0f;
	} else if (vol > 1.0f) {
		vol = 1.0f;
	}
	dsp->gain = vol;
}

static float soft_limit(float x, float knee, float ceil)
{
	float ax = fabsf(x);

	if (ax <= knee) {
		return x;
	}
	float span = ceil - knee;
	if (span <= 1.0f) {
		return x > 0.0f ? ceil : -ceil;
	}
	/* Smooth asymptotic tanh knee from knee -> ceiling */
	float excess = (ax - knee) / span;
	float y = knee + span * tanhf(excess);
	return x > 0.0f ? y : -y;
}

void w1_audio_process(struct w1_audio_dsp *dsp, int16_t *pcm, size_t n)
{
	if (!dsp || !pcm) {
		return;
	}
	float b0 = dsp->b0, b1 = dsp->b1, b2 = dsp->b2;
	float a1 = dsp->a1, a2 = dsp->a2;
	float z1 = dsp->z1, z2 = dsp->z2;
	float env = dsp->env;
	float att = dsp->attack_coeff, rel = dsp->release_coeff;
	float knee = dsp->knee, ceil = dsp->ceiling, vol = dsp->gain;

	for (size_t i = 0; i < n; i++) {
		float in = (float)pcm[i];

		/* 1. 2nd-order Butterworth HPF (DF-II Transposed) */
		float y = b0 * in + z1;
		z1 = b1 * in - a1 * y + z2;
		z2 = b2 * in - a2 * y;

		/* 2. Master volume */
		y *= vol;

		/* 3. Envelope-assisted soft-knee limiter */
		float ay = fabsf(y);
		if (ay > env) {
			env += att * (ay - env);
		} else {
			env += rel * (ay - env);
		}
		if (env > knee) {
			float target = soft_limit(env, knee, ceil);
			y *= (target / env);
		}
		/* Instantaneous safety soft-clip for fast transients */
		y = soft_limit(y, knee, ceil);

		if (y > 32767.0f) {
			y = 32767.0f;
		} else if (y < -32768.0f) {
			y = -32768.0f;
		}
		pcm[i] = (int16_t)lrintf(y);
	}
	dsp->z1 = z1;
	dsp->z2 = z2;
	dsp->env = env;
}

void w1_audio_gen_tone(const struct w1_audio_dsp *dsp, int16_t *pcm, size_t n,
		       float freq_hz, float amp)
{
	if (!dsp || !pcm || n == 0 || dsp->sample_rate == 0) {
		return;
	}
	if (amp < 0.0f) {
		amp = 0.0f;
	} else if (amp > 1.0f) {
		amp = 1.0f;
	}
	/* 5 ms cosine fade-in / fade-out (capped to n/4) to eliminate clicks */
	size_t fade = (size_t)(0.005f * (float)dsp->sample_rate);
	if (fade > n / 4) {
		fade = n / 4;
	}
	float step = 2.0f * PI_F * freq_hz / (float)dsp->sample_rate;
	float scale = amp * 32767.0f;

	for (size_t i = 0; i < n; i++) {
		float env = 1.0f;
		if (fade > 0 && i < fade) {
			env = 0.5f * (1.0f - cosf(PI_F * (float)i / (float)fade));
		} else if (fade > 0 && i >= n - fade) {
			env = 0.5f * (1.0f - cosf(PI_F * (float)(n - 1 - i) / (float)fade));
		}
		float s = scale * env * sinf(step * (float)i);
		if (s > 32767.0f) {
			s = 32767.0f;
		} else if (s < -32768.0f) {
			s = -32768.0f;
		}
		pcm[i] = (int16_t)lrintf(s);
	}
}
