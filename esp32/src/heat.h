/*
 * heat.h — is the watch too hot? (heat.c, w1esp/w1_heat.c)
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef HEAT_H
#define HEAT_H

#include <stdbool.h>
#include <stdint.h>

#include "w1_heat.h"

void heat_init(void);
/* in the main loop. idle: the screen and the FPGA are off (looks once a
 * minute instead of every 5 s) */
enum w1_heat_state heat_poll(bool idle);
/* the ESP32's own temperature in thousandths of a degree C, or INT32_MIN */
int32_t heat_die_mc(void);

#endif
