/*
 * test_imu.c — PC register-model test for w1_imu.c (ST LSM6DSV16X).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_imu.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, fails;
#define CHECK(cond, msg) do { \
	checks++; \
	if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); fails++; } \
} while (0)

struct fake_imu {
	uint8_t user[256];
	uint8_t emb[256];
	bool emb_bank;
	bool fail_io;
	int reset_ticks;
};

static int fake_write(void *ctx, uint8_t reg, uint8_t val)
{
	struct fake_imu *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	if (reg == 0x01) {
		f->user[reg] = val;
		f->emb_bank = (val & 0x80) != 0;
		return 0;
	}
	if (f->emb_bank) {
		f->emb[reg] = val;
		if (reg == 0x64 && (val & 0x80)) {
			/* PEDO_RST_STEP clears step counter */
			f->emb[0x62] = 0;
			f->emb[0x63] = 0;
		}
		return 0;
	}
	f->user[reg] = val;
	if (reg == 0x12 && (val & 0x01)) {
		f->reset_ticks = 2; /* self-clear after 2 polls */
	}
	return 0;
}

static int fake_read(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n)
{
	struct fake_imu *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	for (uint8_t i = 0; i < n; i++) {
		uint8_t r = (uint8_t)(reg + i);

		if (f->emb_bank) {
			buf[i] = f->emb[r];
		} else {
			if (r == 0x12 && (f->user[0x12] & 0x01)) {
				if (f->reset_ticks > 0) {
					f->reset_ticks--;
				}
				if (f->reset_ticks == 0) {
					f->user[0x12] &= (uint8_t)~0x01;
				}
			}
			buf[i] = f->user[r];
		}
	}
	return 0;
}

static void put_le16(uint8_t *p, int16_t v)
{
	p[0] = (uint8_t)((uint16_t)v & 0xFFu);
	p[1] = (uint8_t)(((uint16_t)v >> 8) & 0xFFu);
}

int main(void)
{
	struct fake_imu f;
	struct w1_imu imu;
	struct w1_imu_ops ops = { &f, fake_write, fake_read };

	/* 1. Wrong WHO_AM_I */
	memset(&f, 0, sizeof(f));
	f.user[0x0F] = 0x6C;
	CHECK(w1_imu_init(&imu, &ops) == -ENODEV, "wrong WHO_AM_I -> -ENODEV");
	CHECK(!imu.ready, "not ready on wrong ID");

	/* 2. I2C error */
	f.user[0x0F] = 0x70;
	f.fail_io = true;
	CHECK(w1_imu_init(&imu, &ops) == -EIO, "bus failure -> -EIO");
	f.fail_io = false;

	/* 3. Clean init */
	CHECK(w1_imu_init(&imu, &ops) == 0, "init succeeds");
	CHECK(imu.ready, "ready flag set");
	CHECK(!f.emb_bank, "user bank restored after init");
	CHECK(f.user[0x12] == 0x44, "CTRL3 BDU+IF_INC set");
	CHECK(f.user[0x17] == 0x01, "CTRL8 +/-4g set");
	CHECK(f.user[0x15] == 0x02, "CTRL6 +/-500dps set");
	CHECK(f.user[0x10] == 0x44, "CTRL1 30Hz LP1 watch mode");
	CHECK(f.user[0x11] == 0x00, "CTRL2 gyro off in watch mode");
	CHECK(f.user[0x5E] == 0x0A, "MD1_CFG routes double-tap + emb-func to INT1");
	CHECK(f.emb[0x04] == 0x18, "EMB_FUNC_EN_A enables TILT + PEDO");
	CHECK(f.emb[0x0A] == 0x10, "EMB_FUNC_INT1 routes TILT");

	/* 4. Active mode + sample scaling */
	CHECK(w1_imu_set_mode(&imu, W1_IMU_ACTIVE) == 0, "switch to active mode");
	CHECK(f.user[0x10] == 0x05 && f.user[0x11] == 0x05, "60Hz XL + 60Hz G");

	/* Inject 1 g on Z (8197 * 0.122 = 1000.0 mg), -0.5 g on X, +100 dps on Y */
	put_le16(&f.user[0x22], 0);
	put_le16(&f.user[0x24], 5714);  /* 5714 * 17.5 = 99995 mdps */
	put_le16(&f.user[0x26], -1000); /* -17500 mdps */
	put_le16(&f.user[0x28], -4098); /* -499 mg */
	put_le16(&f.user[0x2A], 0);
	put_le16(&f.user[0x2C], 8197);  /* +1000 mg */

	struct w1_imu_sample s;
	CHECK(w1_imu_read_sample(&imu, &s) == 0, "read_sample succeeds");
	CHECK(s.ax_mg <= -498 && s.ax_mg >= -501, "ax ~ -500 mg");
	CHECK(s.ay_mg == 0, "ay == 0");
	CHECK(s.az_mg >= 999 && s.az_mg <= 1001, "az ~ +1000 mg");
	CHECK(s.gy_mdps >= 99990 && s.gy_mdps <= 100005, "gy ~ +100000 mdps");
	CHECK(s.gz_mdps == -17500, "gz == -17500 mdps");

	/* 5. Step counter read & reset */
	f.emb[0x62] = 0x39;
	f.emb[0x63] = 0x05; /* 1337 steps */
	uint16_t steps = 0;
	CHECK(w1_imu_read_steps(&imu, &steps) == 0, "read_steps succeeds");
	CHECK(steps == 1337 && imu.steps == 1337, "step count == 1337");
	CHECK(!f.emb_bank, "user bank restored after read_steps");

	CHECK(w1_imu_reset_steps(&imu) == 0, "reset_steps succeeds");
	CHECK(w1_imu_read_steps(&imu, &steps) == 0 && steps == 0, "steps reset to 0");

	/* 6. Events: double-tap + tilt */
	f.user[0x46] = 0x50; /* TAP_IA | DOUBLE_TAP */
	f.user[0x35] = 0x20; /* IS_TILT */
	uint8_t ev = 0;
	CHECK(w1_imu_poll_events(&imu, &ev) == 0, "poll_events succeeds");
	CHECK((ev & W1_IMU_EVT_DOUBLE_TAP) != 0, "double-tap detected");
	CHECK((ev & W1_IMU_EVT_TILT) != 0, "wrist tilt detected");
	CHECK((ev & W1_IMU_EVT_STEP) == 0, "step flag clear");

	/* 7. Power down */
	CHECK(w1_imu_set_mode(&imu, W1_IMU_POWER_DOWN) == 0, "power down");
	CHECK(f.user[0x10] == 0 && f.user[0x11] == 0, "CTRL1/CTRL2 zeroed");

	printf("imu: %d checks, %d failed\n", checks, fails);
	if (fails != 0) {
		return 1;
	}
	printf("test_imu: TEST PASSED\n");
	return 0;
}
