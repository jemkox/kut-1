/*
 * w1_gauge.h — Li-Po fuel gauge: Analog Devices MAX17048 (U103, I2C 0x36).
 * FG_ALRT_N connects to TCA6416A P0_6. Plain C11 over big-endian 16-bit
 * register callbacks, tested on the PC (tests/esp32/test_gauge.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_GAUGE_H
#define W1_GAUGE_H

#include <stdbool.h>
#include <stdint.h>

#define W1_GAUGE_ADDR 0x36

struct w1_gauge_ops {
	void *ctx;
	int (*write16)(void *ctx, uint8_t reg, uint16_t val); /* big-endian on wire */
	int (*read16)(void *ctx, uint8_t reg, uint16_t *val);
};

struct w1_gauge_reading {
	uint16_t vcell_mv;     /* cell voltage in mV (78.125 uV/LSB) */
	uint16_t soc_deci_pct; /* state of charge in 0.1% (0..1000) */
	int16_t crate_deci_ph; /* charge/discharge rate in 0.1 %/hr (signed) */
	bool alert;            /* CONFIG.ALRT currently asserted */
};

struct w1_gauge {
	const struct w1_gauge_ops *ops;
	bool ready;
	uint16_t version;
	uint8_t alert_pct; /* configured low-SOC alert threshold (1..32%) */
};

/* Verify VERSION (non-zero, not 0xFFFF), enable sleep capability, set low-SOC
 * alert threshold (1..32%, e.g. 10%), and clear any stale alert flag.
 * Returns 0, -EIO, -ENODEV, or -EINVAL. */
int w1_gauge_init(struct w1_gauge *g, const struct w1_gauge_ops *ops,
		  uint8_t alert_pct);

/* Read VCELL, SOC, CRATE and alert flag. Returns 0 or -EIO. */
int w1_gauge_read(struct w1_gauge *g, struct w1_gauge_reading *out);

/* Clear CONFIG.ALRT (deasserts FG_ALRT_N). */
int w1_gauge_clear_alert(struct w1_gauge *g);

/* Put the fuel gauge into (<1 uA) or out of sleep mode. */
int w1_gauge_set_sleep(struct w1_gauge *g, bool sleep);

#endif
