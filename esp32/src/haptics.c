/*
 * haptics.c — the DRV2605L on the always-on I2C bus (contract §7.4), for the
 * FPGA's HAPTIC message and the ESP32's own alerts (phone.c). The chip's
 * logic is w1esp/w1_haptic.c.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

#include "haptics.h"
#include "w1_haptic.h"

LOG_MODULE_REGISTER(w1_haptic, LOG_LEVEL_INF);

static const struct i2c_dt_spec drv =
	I2C_DT_SPEC_GET(DT_PHANDLE(DT_NODELABEL(w1_fpga), haptic));
static struct w1_haptic h;

static int i2c_wr(void *c, uint8_t reg, uint8_t v)
{
	ARG_UNUSED(c);
	return i2c_reg_write_byte_dt(&drv, reg, v);
}

static int i2c_rd(void *c, uint8_t reg, uint8_t *v)
{
	ARG_UNUSED(c);
	return i2c_reg_read_byte_dt(&drv, reg, v);
}

static void sleep_ms(void *c, uint32_t ms)
{
	ARG_UNUSED(c);
	k_msleep(ms);
}

static const struct w1_haptic_ops ops = {NULL, i2c_wr, i2c_rd, sleep_ms};

int haptics_init(void)
{
	int r;

	if (!device_is_ready(drv.bus)) {
		return -ENODEV;
	}
	r = w1_haptic_init(&h, &ops, &w1_haptic_lra0825);
	if (r == -EAGAIN) {
		LOG_ERR("LRA calibration failed: no motor, or its numbers are wrong");
	} else if (r) {
		LOG_ERR("no DRV2605L (%d)", r);
	} else {
		LOG_INF("LRA calibrated: comp %02x, back-EMF %02x, gain %u", h.cal_comp, h.cal_bemf,
			h.bemf_gain);
	}
	return r;
}

void haptics_play(uint8_t effect, uint8_t repeat)
{
	if (w1_haptic_play(&h, effect, repeat) != 0) {
		LOG_DBG("haptic effect %u not played", effect);
	}
}

void haptics_stop(void)
{
	w1_haptic_stop(&h);
}

void haptics_poll(void)
{
	w1_haptic_poll(&h);
}
