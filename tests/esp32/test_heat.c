/*
 * test_heat.c — the overheating cut-off (esp32/w1esp/w1_heat.c), with the
 * heat model's cases (hw/watch1/sim_p130/heat.py) as inputs. Part of
 * `make esp_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_heat.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct w1_heat h;

static enum w1_heat_state run(int n, double die, double skin, bool cell_out)
{
	const struct w1_heat_in in = {
		.have_die = die > -50, .have_skin = skin > -50, .cell_out = cell_out,
		.die_mc = (int32_t)(die * 1000), .skin_mc = (int32_t)(skin * 1000),
	};
	enum w1_heat_state s = h.state;

	while (n--) {
		s = w1_heat_update(&h, &in);
	}
	return s;
}

static void fresh(void)
{
	memset(&h, 0, sizeof(h));
}

#define NONE -100

int main(void)
{
	/* normal use never stops a game: the board under the ESP32 in the heat
	 * model, plus 3 C for the die */
	fresh();
	CHECK(run(100, 37, 33.4, false) == W1_HEAT_OK);         /* the face, 25 C */
	CHECK(run(100, 41, 35.6, false) == W1_HEAT_OK);         /* a game, 25 C */
	CHECK(run(100, 45.2, 38.1, false) == W1_HEAT_OK);       /* a game, 35 C */
	CHECK(run(100, 48, 39.6, false) == W1_HEAT_OK);         /* the face in the sun, 50 C */
	CHECK(run(100, 40, 38, true) == W1_HEAT_OK);            /* the cell's sensor cut off */
	CHECK(run(100, -5, 10, true) == W1_HEAT_OK);            /* a cold cell */

	/* everything flat out in 35 C: the FPGA goes off, and not for one reading */
	fresh();
	CHECK(run(1, 65.4, 42, false) == W1_HEAT_OK);
	CHECK(run(1, 45, 38, false) == W1_HEAT_OK);
	CHECK(run(2, 65.4, 42, false) == W1_HEAT_OK);
	CHECK(run(1, 65.4, 42, false) == W1_HEAT_HOT);
	/* stays off until it has really cooled */
	CHECK(run(50, 55, 41, false) == W1_HEAT_HOT);
	CHECK(run(50, 49, 41, false) == W1_HEAT_HOT);           /* the back still warm */
	CHECK(run(2, 49, 39, false) == W1_HEAT_HOT);
	CHECK(run(1, 49, 39, false) == W1_HEAT_OK);

	/* the back alone, and the cell's thermistor alone */
	fresh();
	CHECK(run(3, 50, 43.5, false) == W1_HEAT_HOT);
	fresh();
	CHECK(run(3, 55, 40, true) == W1_HEAT_HOT);
	CHECK(run(9, 51, 39, true) == W1_HEAT_HOT);
	CHECK(run(3, 45, 39, true) == W1_HEAT_OK);

	/* hotter still: off, but not for one reading */
	fresh();
	CHECK(run(1, 90, 45, false) == W1_HEAT_OK);
	CHECK(run(4, 90, 45, false) == W1_HEAT_HOT);
	CHECK(run(1, 90, 45, false) == W1_HEAT_CRIT);
	CHECK(run(9, 72, 45, false) == W1_HEAT_CRIT);
	CHECK(run(1, 69, 45, false) == W1_HEAT_HOT);
	CHECK(run(3, 40, 35, false) == W1_HEAT_OK);

	/* sensors missing: one is enough, none changes nothing */
	fresh();
	CHECK(run(3, 61, NONE, false) == W1_HEAT_HOT);
	CHECK(run(100, NONE, NONE, false) == W1_HEAT_HOT);
	CHECK(run(3, 40, NONE, false) == W1_HEAT_OK);
	fresh();
	CHECK(run(3, NONE, 44, false) == W1_HEAT_HOT);
	fresh();
	CHECK(run(3, NONE, 38.5, true) == W1_HEAT_HOT);
	fresh();
	CHECK(run(9, NONE, NONE, true) == W1_HEAT_OK);
	/* long runs do not wrap the counters */
	fresh();
	CHECK(run(1000, 61, 40, false) == W1_HEAT_HOT);
	CHECK(run(1000, 76, 40, false) == W1_HEAT_CRIT);

	printf("%d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("TEST PASSED\n");
	}
	return fails != 0;
}
