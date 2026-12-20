/*
 * test_gauge.c — PC register-model test for w1_gauge.c (MAX17048 @ 0x36).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_gauge.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(cond, msg) do { \
	checks++; \
	if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); fails++; } \
} while (0)

struct fake_gauge {
	uint16_t reg[32];
	bool fail_io;
};

static int fake_w16(void *ctx, uint8_t reg, uint16_t val)
{
	struct fake_gauge *f = ctx;

	if (f->fail_io || reg >= 32) {
		return -1;
	}
	f->reg[reg] = val;
	return 0;
}

static int fake_r16(void *ctx, uint8_t reg, uint16_t *val)
{
	struct fake_gauge *f = ctx;

	if (f->fail_io || reg >= 32) {
		return -1;
	}
	*val = f->reg[reg];
	return 0;
}

int main(void)
{
	struct fake_gauge f;
	struct w1_gauge g;
	struct w1_gauge_ops ops = { &f, fake_w16, fake_r16 };

	memset(&f, 0, sizeof(f));
	f.reg[0x08] = 0x0000;
	CHECK(w1_gauge_init(&g, &ops, 10) == -ENODEV, "VERSION=0 -> -ENODEV");
	f.reg[0x08] = 0xFFFF;
	CHECK(w1_gauge_init(&g, &ops, 10) == -ENODEV, "VERSION=0xFFFF -> -ENODEV");

	f.reg[0x08] = 0x0012;
	f.reg[0x0C] = 0x971C | 0x0020; /* default RCOMP=0x97, ATHD=4%, stale ALRT=1 */
	CHECK(w1_gauge_init(&g, &ops, 0) == -EINVAL, "alert_pct=0 rejected");
	CHECK(w1_gauge_init(&g, &ops, 33) == -EINVAL, "alert_pct=33 rejected");

	CHECK(w1_gauge_init(&g, &ops, 10) == 0, "init with 10% alert");
	CHECK(g.ready && g.version == 0x0012, "ready & version captured");
	CHECK((f.reg[0x06] & (1u << 13)) != 0, "MODE.EnSleep enabled");
	CHECK((f.reg[0x0C] >> 8) == 0x97, "RCOMP preserved");
	CHECK((f.reg[0x0C] & 0x1F) == 22, "ATHD = 32 - 10 = 22");
	CHECK((f.reg[0x0C] & 0x20) == 0, "stale ALRT cleared on init");

	/* Inject 4.100 V (52480 * 78.125 uV = 4.1000 V), 87.5% SOC (0x5780),
	 * -2.08 %/hr CRATE (-10 LSB) */
	f.reg[0x02] = 52480;
	f.reg[0x04] = (87u << 8) | 128u;
	f.reg[0x16] = (uint16_t)(int16_t)(-10);
	f.reg[0x0C] |= 0x0020; /* trigger ALRT */

	struct w1_gauge_reading r;
	CHECK(w1_gauge_read(&g, &r) == 0, "read succeeds");
	CHECK(r.vcell_mv == 4100, "VCELL == 4100 mV");
	CHECK(r.soc_deci_pct == 875, "SOC == 87.5%");
	CHECK(r.crate_deci_ph == -21, "CRATE == -2.1 %/hr");
	CHECK(r.alert, "ALRT reported");

	/* Clear alert */
	CHECK(w1_gauge_clear_alert(&g) == 0, "clear_alert succeeds");
	CHECK(w1_gauge_read(&g, &r) == 0 && !r.alert, "ALRT cleared");

	/* SOC clamp above 100% */
	f.reg[0x04] = (103u << 8);
	CHECK(w1_gauge_read(&g, &r) == 0 && r.soc_deci_pct == 1000, "SOC clamped at 100.0%");

	/* Sleep / wake */
	CHECK(w1_gauge_set_sleep(&g, true) == 0 && (f.reg[0x0C] & 0x80), "sleep set");
	CHECK(w1_gauge_set_sleep(&g, false) == 0 && !(f.reg[0x0C] & 0x80), "sleep cleared");

	printf("gauge: %d checks, %d failed\n", checks, fails);
	if (fails != 0) {
		return 1;
	}
	printf("test_gauge: TEST PASSED\n");
	return 0;
}
