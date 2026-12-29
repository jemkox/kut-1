/*
 * charger.h — the BQ25180 on the always-on I2C bus (charger.c, w1esp/w1_charger.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef CHARGER_H
#define CHARGER_H

#include <stdbool.h>

/* writes the watch's settings; 0, or <0 (also -ENODEV on a board without the chip) */
int charger_init(void);
/* in the main loop: every few seconds, logs changes and restores lost settings */
void charger_poll(void);
/* from any thread: the next poll turns the whole watch off (only the charger
 * wakes it), or says on the face why not */
void charger_request_power_off(void);
/* the charger is connected, at the last poll (every 5 s) */
bool charger_present(void);
/* the cell is too hot or too cold, by its thermistor, at the last poll */
bool charger_cell_out(void);

#endif
