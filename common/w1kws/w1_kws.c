/*
 * w1_kws.c — the voice-command network (w1_kws.h). Plain C; the inner loop
 * is a dot product of int8 vectors, which compilers vectorise (the
 * ESP32-S3's and the PC's) or which a port can replace with its own (DOT4
 * on w1_cpu, bench/ai/kws.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_kws.h"

/* y[o] = relu((b[o] + w[o] . x) >> sh), saturated to int8; or the raw sums */
static void layer(const int8_t *w, const int32_t *b, const int8_t *x, int n_in, int n_out,
		  int sh, int8_t *y, int32_t *raw)
{
	for (int o = 0; o < n_out; o++) {
		const int8_t *wr = w + o * n_in;
		int32_t s = b[o];

		for (int i = 0; i < n_in; i++) {
			s += wr[i] * x[i];
		}
		if (raw) {
			raw[o] = s;
		} else {
			s >>= sh;
			if (s < 0) {
				s = 0;
			}
			y[o] = (int8_t)(s > 127 ? 127 : s);
		}
	}
}

struct w1_kws_result w1_kws_classify(const struct w1_kws_model *m,
				     const int8_t x[W1_KWS_N_IN], int32_t *scores)
{
	static int8_t h1[W1_KWS_N_H], h2[W1_KWS_N_H];
	int32_t out[W1_KWS_N_MAX] = {0};
	struct w1_kws_result r = {0, 0, 0};
	int second = -1;

	layer(m->w1, m->b1, x, W1_KWS_N_IN, W1_KWS_N_H, m->sh1, h1, 0);
	layer(m->w2, m->b2, h1, W1_KWS_N_H, W1_KWS_N_H, m->sh2, h2, 0);
	layer(m->w3, m->b3, h2, W1_KWS_N_H, m->n_out, 0, 0, out);
	for (int o = 1; o < m->n_out; o++) {
		if (out[o] > out[r.cls]) {
			r.cls = o;
		}
	}
	for (int o = 0; o < m->n_out; o++) {
		if (o != r.cls && (second < 0 || out[o] > out[second])) {
			second = o;
		}
		if (scores) {
			scores[o] = out[o];
		}
	}
	r.score = out[r.cls];
	r.margin = out[r.cls] - out[second];
	return r;
}
