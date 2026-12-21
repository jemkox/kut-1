/*
 * test_compass.c — PC register-model test for w1_compass.c (Bosch BMM150 @ 0x12).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_compass.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(cond, msg) do { \
	checks++; \
	if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); fails++; } \
} while (0)

struct fake_bmm {
	uint8_t reg[256];
	bool powered;
	bool fail_io;
};

static int fake_write(void *ctx, uint8_t reg, uint8_t val)
{
	struct fake_bmm *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	f->reg[reg] = val;
	if (reg == 0x4B) {
		f->powered = (val & 0x01) != 0;
	}
	return 0;
}

static int fake_read(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n)
{
	struct fake_bmm *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	for (uint8_t i = 0; i < n; i++) {
		uint8_t r = (uint8_t)(reg + i);
		/* In suspend mode BMM150 returns 0x00 for CHIP_ID */
		if (r == 0x40 && !f->powered) {
			buf[i] = 0x00;
		} else {
			buf[i] = f->reg[r];
		}
	}
	return 0;
}

static void pack_sample(struct fake_bmm *f, int16_t rx, int16_t ry, int16_t rz,
			uint16_t rhall, bool drdy)
{
	uint16_t ux = (uint16_t)((uint16_t)rx << 3);
	uint16_t uy = (uint16_t)((uint16_t)ry << 3);
	uint16_t uz = (uint16_t)((uint16_t)rz << 1);
	uint16_t ur = (uint16_t)((rhall << 2) | (drdy ? 1u : 0u));

	f->reg[0x42] = (uint8_t)(ux & 0xF8u);
	f->reg[0x43] = (uint8_t)(ux >> 8);
	f->reg[0x44] = (uint8_t)(uy & 0xF8u);
	f->reg[0x45] = (uint8_t)(uy >> 8);
	f->reg[0x46] = (uint8_t)(uz & 0xFEu);
	f->reg[0x47] = (uint8_t)(uz >> 8);
	f->reg[0x48] = (uint8_t)(ur & 0xFFu);
	f->reg[0x49] = (uint8_t)(ur >> 8);
}

static void seed_typical_trim(struct fake_bmm *f)
{
	/* Neutral Bosch NVM trim where comp_xy ~ raw/2 (1/16 uT) at rhall=dig_xyz1 */
	f->reg[0x5D] = 0;    /* dig_x1 */
	f->reg[0x5E] = 0;    /* dig_y1 */
	f->reg[0x62] = 0;    /* dig_z4 LSB */
	f->reg[0x63] = 0;    /* dig_z4 MSB */
	f->reg[0x64] = 0;    /* dig_x2 */
	f->reg[0x65] = 0;    /* dig_y2 */
	/* dig_z2 = 750, dig_z1 = 24000, dig_xyz1 = 6800, dig_z3 = 0, dig_xy2 = -3, dig_xy1 = 29 */
	f->reg[0x68] = (uint8_t)(750 & 0xFF);
	f->reg[0x69] = (uint8_t)(750 >> 8);
	f->reg[0x6A] = (uint8_t)(24000 & 0xFF);
	f->reg[0x6B] = (uint8_t)(24000 >> 8);
	f->reg[0x6C] = (uint8_t)(6800 & 0xFF);
	f->reg[0x6D] = (uint8_t)(6800 >> 8);
	f->reg[0x6E] = 0;
	f->reg[0x6F] = 0;
	f->reg[0x70] = (uint8_t)(int8_t)(-3);
	f->reg[0x71] = 29;
}

int main(void)
{
	struct fake_bmm f;
	struct w1_compass m;
	struct w1_compass_ops ops = { &f, fake_write, fake_read, NULL };

	memset(&f, 0, sizeof(f));
	memset(&m, 0, sizeof(m));
	f.reg[0x40] = 0x31; /* wrong ID */
	CHECK(w1_compass_init(&m, &ops) == -ENODEV, "wrong CHIP_ID -> -ENODEV");

	f.reg[0x40] = 0x32;
	seed_typical_trim(&f);
	CHECK(w1_compass_init(&m, &ops) == 0, "init wakes from suspend & succeeds");
	CHECK(m.ready && f.powered, "powered and ready");
	CHECK(f.reg[0x51] == 0x04 && f.reg[0x52] == 0x0E, "Regular preset reps (9 XY, 15 Z)");
	CHECK(f.reg[0x4C] == 0x06, "starts in sleep mode");
	CHECK(m.trim.dig_xyz1 == 6800 && m.trim.dig_z1 == 24000, "NVM trim loaded");

	/* DRDY=0 -> -EAGAIN */
	pack_sample(&f, 0, 100, 0, 6800, false);
	struct w1_compass_sample s;
	CHECK(w1_compass_read(&m, &s) == -EAGAIN, "DRDY=0 returns -EAGAIN");

	/* Trigger forced mode, North (+Y) */
	CHECK(w1_compass_trigger(&m) == 0 && f.reg[0x4C] == 0x02, "forced trigger");
	pack_sample(&f, 0, 160, -200, 6800, true);
	CHECK(w1_compass_read(&m, &s) == 0, "read North succeeds");
	CHECK(!s.overflow, "no overflow");
	CHECK(s.y_ut > 30.0f && fabsf(s.x_ut) < 0.5f, "+Y field > 30 uT, X ~ 0");
	CHECK(s.z_ut < -10.0f, "negative Z field compensated");
	float h = w1_compass_heading_deg(&s);
	CHECK(h < 1.0f || h > 359.0f, "North heading ~ 0 deg");

	/* East (+X) -> ~90 deg */
	pack_sample(&f, 160, 0, 0, 6800, true);
	CHECK(w1_compass_read(&m, &s) == 0, "read East");
	h = w1_compass_heading_deg(&s);
	CHECK(fabsf(h - 90.0f) < 1.0f, "East heading ~ 90 deg");

	/* West (-X) -> ~270 deg */
	pack_sample(&f, -160, 0, 0, 6800, true);
	CHECK(w1_compass_read(&m, &s) == 0, "read West");
	h = w1_compass_heading_deg(&s);
	CHECK(fabsf(h - 270.0f) < 1.0f, "West heading ~ 270 deg");

	/* Hard-iron subtraction (crown magnet stray offset) */
	w1_compass_set_offset(&m, 50.0f, -20.0f, 0.0f);
	pack_sample(&f, 0, 160, 0, 6800, true);
	CHECK(w1_compass_read(&m, &s) == 0, "read with hard-iron offset");
	CHECK(fabsf(s.x_ut - (-50.0f)) < 0.5f, "hard-iron X subtracted");

	/* Overflow detection (-4096 on X) */
	pack_sample(&f, -4096, 0, 0, 6800, true);
	CHECK(w1_compass_read(&m, &s) == 0 && s.overflow, "XY overflow flagged");

	/* Normal mode & suspend */
	CHECK(w1_compass_set_normal(&m, true) == 0 && f.reg[0x4C] == 0x00, "normal 10 Hz");
	CHECK(w1_compass_suspend(&m) == 0 && !f.powered && !m.ready, "suspend clears power_ctl");

	printf("compass: %d checks, %d failed\n", checks, fails);
	if (fails != 0) {
		return 1;
	}
	printf("test_compass: TEST PASSED\n");
	return 0;
}
