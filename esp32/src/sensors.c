/*
 * sensors.c — Zephyr glue wiring all five KUT-1 B8 I2C sensor drivers:
 *   w1_imu (LSM6DSV16X 0x6B), w1_compass (BMM150 0x12), w1_gauge (MAX17048
 *   0x36), w1_ppg (MAXM86161 0x62), w1_temp (MAX30208 0x51).
 *
 * Each chip is guarded by DT_NODE_HAS_STATUS_OKAY so devkitc/waveshare builds
 * without these sensors compile cleanly as no-ops.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdlib.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>

#include "hal.h"
#include "lite.h"
#include "sensors.h"
#include "sleep.h"
#include "w1_imu.h"
#include "w1_compass.h"
#include "w1_gauge.h"
#include "w1_ppg.h"
#include "w1_temp.h"

LOG_MODULE_REGISTER(w1_sensors, LOG_LEVEL_INF);

static struct sensors_state st;

/* ---- LSM6DSV16X IMU (0x6B, INT1 on GPIO3) ---- */
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_imu))
static const struct i2c_dt_spec imu_dev = I2C_DT_SPEC_GET(DT_NODELABEL(w1_imu));
static const struct device *const imu_gpio = DEVICE_DT_GET(DT_NODELABEL(gpio0));
#define IMU_INT1_PIN 3
static struct gpio_callback imu_cb;
static struct w1_imu imu;
static int64_t imu_next_step_ms;

static int imu_wr(void *ctx, uint8_t reg, uint8_t v)
{
	ARG_UNUSED(ctx);
	return i2c_reg_write_byte_dt(&imu_dev, reg, v);
}

static int imu_rd(void *ctx, uint8_t reg, uint8_t *b, uint8_t n)
{
	ARG_UNUSED(ctx);
	return i2c_burst_read_dt(&imu_dev, reg, b, n);
}

static const struct w1_imu_ops imu_ops = {NULL, imu_wr, imu_rd};

static void imu_isr(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	hal_wake();
}

static void imu_setup(void)
{
	int r;

	if (!device_is_ready(imu_dev.bus)) {
		return;
	}
	r = w1_imu_init(&imu, &imu_ops);
	if (r != 0) {
		LOG_ERR("LSM6DSV16X init failed (%d)", r);
		return;
	}
	st.have_imu = true;
	if (device_is_ready(imu_gpio) &&
	    gpio_pin_configure(imu_gpio, IMU_INT1_PIN, GPIO_INPUT) == 0 &&
	    gpio_pin_interrupt_configure(imu_gpio, IMU_INT1_PIN, GPIO_INT_EDGE_RISING) == 0) {
		gpio_init_callback(&imu_cb, imu_isr, BIT(IMU_INT1_PIN));
		gpio_add_callback(imu_gpio, &imu_cb);
		/* LSM6DSV16X INT1 (GPIO3) is active-HIGH (rests LOW when idle) */
		w1_sleep_wake_pin_level(IMU_INT1_PIN, true);
	}
	imu_next_step_ms = k_uptime_get() + 5000;
	LOG_INF("LSM6DSV16X ready (30 Hz LP1 pedometer + double-tap + wrist-tilt)");
}

static void imu_service(bool idle)
{
	uint8_t ev = 0;
	int64_t now = k_uptime_get();

	if (!imu.ready) {
		return;
	}
	if (w1_imu_poll_events(&imu, &ev) == 0 &&
	    (ev & (W1_IMU_EVT_DOUBLE_TAP | W1_IMU_EVT_TILT))) {
		if (idle) {
			/* Wake the Lite watch face without scrolling */
			lite_crown(0);
		}
	}
	if (now >= imu_next_step_ms) {
		uint16_t steps = 0;

		imu_next_step_ms = now + (idle ? 30000 : 5000);
		if (w1_imu_read_steps(&imu, &steps) == 0) {
			st.steps = steps;
		}
	}
}
#else
static void imu_setup(void) {}
static void imu_service(bool idle) { ARG_UNUSED(idle); }
#endif

/* ---- MAX17048 fuel gauge (0x36) ---- */
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_fuel))
static const struct i2c_dt_spec fuel_dev = I2C_DT_SPEC_GET(DT_NODELABEL(w1_fuel));
static struct w1_gauge gauge;
static int64_t fuel_next_ms;

static int fuel_wr16(void *ctx, uint8_t reg, uint16_t v)
{
	uint8_t b[3] = {reg, (uint8_t)(v >> 8), (uint8_t)(v & 0xFFu)};

	ARG_UNUSED(ctx);
	return i2c_write_dt(&fuel_dev, b, sizeof(b));
}

static int fuel_rd16(void *ctx, uint8_t reg, uint16_t *v)
{
	uint8_t b[2];
	int r;

	ARG_UNUSED(ctx);
	r = i2c_write_read_dt(&fuel_dev, &reg, 1, b, sizeof(b));
	if (r == 0) {
		*v = ((uint16_t)b[0] << 8) | b[1];
	}
	return r;
}

static const struct w1_gauge_ops fuel_ops = {NULL, fuel_wr16, fuel_rd16};

static void fuel_setup(void)
{
	int r;

	if (!device_is_ready(fuel_dev.bus)) {
		return;
	}
	r = w1_gauge_init(&gauge, &fuel_ops, 10); /* 10% low-battery alert */
	if (r != 0) {
		LOG_ERR("MAX17048 init failed (%d)", r);
		return;
	}
	st.have_gauge = true;
	fuel_next_ms = 0; /* read immediately on first poll */
	LOG_INF("MAX17048 ready (ver 0x%04x, 10%% alert)", gauge.version);
}

static void fuel_service(bool idle)
{
	struct w1_gauge_reading rd;
	int64_t now = k_uptime_get();

	if (!gauge.ready || now < fuel_next_ms) {
		return;
	}
	fuel_next_ms = now + (idle ? 60000 : 15000);
	if (w1_gauge_read(&gauge, &rd) != 0) {
		LOG_WRN("MAX17048 read failed");
		return;
	}
	st.vcell_mv = rd.vcell_mv;
	st.soc_deci_pct = rd.soc_deci_pct;
	st.crate_deci_ph = rd.crate_deci_ph;
	if (rd.alert) {
		LOG_WRN("battery low alert: %u.%u%% (%u mV)", rd.soc_deci_pct / 10,
			rd.soc_deci_pct % 10, rd.vcell_mv);
		(void)w1_gauge_clear_alert(&gauge);
	}
}
#else
static void fuel_setup(void) {}
static void fuel_service(bool idle) { ARG_UNUSED(idle); }
#endif

/* ---- BMM150 compass (0x12, suspended between on-demand reads) ---- */
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_mag))
static const struct i2c_dt_spec mag_dev = I2C_DT_SPEC_GET(DT_NODELABEL(w1_mag));
static struct w1_compass compass;

static int mag_wr(void *ctx, uint8_t reg, uint8_t v)
{
	ARG_UNUSED(ctx);
	return i2c_reg_write_byte_dt(&mag_dev, reg, v);
}

static int mag_rd(void *ctx, uint8_t reg, uint8_t *b, uint8_t n)
{
	ARG_UNUSED(ctx);
	return i2c_burst_read_dt(&mag_dev, reg, b, n);
}

static void mag_sleep(void *ctx, uint32_t ms)
{
	ARG_UNUSED(ctx);
	k_msleep(ms);
}

static const struct w1_compass_ops mag_ops = {NULL, mag_wr, mag_rd, mag_sleep};

static void mag_setup(void)
{
	int r;

	if (!device_is_ready(mag_dev.bus)) {
		return;
	}
	r = w1_compass_init(&compass, &mag_ops);
	if (r != 0) {
		LOG_ERR("BMM150 init failed (%d)", r);
		return;
	}
	/* Stay suspended (~1 uA) until compass app or shell queries it */
	(void)w1_compass_suspend(&compass);
	LOG_INF("BMM150 verified at 0x%02x (suspended until needed)", W1_COMPASS_ADDR);
}
#else
static void mag_setup(void) {}
#endif

/* ---- MAXM86161 PPG (0x62, LDO gated on expander P1_3 = pin 11) ---- */
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_ppg))
static const struct i2c_dt_spec ppg_dev = I2C_DT_SPEC_GET(DT_NODELABEL(w1_ppg));
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_exp))
static const struct device *const ppg_exp = DEVICE_DT_GET(DT_NODELABEL(w1_exp));
#define PPG_LDO_PIN 11 /* P1_3 */
#endif
static struct w1_ppg ppg;

static int ppg_wr(void *ctx, uint8_t reg, uint8_t v)
{
	ARG_UNUSED(ctx);
	return i2c_reg_write_byte_dt(&ppg_dev, reg, v);
}

static int ppg_rd(void *ctx, uint8_t reg, uint8_t *b, uint8_t n)
{
	ARG_UNUSED(ctx);
	return i2c_burst_read_dt(&ppg_dev, reg, b, n);
}

static const struct w1_ppg_ops ppg_ops = {NULL, ppg_wr, ppg_rd};

static void ppg_power(bool on)
{
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_exp))
	if (device_is_ready(ppg_exp)) {
		gpio_pin_configure(ppg_exp, PPG_LDO_PIN,
				   on ? GPIO_OUTPUT_ACTIVE : GPIO_OUTPUT_INACTIVE);
	}
#else
	ARG_UNUSED(on);
#endif
}

static void ppg_setup(void)
{
	/* Keep PPG LDO off at boot to save quiescent current until HR/SpO2 starts */
	ppg_power(false);
}
#else
static void ppg_setup(void) {}
#endif

/* ---- MAX30208 skin temperature (0x51, polled single-shot, GPIO0 high-Z) ---- */
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_skin))
static const struct i2c_dt_spec skin_dev = I2C_DT_SPEC_GET(DT_NODELABEL(w1_skin));
static struct w1_temp skin;
static int64_t skin_next_ms;
static bool skin_pending;

static int skin_wr(void *ctx, uint8_t reg, uint8_t v)
{
	ARG_UNUSED(ctx);
	return i2c_reg_write_byte_dt(&skin_dev, reg, v);
}

static int skin_rd(void *ctx, uint8_t reg, uint8_t *b, uint8_t n)
{
	ARG_UNUSED(ctx);
	return i2c_burst_read_dt(&skin_dev, reg, b, n);
}

static const struct w1_temp_ops skin_ops = {NULL, skin_wr, skin_rd};

static void skin_setup(void)
{
	int r;

	if (!device_is_ready(skin_dev.bus)) {
		return;
	}
	r = w1_temp_init(&skin, &skin_ops);
	if (r != 0) {
		LOG_ERR("MAX30208 init failed (%d)", r);
		return;
	}
	st.have_temp = true;
	skin_next_ms = k_uptime_get() + 2000;
	LOG_INF("MAX30208 ready at 0x%02x (GPIO0 high-Z safe)", W1_TEMP_ADDR);
}

static void skin_service(void)
{
	int64_t now = k_uptime_get();

	if (!skin.ready || now < skin_next_ms) {
		return;
	}
	if (!skin_pending) {
		if (w1_temp_trigger(&skin) == 0) {
			skin_pending = true;
			skin_next_ms = now + 25; /* 15 ms typ conversion */
		} else {
			skin_next_ms = now + 60000;
		}
		return;
	}
	int32_t mc = 0;

	if (w1_temp_read_mc(&skin, &mc) == 0) {
		st.skin_temp_mc = mc;
	}
	skin_pending = false;
	skin_next_ms = now + 600000; /* every 10 min */
}
#else
static void skin_setup(void) {}
static void skin_service(void) {}
#endif

void sensors_init(void)
{
	memset(&st, 0, sizeof(st));
	imu_setup();
	fuel_setup();
	mag_setup();
	ppg_setup();
	skin_setup();
}

void sensors_poll(bool idle)
{
	imu_service(idle);
	fuel_service(idle);
	skin_service();
}

void sensors_snapshot(struct sensors_state *out)
{
	if (out) {
		*out = st;
	}
}

/* ---- shell: "sens status|imu|compass|temp|ppg" ---- */
static int cmd_sens_status(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "gauge: %s  %u mV  %u.%u%%  rate %d.%d%%/h",
		    st.have_gauge ? "ok" : "none", st.vcell_mv,
		    st.soc_deci_pct / 10, st.soc_deci_pct % 10,
		    st.crate_deci_ph / 10, abs(st.crate_deci_ph % 10));
	shell_print(sh, "imu:   %s  steps %u", st.have_imu ? "ok" : "none", st.steps);
	shell_print(sh, "skin:  %s  %d.%03d C", st.have_temp ? "ok" : "none",
		    (int)(st.skin_temp_mc / 1000), abs((int)(st.skin_temp_mc % 1000)));
	return 0;
}

static int cmd_sens_compass(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_mag))
	struct w1_compass_sample s;
	int r = w1_compass_init(&compass, &mag_ops);

	if (r == 0) {
		r = w1_compass_trigger(&compass);
		k_msleep(15);
		if (r == 0) {
			r = w1_compass_read(&compass, &s);
		}
		(void)w1_compass_suspend(&compass);
	}
	if (r != 0) {
		shell_error(sh, "compass read failed (%d)", r);
		return r;
	}
	int32_t x10 = (int32_t)(s.x_ut * 10.0f);
	int32_t y10 = (int32_t)(s.y_ut * 10.0f);
	int32_t z10 = (int32_t)(s.z_ut * 10.0f);
	int32_t h10 = (int32_t)(w1_compass_heading_deg(&s) * 10.0f);

	shell_print(sh, "B=(%d.%d, %d.%d, %d.%d) uT  heading %d.%d deg%s",
		    (int)(x10 / 10), abs((int)(x10 % 10)),
		    (int)(y10 / 10), abs((int)(y10 % 10)),
		    (int)(z10 / 10), abs((int)(z10 % 10)),
		    (int)(h10 / 10), abs((int)(h10 % 10)),
		    s.overflow ? " [OVF]" : "");
	return 0;
#else
	shell_error(sh, "no BMM150 on this board");
	return -ENODEV;
#endif
}

static int cmd_sens_ppg(const struct shell *sh, size_t argc, char **argv)
{
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_ppg))
	if (argc < 2 || strcmp(argv[1], "off") == 0) {
		(void)w1_ppg_shutdown(&ppg);
		ppg_power(false);
		shell_print(sh, "ppg off");
		return 0;
	}
	enum w1_ppg_mode m = strcmp(argv[1], "spo2") == 0 ? W1_PPG_SPO2 : W1_PPG_HR;

	ppg_power(true);
	k_msleep(5);
	int r = w1_ppg_init(&ppg, &ppg_ops);

	if (r == 0) {
		r = w1_ppg_start(&ppg, m, 15);
	}
	if (r != 0) {
		ppg_power(false);
		shell_error(sh, "ppg start failed (%d)", r);
		return r;
	}
	k_msleep(120);
	struct w1_ppg_sample buf[8];
	int n = w1_ppg_read_fifo(&ppg, buf, ARRAY_SIZE(buf));

	shell_print(sh, "ppg %s: %d samples (first tag=%u val=%u)", argv[1], n,
		    n > 0 ? buf[0].tag : 0, n > 0 ? buf[0].value : 0);
	return 0;
#else
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_error(sh, "no MAXM86161 on this board");
	return -ENODEV;
#endif
}

SHELL_STATIC_SUBCMD_SET_CREATE(sens_cmds,
	SHELL_CMD(status, NULL, "battery, steps, skin temperature", cmd_sens_status),
	SHELL_CMD(compass, NULL, "single forced BMM150 reading", cmd_sens_compass),
	SHELL_CMD_ARG(ppg, NULL, "ppg <hr|spo2|off>: MAXM86161 burst", cmd_sens_ppg, 1, 1),
	SHELL_SUBCMD_SET_END
);
SHELL_CMD_REGISTER(sens, &sens_cmds, "KUT-1 onboard sensors", NULL);
