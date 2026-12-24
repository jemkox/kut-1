/*
 * heat.c — reads the temperatures for w1esp/w1_heat.c: the ESP32's own sensor,
 * the skin sensor (sensors.c) and the charger's check of the cell (charger.c).
 * main.c acts on the answer.
 *
 * The ESP32's sensor is powered only for the reading: Zephyr's driver leaves
 * it on, which light sleep would pay for, and it does not set the range again
 * after a sleep. So the driver only brings in the HAL code here.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/devicetree.h>
#include <zephyr/logging/log.h>

#include "charger.h"
#include "heat.h"
#include "sensors.h"

LOG_MODULE_REGISTER(w1_heat, LOG_LEVEL_INF);

#define POLL_MS      5000
#define POLL_IDLE_MS 60000

static struct w1_heat heat;
static int64_t next_ms;
static int32_t die_mc = INT32_MIN;

#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(coretemp))
#include <driver/temp_sensor.h>
#include <esp_efuse_rtc_calib.h>
#include <esp_private/sar_periph_ctrl.h>
#include <hal/temperature_sensor_ll.h>

/* the range -10..80 C: its index in the HAL's table and its register value.
 * Outside it temp_sensor_get_raw_value changes to the next range itself. */
#define RANGE_IDX TSENS_DAC_L2
#define RANGE_REG 15

static float die_cal;

static void die_init(void)
{
	(void)temp_sensor_stop();       /* the driver started it */
	(void)esp_efuse_rtc_calib_get_tsens_val(&die_cal);
}

static int32_t die_read(void)
{
	int c;

	temperature_sensor_power_acquire();
	temperature_sensor_ll_set_range(RANGE_REG);
	temp_sensor_sync_tsens_idx(RANGE_IDX);
	k_msleep(2);                    /* the HAL asks for 300 us after a range change */
	c = temp_sensor_get_raw_value(NULL);
	temperature_sensor_power_release();
	return (int32_t)(c * 1000) - (int32_t)(die_cal * 100.0f);
}
#else
static void die_init(void) {}
static int32_t die_read(void)
{
	return INT32_MIN;
}
#endif

void heat_init(void)
{
	die_init();
	next_ms = k_uptime_get();
}

int32_t heat_die_mc(void)
{
	return die_mc;
}

enum w1_heat_state heat_poll(bool idle)
{
	int64_t now = k_uptime_get();
	enum w1_heat_state was = heat.state;
	struct w1_heat_in in = {0};
	struct sensors_state s;

	if (now < next_ms && (idle || next_ms - now <= POLL_MS)) {
		return heat.state;
	}
	next_ms = now + (idle ? POLL_IDLE_MS : POLL_MS);
	die_mc = die_read();
	/* outside what the sensor can measure: a failed reading */
	in.have_die = die_mc > -40000 && die_mc < 125000;
	in.die_mc = die_mc;
	sensors_snapshot(&s);
	in.have_skin = s.have_temp && s.skin_temp_mc != 0;
	in.skin_mc = s.skin_temp_mc;
	in.cell_out = charger_cell_out();
	if (w1_heat_update(&heat, &in) != was) {
		LOG_WRN("heat: %d -> %d (ESP32 %d, skin %d mC, cell %s)", was, heat.state,
			in.have_die ? (int)in.die_mc : 0, in.have_skin ? (int)in.skin_mc : 0,
			in.cell_out ? "out of range" : "ok");
	}
	return heat.state;
}
