/*
 * crown.h — the turning crown (U603 TMAG5273 on the always-on I2C bus;
 * crown.c, w1esp/w1_crown.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef CROWN_H
#define CROWN_H

#include <stdbool.h>

/* 0, or <0 (also -ENODEV on a board without the sensor) */
int crown_init(void);
/* in the main loop. idle: the screen and the FPGA are off (arm wake-on-turn,
 * slow polling); to_face: the ESP32's face has the screen (turns go to it) */
void crown_poll(bool idle, bool to_face);
/* true once after the crown was held down while a game has the screen */
bool crown_held_in_game(void);
/* any thread: the crown magnet's field at its sensor now, uT; 0 or <0 */
int crown_field(float *y_ut, float *z_ut);

#endif
