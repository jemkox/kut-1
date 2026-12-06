/*
 * mfcc_main.c — common/w1kws/w1_mfcc.c on the PC for tests/kws/test_mfcc.py:
 * reads N clips of 16000 int16 samples from stdin, writes N x 496 int8.
 *   mfcc_main IN_SCALE < clips.raw > features.raw
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include "w1_mfcc.h"

int main(int argc, char **argv)
{
	static int16_t a[W1_MFCC_SAMPLES];
	int8_t q[W1_MFCC_OUT];
	float scale = argc > 1 ? strtof(argv[1], NULL) : 1.0f;

	w1_mfcc_init();
	while (fread(a, sizeof(a[0]), W1_MFCC_SAMPLES, stdin) == W1_MFCC_SAMPLES) {
		w1_mfcc_q8(a, scale, q);
		fwrite(q, 1, sizeof(q), stdout);
	}
	return 0;
}
