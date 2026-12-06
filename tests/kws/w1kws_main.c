/* w1kws_main.c — common/w1kws/w1_kws.c on the PC for tests/kws/test_w1kws.py:
 * reads N clips (int32 n, then n x 496 int8) and prints, a line a clip, the
 * class and every score. The model is the generated `kws_test_model`.
 * SPDX-License-Identifier: Apache-2.0 */
#include <stdio.h>
#include <stdlib.h>
#include "w1_kws.h"

extern const struct w1_kws_model kws_test_model;

int main(int argc, char **argv)
{
	FILE *f = argc > 1 ? fopen(argv[1], "rb") : NULL;
	int32_t n, sc[W1_KWS_N_MAX];
	int8_t x[W1_KWS_N_IN];

	if (!f || fread(&n, 4, 1, f) != 1) {
		return 2;
	}
	for (int i = 0; i < n; i++) {
		if (fread(x, 1, sizeof(x), f) != sizeof(x)) {
			return 2;
		}
		struct w1_kws_result r = w1_kws_classify(&kws_test_model, x, sc);
		printf("%d", r.cls);
		for (int o = 0; o < kws_test_model.n_out; o++) {
			printf(" %d", (int)sc[o]);
		}
		printf("\n");
	}
	return 0;
}
