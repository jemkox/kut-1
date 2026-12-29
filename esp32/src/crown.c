/*
 * crown.c — the turning crown: U603 (TMAG5273A1, I2C 0x35) reads the magnet
 * on the A10 crown's axle. Logic: w1esp/w1_crown.c. Awake it is polled every
 * 20 ms and the detents go to the face (lite_crown); while the watch is idle
 * the chip watches the magnet itself and pulls HALL_INT_N, which reaches the
 * ESP32 as the expander's EXP_INT_N and wakes it (src/sleep.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>

#include "crown.h"
#include "hal.h"
#include "haptics.h"
#include "lite.h"
#include "sleep.h"
#include "w1_crown.h"
#include "w1_haptic.h"

LOG_MODULE_REGISTER(w1_crown, LOG_LEVEL_INF);

#define POLL_MS 20
#define FPGA DT_NODELABEL(w1_fpga)

#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_crown))
static const struct i2c_dt_spec dev = I2C_DT_SPEC_GET(DT_NODELABEL(w1_crown));
static const struct gpio_dt_spec cint = GPIO_DT_SPEC_GET_OR(FPGA, crown_int_gpios, {0});
static struct gpio_callback cint_cb;
static struct w1_crown c;
static int64_t next_poll;
static bool told_cal, told_learned, held_in_game;

static int i2c_wr(void *ctx, uint8_t reg, uint8_t v)
{
	ARG_UNUSED(ctx);
	return i2c_reg_write_byte_dt(&dev, reg, v);
}

static int i2c_rd(void *ctx, uint8_t reg, uint8_t *b, uint8_t n)
{
	ARG_UNUSED(ctx);
	return i2c_burst_read_dt(&dev, reg, b, n);
}

static const struct w1_crown_ops ops = {NULL, i2c_wr, i2c_rd};

static void cint_isr(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	hal_wake();
}

int crown_init(void)
{
	int r;

	if (!device_is_ready(dev.bus)) {
		return -ENODEV;
	}
	r = w1_crown_init(&c, &ops);
	if (r) {
		LOG_ERR("TMAG5273 (crown) not set up (%d)", r);
		return r;
	}
	if (cint.port && gpio_is_ready_dt(&cint) && gpio_pin_configure_dt(&cint, GPIO_INPUT) == 0 &&
	    gpio_pin_interrupt_configure_dt(&cint, GPIO_INT_EDGE_TO_ACTIVE) == 0) {
		gpio_init_callback(&cint_cb, cint_isr, BIT(cint.pin));
		gpio_add_callback(cint.port, &cint_cb);
#if DT_NODE_HAS_PROP(DT_NODELABEL(w1_exp), interrupt_gpios)
		w1_sleep_wake_pin(DT_GPIO_PIN(DT_NODELABEL(w1_exp), interrupt_gpios));
#endif
	} else {
		LOG_WRN("crown INT not wired: no wake on turn");
	}
	{
		struct w1_crown_cal k;

		hal_get_crowncal(&k);
		w1_crown_load(&c, &k);
	}
	LOG_INF("crown sensor up%s", w1_crown_calibrated(&c) ? "" : ": turn it five turns to learn the magnet");
	next_poll = k_uptime_get() + POLL_MS;
	return 0;
}

void crown_poll(bool idle, bool to_face)
{
	int steps;

	if (!c.ready) {
		return;
	}
	if (idle) {
		if (!c.asleep) {
			int r = w1_crown_sleep(&c);

			if (r) {
				LOG_WRN("crown wake-on-turn not armed (%d)", r);
				c.asleep = true;        /* do not retry every pass */
			}
		} else if (cint.port && gpio_pin_get_dt(&cint) == 1) {
			/* a turn crossed the threshold: wake the face */
			w1_crown_wake(&c);
			lite_crown(0);
		}
		return;
	}
	if (c.asleep) {
		if (w1_crown_wake(&c) != 0) {
			LOG_WRN("TMAG5273 not answering");
			return;
		}
		next_poll = k_uptime_get() + POLL_MS;
	}
	if (k_uptime_get() < next_poll) {
		return;
	}
	next_poll = k_uptime_get() + POLL_MS;
	if (w1_crown_poll(&c, &steps) != 0) {
		LOG_WRN("TMAG5273 not answering");
		return;
	}
	if (!told_cal && w1_crown_calibrated(&c)) {
		told_cal = true;
		LOG_INF("crown: magnet learned (Y %d..%d, Z %d..%d)", c.cal.ymin, c.cal.ymax, c.cal.zmin,
			c.cal.zmax);
	}
	switch (w1_crown_press(&c, k_uptime_get_32())) {
	case W1_CROWN_DOWN:
		haptics_play(W1_FX_STRONG_CLICK, 0);    /* the click is the motor */
		break;
	case W1_CROWN_SHORT:
		if (to_face) {
			lite_crown_press(false);
		}
		break;
	case W1_CROWN_LONG:
		haptics_play(W1_FX_DOUBLE_CLICK, 0);
		if (to_face) {
			lite_crown_press(true);
		} else {
			held_in_game = true;
		}
		break;
	default:
		break;
	}
	{
		struct w1_crown_cal k;

		if (w1_crown_learned(&c, &k)) {
			hal_set_crowncal(&k);
			if (!told_learned) {
				told_learned = true;
				LOG_INF("crown: pushing it works now");
			}
		}
	}
	if (steps && to_face) {
		lite_crown(steps);
	}
}

bool crown_held_in_game(void)
{
	bool h = held_in_game;

	held_in_game = false;
	return h;
}

int crown_field(float *y_ut, float *z_ut)
{
	return w1_crown_field(&c, y_ut, z_ut);
}
#else
int crown_init(void)
{
	return -ENODEV;
}

bool crown_held_in_game(void)
{
	return false;
}

int crown_field(float *y_ut, float *z_ut)
{
	ARG_UNUSED(y_ut);
	ARG_UNUSED(z_ut);
	return -ENODEV;
}

void crown_poll(bool idle, bool to_face)
{
	ARG_UNUSED(idle);
	ARG_UNUSED(to_face);
}
#endif
