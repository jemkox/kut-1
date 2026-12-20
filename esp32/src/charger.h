/*
 * charger.h — the BQ25180 on the always-on I2C bus (charger.c, w1esp/w1_charger.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef CHARGER_H
#define CHARGER_H

/* writes the watch's settings; 0, or <0 (also -ENODEV on a board without the chip) */
int charger_init(void);
/* in the main loop: every few seconds, logs changes and restores lost settings */
void charger_poll(void);

#endif
