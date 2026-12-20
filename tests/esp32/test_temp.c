/*
 * test_temp.c — PC register-model test for w1_temp.c (MAX30208 @ 0x51).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_temp.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(cond, msg) do { \
	checks++; \
	if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); fails++; } \
} while (0)

struct fake_temp {
	uint8_t reg[256];
	int16_t fifo[8];
	uint8_t fifo_cnt;
	int reset_ticks;
	bool fail_io;
};

static int fake_write(void *ctx, uint8_t reg, uint8_t val)
{
	struct fake_temp *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	f->reg[reg] = val;
	if (reg == 0x0C && (val & 0x01)) {
		f->reset_ticks = 2;
	}
	if (reg == 0x0A && (val & 0x10)) {
		f->fifo_cnt = 0;
		f->reg[0x00] = 0;
	}
	return 0;
}

static int fake_read(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n)
{
	struct fake_temp *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	if (reg == 0x07 && n == 1) {
		buf[0] = f->fifo_cnt;
		return 0;
	}
	if (reg == 0x08 && n == 2) {
		int16_t v = f->fifo_cnt > 0 ? f->fifo[--f->fifo_cnt] : 0;
		buf[0] = (uint8_t)(((uint16_t)v >> 8) & 0xFFu);
		buf[1] = (uint8_t)((uint16_t)v & 0xFFu);
		return 0;
	}
	for (uint8_t i = 0; i < n; i++) {
		uint8_t r = (uint8_t)(reg + i);
		if (r == 0x0C && (f->reg[0x0C] & 0x01)) {
			if (f->reset_ticks > 0) {
				f->reset_ticks--;
			}
			if (f->reset_ticks == 0) {
				f->reg[0x0C] &= (uint8_t)~0x01;
			}
		}
		buf[i] = f->reg[r];
	}
	return 0;
}

int main(void)
{
	struct fake_temp f;
	struct w1_temp t;
	struct w1_temp_ops ops = { &f, fake_write, fake_read };

	memset(&f, 0, sizeof(f));
	f.reg[0xFF] = 0x31;
	CHECK(w1_temp_init(&t, &ops) == -ENODEV, "wrong PART_ID -> -ENODEV");

	f.reg[0xFF] = 0x30;
	CHECK(w1_temp_init(&t, &ops) == 0, "init succeeds");
	CHECK(t.ready, "ready flag set");
	CHECK(f.reg[0x20] == 0x00, "GPIO_SETUP keeps GPIO0 high-Z (0x51 safe)");
	CHECK(f.reg[0x01] == 0x00, "INT_ENABLE=0 (polled mode)");

	/* Trigger conversion */
	CHECK(w1_temp_trigger(&t) == 0, "trigger succeeds");
	CHECK(f.reg[0x14] == 0xC1, "TEMP_SETUP writes RFU=11 + CONVERT_T=1");

	/* Before ready -> -EAGAIN */
	int32_t mc = 0;
	CHECK(w1_temp_read_mc(&t, &mc) == -EAGAIN, "not ready -> -EAGAIN");

	/* Complete conversion: 36.500 C -> raw = 7300 */
	f.fifo[0] = 7300;
	f.fifo_cnt = 1;
	f.reg[0x00] = 0x01;
	CHECK(w1_temp_read_mc(&t, &mc) == 0, "read +36.500 C");
	CHECK(mc == 36500, "36500 mC exact");

	/* Negative temperature: -5.250 C -> raw = -1050 */
	f.fifo[0] = -1050;
	f.fifo_cnt = 1;
	f.reg[0x00] = 0x01;
	CHECK(w1_temp_read_mc(&t, &mc) == 0, "read -5.250 C");
	CHECK(mc == -5250, "-5250 mC exact");

	printf("temp: %d checks, %d failed\n", checks, fails);
	if (fails != 0) {
		return 1;
	}
	printf("test_temp: TEST PASSED\n");
	return 0;
}
