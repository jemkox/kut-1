/*
 * w1_imu.h — 6-axis IMU: ST LSM6DSV16X (U601, I2C 0x6B, INT1 on IO3).
 * Plain C11 over two I2C callbacks, tested on the PC against a register
 * model (tests/esp32/test_imu.c).
 *
 * Watch 1 usage:
 * - Awake / active: accel 60 Hz (±4 g) + optional gyro 60 Hz (±500 dps).
 * - Always-on low-power (screen off): accel 30 Hz low-power with embedded
 *   hardware pedometer (16-bit step counter), double-tap, and relative wrist
 *   tilt routed to INT1 (wakes the ESP32 from light sleep on wrist raise or
 *   double-tap since A10 has no push button).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_IMU_H
#define W1_IMU_H

#include <stdbool.h>
#include <stdint.h>

#define W1_IMU_ADDR 0x6B

struct w1_imu_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);            /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n); /* auto-increment */
};

enum w1_imu_mode {
	W1_IMU_SLEEP_WATCH, /* 30 Hz low-power accel, gyro off, pedo + tap + tilt */
	W1_IMU_ACTIVE,      /* 60 Hz normal accel (±4 g) + 60 Hz gyro (±500 dps) */
	W1_IMU_POWER_DOWN,  /* accel + gyro off */
};

enum {
	W1_IMU_EVT_DOUBLE_TAP = 1u << 0,
	W1_IMU_EVT_SINGLE_TAP = 1u << 1,
	W1_IMU_EVT_TILT       = 1u << 2,
	W1_IMU_EVT_STEP       = 1u << 3,
};

struct w1_imu_sample {
	int32_t ax_mg, ay_mg, az_mg;       /* milli-g */
	int32_t gx_mdps, gy_mdps, gz_mdps; /* milli-deg/s */
};

struct w1_imu {
	const struct w1_imu_ops *ops;
	bool ready;
	enum w1_imu_mode mode;
	uint16_t steps;
};

/* Verify WHO_AM_I (0x70), soft-reset, configure BDU+IF_INC, enable embedded
 * pedometer + tilt + double-tap on INT1, enter W1_IMU_SLEEP_WATCH.
 * Returns 0, -EIO, -ENODEV, or -ETIMEDOUT. */
int w1_imu_init(struct w1_imu *imu, const struct w1_imu_ops *ops);

/* Switch between low-power watch mode, active 6-axis, and power-down. */
int w1_imu_set_mode(struct w1_imu *imu, enum w1_imu_mode mode);

/* Read latest accel (mg) and gyro (mdps). Returns 0 or -EIO. */
int w1_imu_read_sample(struct w1_imu *imu, struct w1_imu_sample *out);

/* Read 16-bit embedded hardware step counter (updates imu->steps). */
int w1_imu_read_steps(struct w1_imu *imu, uint16_t *steps);

/* Reset the embedded hardware step counter to zero. */
int w1_imu_reset_steps(struct w1_imu *imu);

/* Poll tap & embedded-function interrupt sources; returns W1_IMU_EVT_* mask
 * in *events. Returns 0 or -EIO. */
int w1_imu_poll_events(struct w1_imu *imu, uint8_t *events);

#endif
