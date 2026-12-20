/*
 * w1_temp.h — Skin temperature sensor: Analog Devices MAX30208 (U702, back
 * flex, I2C 0x51). R609 (100k to 3V3_AO) pulls GPIO0/TEMP_INT_N high over
 * the internal 1M pull-down -> 0x51 at boot (STATUS B6).
 *
 * Address-safety rule (STATUS B6): this driver uses single-shot polled
 * conversions and leaves GPIO0_MODE = 0x00 (high-Z input, never driving
 * GPIO0 low as INTB) unless explicitly verified on hardware that asserting
 * TEMP_INT_N does not dynamically shift the I2C address from 0x51 to 0x50.
 * Plain C11 over two I2C callbacks, tested on the PC (tests/esp32/test_temp.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_TEMP_H
#define W1_TEMP_H

#include <stdbool.h>
#include <stdint.h>

#define W1_TEMP_ADDR 0x51

struct w1_temp_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);            /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n); /* burst read */
};

struct w1_temp {
	const struct w1_temp_ops *ops;
	bool ready;
};

/* Verify PART_ID (0x30), soft-reset, keep GPIO0 high-Z (0x51 safe), flush FIFO.
 * Returns 0, -EIO, -ENODEV, or -ETIMEDOUT. */
int w1_temp_init(struct w1_temp *t, const struct w1_temp_ops *ops);

/* Trigger a single-shot temperature conversion (~15 ms in hardware). */
int w1_temp_trigger(struct w1_temp *t);

/* Read latest conversion in millidegrees Celsius (0.005 C/LSB = 5 mC/LSB).
 * Returns 0, -EAGAIN (not ready / FIFO empty), or -EIO. */
int w1_temp_read_mc(struct w1_temp *t, int32_t *temp_mc);

#endif
