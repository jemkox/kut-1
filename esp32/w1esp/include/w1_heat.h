/*
 * w1_heat.h — the watch is too hot: when to stop the FPGA, when to switch off.
 *
 * The heat model (hw/watch1/sim_p130/heat.py) with everything at full power in
 * 35 C air puts the cell at 56 C and the board under the ESP32 at 62 C; a
 * normal game in 35 C air gives 41 and 42 C. The cell is 1 to 6 C cooler than
 * the board under the ESP32 in every case tried without the charger, and the
 * ESP32's own sensor reads a few degrees above that board. So the ESP32 at
 * 60 C means a cell at about 50 to 56 C, under the usual 60 C limit of a
 * Li-Po on discharge.
 *
 * Three sources, any of them may be missing: the ESP32's die, the skin sensor
 * on the back (43 C is the usual limit for metal or plastic that stays on the
 * skin), and the charger chip's own thermistor check on the cell, which says
 * "out of range" without saying hot or cold.
 *
 * Plain C, tested on the PC (tests/esp32/test_heat.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_HEAT_H
#define W1_HEAT_H

#include <stdbool.h>
#include <stdint.h>

#define W1_HEAT_DIE_HOT_MC   60000      /* stop the FPGA */
#define W1_HEAT_DIE_OK_MC    50000      /* games again */
#define W1_HEAT_DIE_CRIT_MC  75000      /* switch the watch off */
#define W1_HEAT_DIE_CRIT_OK  70000
#define W1_HEAT_SKIN_HOT_MC  43000
#define W1_HEAT_SKIN_OK_MC   40000
/* the cell's thermistor is out of range: hot, not cold, above these */
#define W1_HEAT_DIE_WARM_MC  50000
#define W1_HEAT_SKIN_WARM_MC 38000
/* updates in a row before a change: one bad reading does nothing */
#define W1_HEAT_N            3
#define W1_HEAT_N_CRIT       6

enum w1_heat_state {
	W1_HEAT_OK,
	W1_HEAT_HOT,            /* the FPGA off, and stays off */
	W1_HEAT_CRIT,           /* the whole watch off */
};

struct w1_heat_in {
	bool have_die, have_skin;
	int32_t die_mc, skin_mc;        /* thousandths of a degree C */
	bool cell_out;                  /* the charger chip: cell too hot or too cold */
};

struct w1_heat {
	enum w1_heat_state state;
	uint8_t n_hot, n_cool, n_crit;
};

/* zeroed at the start; call every few seconds */
enum w1_heat_state w1_heat_update(struct w1_heat *h, const struct w1_heat_in *in);

#endif
