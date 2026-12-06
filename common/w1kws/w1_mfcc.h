/*
 * w1_mfcc.h — the voice model's input features on the watch: 1 s of 16 kHz
 * audio as 49 frames of 10 MFCC, quantised to the int8 the network takes
 * (bench/ai/kws.c's 496-byte input, the last 6 zero). The same steps as
 * tools/kws_features.py, which the model was trained on: 40 ms Hann frames
 * every 20 ms, 1024-point FFT, 40 mel bands 20 Hz to 4 kHz, log, DCT-II.
 * Single-precision float: meant for the ESP32-S3 (it has an FPU and the
 * microphone); tests/kws checks it against the numpy version.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_MFCC_H
#define W1_MFCC_H

#include <stdint.h>

#define W1_MFCC_SAMPLES 16000
#define W1_MFCC_FRAMES  49
#define W1_MFCC_COEFFS  10
#define W1_MFCC_OUT     496

/* builds the window, mel and DCT tables; call once */
void w1_mfcc_init(void);
/* the float features, frame-major (490 values) */
void w1_mfcc(const int16_t *audio, float *out);
/* the network's int8 input: round(feature / in_scale), saturated */
void w1_mfcc_q8(const int16_t *audio, float in_scale, int8_t out[W1_MFCC_OUT]);

#endif
