/*
 * w1_kws.h — the voice-command network for any processor (docs/watch1/AI.md):
 * 49 frames x 10 MFCC (w1_mfcc.h), padded to 496 int8 features, then
 * 496 -> 256 -> 256 -> N classes with ReLU, int8 weights and activations,
 * int32 sums, each hidden layer requantised by a shift. Bit-exact with
 * tools/kws_train.py's int8 model and bench/ai/kws.c. The model's arrays come
 * from tools/kws_c_model.py.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_KWS_H
#define W1_KWS_H

#include <stdint.h>

#define W1_KWS_N_IN   496
#define W1_KWS_N_H    256
#define W1_KWS_N_MAX  32                    /* classes, at most */

struct w1_kws_model {
	int n_out;
	int sh1, sh2;
	const int8_t *w1, *w2, *w3;             /* [N_H][N_IN], [N_H][N_H], [n_out][N_H] */
	const int32_t *b1, *b2, *b3;
	const char *const *names;               /* "_silence_", "_unknown_", the words */
};

struct w1_kws_result {
	int cls;                                /* the best class */
	int32_t score, margin;                  /* its score, and its lead over the second */
};

/* one inference; scores (n_out of them) may be NULL */
struct w1_kws_result w1_kws_classify(const struct w1_kws_model *m,
				     const int8_t x[W1_KWS_N_IN], int32_t *scores);

#endif
