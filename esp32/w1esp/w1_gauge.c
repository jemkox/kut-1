/*
 * w1_gauge.c — Analog Devices MAX17048 driver (w1_gauge.h).
 * Register map per Analog Devices MAX17048/MAX17049 datasheet rev 2.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_gauge.h"

#include <errno.h>
#include <stddef.h>

#define R_VCELL   0x02 /* 78.125 uV / LSB */
#define R_SOC     0x04 /* 1/256 % / LSB */
#define R_MODE    0x06 /* [13] EnSleep, [14] Quick-Start */
#define R_VERSION 0x08 /* IC production version */
#define R_CONFIG  0x0C /* [15:8] RCOMP, [7] SLEEP, [6] ALSC, [5] ALRT, [4:0] ATHD */
#define R_CRATE   0x16 /* signed 0.208 %/hr / LSB */

#define MODE_ENSLEEP (1u << 13)
#define CFG_SLEEP    (1u << 7)
#define CFG_ALRT     (1u << 5)
#define CFG_ATHD_MSK 0x001Fu

static int wr16(struct w1_gauge *g, uint8_t reg, uint16_t val)
{
	return g->ops->write16(g->ops->ctx, reg, val);
}

static int rd16(struct w1_gauge *g, uint8_t reg, uint16_t *val)
{
	return g->ops->read16(g->ops->ctx, reg, val);
}

int w1_gauge_init(struct w1_gauge *g, const struct w1_gauge_ops *ops,
		  uint8_t alert_pct)
{
	uint16_t ver = 0, mode = 0, cfg = 0;

	if (!g || !ops || !ops->write16 || !ops->read16 ||
	    alert_pct < 1 || alert_pct > 32) {
		return -EINVAL;
	}
	g->ops = ops;
	g->ready = false;

	if (rd16(g, R_VERSION, &ver) != 0) {
		return -EIO;
	}
	if (ver == 0x0000 || ver == 0xFFFF) {
		return -ENODEV;
	}
	g->version = ver;

	/* Enable sleep mode control bit so w1_gauge_set_sleep works */
	if (rd16(g, R_MODE, &mode) != 0 ||
	    wr16(g, R_MODE, (uint16_t)(mode | MODE_ENSLEEP)) != 0) {
		return -EIO;
	}

	/* Set ATHD = 32 - alert_pct, clear SLEEP and ALRT, keep RCOMP intact */
	if (rd16(g, R_CONFIG, &cfg) != 0) {
		return -EIO;
	}
	cfg &= (uint16_t)~(CFG_SLEEP | CFG_ALRT | CFG_ATHD_MSK);
	cfg |= (uint16_t)((32u - alert_pct) & CFG_ATHD_MSK);
	if (wr16(g, R_CONFIG, cfg) != 0) {
		return -EIO;
	}

	g->alert_pct = alert_pct;
	g->ready = true;
	return 0;
}

int w1_gauge_read(struct w1_gauge *g, struct w1_gauge_reading *out)
{
	uint16_t vc = 0, soc = 0, cr = 0, cfg = 0;

	if (!g || !out) {
		return -EINVAL;
	}
	if (rd16(g, R_VCELL, &vc) != 0 || rd16(g, R_SOC, &soc) != 0 ||
	    rd16(g, R_CRATE, &cr) != 0 || rd16(g, R_CONFIG, &cfg) != 0) {
		return -EIO;
	}

	/* VCELL: 78.125 uV/LSB = 5/64 mV/LSB */
	out->vcell_mv = (uint16_t)(((uint32_t)vc * 5u + 32u) / 64u);

	/* SOC: 1/256 %/LSB -> 0.1% units, clamped to 100.0% */
	uint32_t deci = ((uint32_t)soc * 10u + 128u) / 256u;
	if (deci > 1000u) {
		deci = 1000u;
	}
	out->soc_deci_pct = (uint16_t)deci;

	/* CRATE: signed 0.208 %/hr/LSB -> 0.1 %/hr (multiply by 2.08 = 208/100) */
	int32_t s = (int16_t)cr;
	int32_t scaled = (s * 208 + (s >= 0 ? 50 : -50)) / 100;
	if (scaled > 32767) {
		scaled = 32767;
	} else if (scaled < -32768) {
		scaled = -32768;
	}
	out->crate_deci_ph = (int16_t)scaled;
	out->alert = (cfg & CFG_ALRT) != 0;
	return 0;
}

int w1_gauge_clear_alert(struct w1_gauge *g)
{
	uint16_t cfg = 0;

	if (!g) {
		return -EINVAL;
	}
	if (rd16(g, R_CONFIG, &cfg) != 0) {
		return -EIO;
	}
	if ((cfg & CFG_ALRT) == 0) {
		return 0;
	}
	return wr16(g, R_CONFIG, (uint16_t)(cfg & ~CFG_ALRT)) == 0 ? 0 : -EIO;
}

int w1_gauge_set_sleep(struct w1_gauge *g, bool sleep)
{
	uint16_t cfg = 0;

	if (!g) {
		return -EINVAL;
	}
	if (rd16(g, R_CONFIG, &cfg) != 0) {
		return -EIO;
	}
	if (sleep) {
		cfg |= CFG_SLEEP;
	} else {
		cfg &= (uint16_t)~CFG_SLEEP;
	}
	return wr16(g, R_CONFIG, cfg) == 0 ? 0 : -EIO;
}
