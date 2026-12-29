/*
 * sensors.h — KUT-1 sensor manager (Zephyr glue over w1esp/ pure-C11 drivers):
 *   - LSM6DSV16X IMU (0x6B, INT1 on IO3): pedometer, double-tap & wrist-tilt wake
 *   - MAX17048 fuel gauge (0x36): VBAT mV, SOC 0.1%, charge rate, low-SOC alert
 *   - BMM150 compass (0x12): on-demand forced read (suspended otherwise, ~1 uA)
 *   - MAXM86161 PPG (0x62, PPG_LDO_EN on expander P1_3): on-demand HR / SpO2
 *   - MAX30208 skin temp (0x51): polled single-shot (GPIO0 high-Z 0x51-safe)
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef SENSORS_H
#define SENSORS_H

#include <stdbool.h>
#include <stdint.h>

struct sensors_state {
	bool have_gauge;
	uint16_t vcell_mv;
	uint16_t soc_deci_pct; /* 0..1000 (0.1% units) */
	uint8_t fuel_n;        /* counts the gauge's readings */
	int16_t crate_deci_ph;
	bool have_imu;
	uint16_t steps;
	bool have_temp;
	int32_t skin_temp_mc;  /* millidegrees C */
};

void sensors_init(void);
void sensors_poll(bool idle);
void sensors_snapshot(struct sensors_state *out);

#endif
