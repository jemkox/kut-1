/*
 * w1_charger.h — the battery charger: a TI BQ25180 (I2C 0x6A, POWER_PLAN.md)
 * charging the cell (A10: from the BQ51003 wireless receiver; donor
 * build: from the case's charging pins). Plain C over two
 * I2C callbacks, tested on the PC against a register model of the chip
 * (tests/esp32/test_charger.c).
 *
 * The chip charges at its power-up defaults until the ESP32 sets it up, and
 * those are wrong for the watch: 10 mA, the TS function on (TS/MR has a
 * fixed 10k, no thermistor), and once anything has talked to it over I2C,
 * a watchdog that puts every setting back 160 s after the last transfer.
 * w1_charger_init writes the watch's settings (w1_charger.c says why
 * each), and w1_charger_poll, on CHG_INT_N or every few seconds, reads the
 * state and writes them again if the chip has lost them (a cell
 * disconnected and reconnected).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_CHARGER_H
#define W1_CHARGER_H

#include <stdbool.h>
#include <stdint.h>

#define W1_CHARGER_ADDR 0x6A

struct w1_charger_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);   /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *val);
};

enum w1_charge_state {
	W1_CHG_OFF,          /* no charger, or not charging */
	W1_CHG_CC,           /* constant current (precharge or fast charge) */
	W1_CHG_CV,           /* constant voltage, near full */
	W1_CHG_DONE,         /* full */
};

/* FLAG0's faults, as the chip reports them (each since the last poll) */
enum {
	W1_CHG_F_BAT_OCP  = 1u << 0,   /* the cell gave more than 1 A */
	W1_CHG_F_BUVLO    = 1u << 1,   /* the cell fell under 3.0 V */
	W1_CHG_F_VIN_OVP  = 1u << 2,   /* over 5.5 V on the charging pins */
	W1_CHG_F_THERMREG = 1u << 3,   /* the chip hot: charging slowed */
	W1_CHG_F_VINDPM   = 1u << 4,   /* the charger's supply sagged to 4.5 V */
	W1_CHG_F_TS       = 1u << 7,   /* FLAG0[7] TS_FAULT: battery hot/cold or NTC open */
	W1_CHG_F_TIMER    = 1u << 8,   /* the 6 h safety timer ran out */
};

/* STAT1's TS_STAT: what the cell's thermistor says */
enum w1_charge_ts {
	W1_CHG_TS_OK,
	W1_CHG_TS_OUT,       /* too hot or too cold (the chip does not say which): not charging */
	W1_CHG_TS_COOL,      /* charging with less current */
	W1_CHG_TS_WARM,      /* charging to a lower voltage */
};

struct w1_charger_status {
	bool vin_good;                 /* a charger is on the pins */
	enum w1_charge_state state;
	uint16_t faults;               /* W1_CHG_F_* */
	enum w1_charge_ts ts;          /* the cell's temperature, also without a charger */
	bool restored;                 /* the settings had been lost and are back */
};

struct w1_charger {
	const struct w1_charger_ops *ops;
	bool ready;
};

/* the watch's settings, read back: 0, -EIO (no answer), -ENODEV (not a
 * BQ25180), -EINVAL (a register did not take its value) */
int w1_charger_init(struct w1_charger *c, const struct w1_charger_ops *ops);
/* the state, and the faults since the last poll (reading clears them):
 * 0 or -EIO */
int w1_charger_poll(struct w1_charger *c, struct w1_charger_status *s);
/* cuts the power to the whole watch; only the charger brings it back.
 * 0 (the power goes a moment later), -EBUSY (on the charger: nothing done),
 * -EIO */
int w1_charger_power_off(struct w1_charger *c);

#endif
