/*
 * w1_audio.h — Speaker playback DSP for MAX98357A + Soberton SP-1308
 * (STATUS A9(d)). Plain C11, tested on the PC (tests/esp32/test_audio.c).
 *
 * The SP-1308 is a 13 x 8 x 2.5 mm micro-speaker (6 ohm, 800 mW, 400 Hz–20 kHz
 * rated passband) sealed over ~250 mm^3 PEEK back chambers. Low frequencies
 * below ~380 Hz cause excessive cone excursion and distortion without audible
 * output, and hard clipping sounds harsh on a micro-speaker.
 *
 * Pipeline applied in-place to int16 mono PCM before I2S0 TX (IO46):
 *  1. 2nd-order Butterworth high-pass biquad (default 380 Hz, Q = 1/sqrt(2))
 *  2. Soft-knee peak limiter / dynamic range compressor (knee + ceiling)
 *  3. Optional simple sine chime/alert generator (e.g. notification ping).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_AUDIO_H
#define W1_AUDIO_H

#include <stddef.h>
#include <stdint.h>

#define W1_AUDIO_DEFAULT_HPF_HZ 380.0f
#define W1_AUDIO_DEFAULT_CEIL   29500.0f /* ~0.44 W RMS into 6-ohm SP-1308 at +3 dB MAX98357A gain */
#define W1_AUDIO_DEFAULT_KNEE   23000.0f /* soft compression starts below ceiling */

struct w1_audio_dsp {
	uint32_t sample_rate;
	/* Biquad Direct Form II Transposed coefficients (HPF) */
	float b0, b1, b2, a1, a2;
	float z1, z2;
	/* Soft-knee peak limiter state */
	float knee;
	float ceiling;
	float env;
	float attack_coeff;
	float release_coeff;
	float gain; /* master linear volume [0.0, 1.0] */
};

/* Initialise HPF + soft-knee limiter for sample_rate (e.g. 16000 or 48000 Hz)
 * and hpf_hz (0 -> W1_AUDIO_DEFAULT_HPF_HZ). Returns 0 or -EINVAL. */
int w1_audio_init(struct w1_audio_dsp *dsp, uint32_t sample_rate, float hpf_hz);

/* Reset filter and limiter state (call between separate clips). */
void w1_audio_reset(struct w1_audio_dsp *dsp);

/* Set master volume in [0.0, 1.0]. */
void w1_audio_set_volume(struct w1_audio_dsp *dsp, float vol);

/* Process n mono int16 PCM samples in place (HPF -> volume -> soft limiter). */
void w1_audio_process(struct w1_audio_dsp *dsp, int16_t *pcm, size_t n);

/* Synthesise a smooth windowed notification tone (fade-in/out to avoid click)
 * of freq_hz at amp [0..1] into pcm[0..n-1] at dsp->sample_rate. */
void w1_audio_gen_tone(const struct w1_audio_dsp *dsp, int16_t *pcm, size_t n,
		       float freq_hz, float amp);

#endif
