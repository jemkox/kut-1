/*
 * w1_compass.h — 3-axis magnetometer: Bosch BMM150 (U602, I2C 0x12).
 * KUT-1 straps: CSB high, SDO low -> I2C address 0x12 (verified 2026-12-19).
 * Plain C11 over two I2C callbacks, tested on the PC against a register
 * model (tests/esp32/test_compass.c).
 *
 * Implements Bosch Sensortec's integer factory-trim compensation formulas
 * (outputs in microtesla, plus 0..360 deg flat heading) and hard-iron offset
 * subtraction (important on KUT-1 because of the nearby crown magnet and LRA).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_COMPASS_H
#define W1_COMPASS_H

#include <stdbool.h>
#include <stdint.h>

#define W1_COMPASS_ADDR 0x12

struct w1_compass_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);            /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n); /* auto-increment */
	void (*sleep_ms)(void *ctx, uint32_t ms);                     /* optional: >=3 ms BMM150 wakeup */
};

struct w1_compass_trim {
	int8_t dig_x1, dig_y1, dig_x2, dig_y2;
	uint16_t dig_z1;
	int16_t dig_z2, dig_z3, dig_z4;
	uint8_t dig_xy1;
	int8_t dig_xy2;
	uint16_t dig_xyz1;
};

struct w1_compass_sample {
	float x_ut, y_ut, z_ut; /* compensated field in microtesla */
	uint16_t rhall;
	bool overflow;          /* true if ADC saturated on any axis */
};

struct w1_compass {
	const struct w1_compass_ops *ops;
	bool ready;
	struct w1_compass_trim trim;
	float hard_iron_x, hard_iron_y, hard_iron_z; /* subtracted in uT */
};

/* Wake from suspend (POWER_CONTROL=0x01), verify CHIP_ID=0x32, load NVM trim,
 * configure Regular preset (REP_XY=4 -> 9 reps, REP_Z=14 -> 15 reps), and
 * enter sleep mode ready for forced or normal conversions.
 * Returns 0, -EIO, or -ENODEV. */
int w1_compass_init(struct w1_compass *m, const struct w1_compass_ops *ops);

/* Trigger a single forced measurement (low power between compass reads). */
int w1_compass_trigger(struct w1_compass *m);

/* Enter continuous normal mode (10 Hz) or sleep mode. */
int w1_compass_set_normal(struct w1_compass *m, bool enable);

/* Enter deep suspend (~1 uA). Call w1_compass_init to wake again. */
int w1_compass_suspend(struct w1_compass *m);

/* Read X/Y/Z/RHALL registers and apply Bosch trim compensation + hard-iron
 * offsets. Returns 0, -EAGAIN (data not ready), or -EIO. */
int w1_compass_read(struct w1_compass *m, struct w1_compass_sample *out);

/* Set calibrated hard-iron offsets in microtesla (subtracted on read). */
void w1_compass_set_offset(struct w1_compass *m, float ox, float oy, float oz);

/* Flat heading in degrees [0, 360), 0 = +Y North, 90 = +X East. */
float w1_compass_heading_deg(const struct w1_compass_sample *s);

#endif
