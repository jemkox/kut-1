/*
 * charger.c — the BQ25180 on the always-on I2C bus: the chip charges at its
 * power-up defaults (10 mA, TS on) until this runs. Logic: w1esp/w1_charger.c.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

#include "charger.h"
#include "lite.h"
#include "w1_charger.h"

LOG_MODULE_REGISTER(w1_charger, LOG_LEVEL_INF);

#define POLL_MS 5000

#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_charger))
static const struct i2c_dt_spec chg = I2C_DT_SPEC_GET(DT_NODELABEL(w1_charger));
static struct w1_charger c;
static int64_t next_poll;
static struct w1_charger_status last;
static atomic_t off_req;

static int i2c_wr(void *ctx, uint8_t reg, uint8_t v)
{
	ARG_UNUSED(ctx);
	return i2c_reg_write_byte_dt(&chg, reg, v);
}

static int i2c_rd(void *ctx, uint8_t reg, uint8_t *v)
{
	ARG_UNUSED(ctx);
	return i2c_reg_read_byte_dt(&chg, reg, v);
}

static const struct w1_charger_ops ops = {NULL, i2c_wr, i2c_rd};

int charger_init(void)
{
	int r;

	if (!device_is_ready(chg.bus)) {
		return -ENODEV;
	}
	r = w1_charger_init(&c, &ops);
	if (r) {
		LOG_ERR("BQ25180 setup failed (%d)", r);
	} else {
		LOG_INF("BQ25180 set: 4.20 V, watch settings");
	}
	next_poll = k_uptime_get() + POLL_MS;
	return r;
}

void charger_poll(void)
{
	struct w1_charger_status s;

	if (atomic_cas(&off_req, 1, 0)) {
		int r = c.ops ? w1_charger_power_off(&c) : -ENODEV;

		if (r == -EBUSY) {
			lite_notify("Power", "On the charger", "Take it off first, then power off.");
		} else if (r) {
			LOG_ERR("power off failed (%d)", r);
			lite_notify("Power", "Could not power off", "The charger chip did not answer.");
		} else {
			LOG_INF("power off");
		}
	}
	if (!c.ops || k_uptime_get() < next_poll) {
		return;
	}
	next_poll = k_uptime_get() + POLL_MS;
	if (!c.ready) {
		/* keep trying: once its watchdog is set, 160 s of silence
		 * power-cycles the watch */
		w1_charger_init(&c, &ops);
		return;
	}
	if (w1_charger_poll(&c, &s) != 0) {
		LOG_WRN("BQ25180 not answering");
		return;
	}
	if (s.restored) {
		LOG_WRN("BQ25180 had lost its settings: written again");
	}
	if (s.faults) {
		LOG_WRN("charger faults %04x", s.faults);
	}
	if (s.state != last.state || s.vin_good != last.vin_good) {
		LOG_INF("charger: vin %d, state %d", s.vin_good, s.state);
	}
	last = s;
}

void charger_request_power_off(void)
{
	atomic_set(&off_req, 1);
}

bool charger_present(void)
{
	return last.vin_good;
}

bool charger_cell_out(void)
{
	return !IS_ENABLED(CONFIG_W1_CHG_NO_NTC) && last.ts == W1_CHG_TS_OUT;
}
#else
int charger_init(void)
{
	return -ENODEV;
}

void charger_poll(void)
{
}

void charger_request_power_off(void)
{
}

bool charger_present(void)
{
	return false;
}

bool charger_cell_out(void)
{
	return false;
}
#endif
