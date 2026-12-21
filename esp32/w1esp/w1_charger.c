/*
 * w1_charger.c — the BQ25180 (w1_charger.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_charger.h"

#include <errno.h>
#include <stddef.h>

/* registers (SLUSE99C, 8.5.1) */
#define R_STAT0       0x00   /* [6:5] CHG_STAT, [0] VIN_PGOOD_STAT */
#define R_STAT1       0x01   /* [2] SAFETY_TMR_FAULT_FLAG (read clears) */
#define R_FLAG0       0x02   /* faults, read clears */
#define R_VBAT_CTRL   0x03
#define R_ICHG_CTRL   0x04
#define R_CHARGECTRL0 0x05
#define R_CHARGECTRL1 0x06
#define R_IC_CTRL     0x07
#define R_SHIP_RST    0x09
#define R_MASK_ID     0x0C   /* [3:0] device ID: 0 = BQ25180 */

/*
 * The settings, in the order they are written: the watchdog goes off first,
 * so nothing written after it can be put back.
 *
 * IC_CTRL 0x87: TS_EN 1 (the cell's 10k NTC on TS/MR, J101.3: the chip
 *   stops charging when the cell is too cold or too hot), VLOWV 3.0 V,
 *   recharge at 100 mV under full, safety timer 6 h, watchdog off (11).
 *   A cell without an NTC leaves TS/MR open, which the chip reads as too
 *   cold: then set CONFIG_W1_CHG_NO_NTC (writes 0x07, TS_EN 0), or solder
 *   10k from J101.3 to GND (P127 has no R106 footprint). Whether the
 *   PL471822GH's tab carries one is TBC on a cell in hand.
 * VBAT_CTRL 0x46: 3.5 V + 70 × 10 mV = 4.20 V. The A10 pack
 *   (LPR483535 class, A10) is a plain 4.2 V Li-Po; 4.20 V is also safe
 *   for the donor build's 4.4 V PL471822GH, at some of its capacity. Raise
 *   it only for a cell whose datasheet allows more (was 0x55, 4.35 V).
 * ICHG_CTRL 0x25: 40 + (37 - 31) × 10 = 100 mA, under 0.5 C of the
 *   240 mAh cell; charging on.
 * CHARGECTRL0 0x24: precharge 2 × termination, termination 10 % (10 mA),
 *   VINDPM 4.5 V (a weak USB supply sags; charge slower, not stop), thermal
 *   regulation at 100 °C.
 * CHARGECTRL1 0x53: discharge limit 1 A (the default; above the watch's
 *   peak draw, POWER_PLAN.md), BUVLO 3.0 V, an interrupt on every
 *   charge state change, ILIM and VDPM interrupts masked (they come in
 *   bursts while a weak supply sags).
 * SHIP_RST 0x00: no ship mode, no shutdown and no hardware reset from TS/MR
 *   (the system runs from the cell, past the chip's switch: none would turn
 *   it off) and no pushbutton function (TS/MR has no button).
 */
static const struct {
	uint8_t reg, val;
} settings[] = {
#ifdef CONFIG_W1_CHG_NO_NTC
	{R_IC_CTRL, 0x07}, /* TS_EN 0: the cell has no NTC */
#else
	{R_IC_CTRL, 0x87},
#endif
	{R_VBAT_CTRL, 0x46},
	{R_ICHG_CTRL, 0x34}, /* 40 + (52 - 31)*10 = 250 mA (~0.47 C on 530 mAh cell; finishes inside 6 h safety timer) */
	{R_CHARGECTRL0, 0x24},
	{R_CHARGECTRL1, 0x53},
	{R_SHIP_RST, 0x00},
};

static int wr(struct w1_charger *c, uint8_t reg, uint8_t v)
{
	return c->ops->write(c->ops->ctx, reg, v);
}

static int rd(struct w1_charger *c, uint8_t reg, uint8_t *v)
{
	return c->ops->read(c->ops->ctx, reg, v);
}

static int apply(struct w1_charger *c)
{
	uint8_t v;

	for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); i++) {
		if (wr(c, settings[i].reg, settings[i].val) != 0) {
			return -EIO;
		}
	}
	for (size_t i = 0; i < sizeof(settings) / sizeof(settings[0]); i++) {
		if (rd(c, settings[i].reg, &v) != 0) {
			return -EIO;
		}
		if (v != settings[i].val) {
			return -EINVAL;
		}
	}
	return 0;
}

int w1_charger_init(struct w1_charger *c, const struct w1_charger_ops *ops)
{
	uint8_t id;
	int r;

	c->ops = ops;
	c->ready = false;
	if (rd(c, R_MASK_ID, &id) != 0) {
		return -EIO;
	}
	if ((id & 0x0F) != 0) {
		return -ENODEV;
	}
	r = apply(c);
	c->ready = r == 0;
	return r;
}

int w1_charger_poll(struct w1_charger *c, struct w1_charger_status *s)
{
	uint8_t st0, st1, f0, ic;

	s->restored = false;
	if (rd(c, R_STAT0, &st0) != 0 || rd(c, R_STAT1, &st1) != 0 ||
	    rd(c, R_FLAG0, &f0) != 0 || rd(c, R_IC_CTRL, &ic) != 0) {
		return -EIO;
	}
	s->vin_good = st0 & 0x01;
	s->state = (enum w1_charge_state)((st0 >> 5) & 3);
	s->faults = (uint16_t)(f0 & 0x9F) | ((st1 & 0x04) ? W1_CHG_F_TIMER : 0);
	/* the chip back at its defaults (its own reset, or the watchdog): the
	 * watchdog bits read 00 */
	if (ic != settings[0].val) {
		int r = apply(c);

		if (r != 0) {
			c->ready = false;
			return r;
		}
		s->restored = true;
	}
	c->ready = true;
	return 0;
}
