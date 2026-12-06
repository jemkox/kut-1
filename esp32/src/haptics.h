/*
 * haptics.h — the vibration motor on the ESP32 (haptics.c, w1esp/w1_haptic.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef HAPTICS_H
#define HAPTICS_H

#include <stdint.h>

/* calibrates the LRA (about a second); 0 or <0 */
int haptics_init(void);
/* an effect from the DRV2605L library, repeat + 1 times (255: until stopped) */
void haptics_play(uint8_t effect, uint8_t repeat);
void haptics_stop(void);
/* in the main loop */
void haptics_poll(void);

#endif
