/*
 * test_ppg.c — PC register-model test for w1_ppg.c (MAXM86161 @ 0x62).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_ppg.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int checks, fails;
#define CHECK(cond, msg) do { \
	checks++; \
	if (!(cond)) { fprintf(stderr, "FAIL: %s (line %d)\n", msg, __LINE__); fails++; } \
} while (0)

struct fake_ppg {
	uint8_t reg[256];
	uint32_t fifo[32];
	uint8_t fifo_head, fifo_cnt;
	int reset_ticks;
	bool fail_io;
};

static int fake_write(void *ctx, uint8_t reg, uint8_t val)
{
	struct fake_ppg *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	f->reg[reg] = val;
	if (reg == 0x0D && (val & 0x01)) {
		f->reset_ticks = 2;
	}
	if (reg == 0x0A && (val & 0x10)) {
		f->fifo_head = 0;
		f->fifo_cnt = 0;
	}
	return 0;
}

static int fake_read(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n)
{
	struct fake_ppg *f = ctx;

	if (f->fail_io) {
		return -1;
	}
	if (reg == 0x07 && n == 1) {
		buf[0] = f->fifo_cnt;
		return 0;
	}
	if (reg == 0x08 && n == 3) {
		uint32_t w = 0xF80000u; /* empty tag 0x1F */
		if (f->fifo_cnt > 0) {
			w = f->fifo[f->fifo_head];
			f->fifo_head = (uint8_t)((f->fifo_head + 1) % 32);
			f->fifo_cnt--;
		}
		buf[0] = (uint8_t)((w >> 16) & 0xFFu);
		buf[1] = (uint8_t)((w >> 8) & 0xFFu);
		buf[2] = (uint8_t)(w & 0xFFu);
		return 0;
	}
	for (uint8_t i = 0; i < n; i++) {
		uint8_t r = (uint8_t)(reg + i);
		if (r == 0x0D && (f->reg[0x0D] & 0x01)) {
			if (f->reset_ticks > 0) {
				f->reset_ticks--;
			}
			if (f->reset_ticks == 0) {
				f->reg[0x0D] &= (uint8_t)~0x01;
			}
		}
		buf[i] = f->reg[r];
	}
	return 0;
}

static void push_fifo(struct fake_ppg *f, uint8_t tag, uint32_t val)
{
	uint8_t idx = (uint8_t)((f->fifo_head + f->fifo_cnt) % 32);
	f->fifo[idx] = (((uint32_t)tag & 0x1Fu) << 19) | (val & 0x7FFFFu);
	f->fifo_cnt++;
}

int main(void)
{
	struct fake_ppg f;
	struct w1_ppg p;
	struct w1_ppg_ops ops = { &f, fake_write, fake_read };

	memset(&f, 0, sizeof(f));
	f.reg[0xFF] = 0x15;
	CHECK(w1_ppg_init(&p, &ops) == -ENODEV, "wrong PART_ID -> -ENODEV");

	f.reg[0xFF] = 0x36;
	CHECK(w1_ppg_init(&p, &ops) == 0, "init succeeds");
	CHECK(p.ready && p.mode == W1_PPG_OFF, "starts ready in shutdown");
	CHECK(f.reg[0x0D] == 0x02, "SHDN=1 after init");
	CHECK(f.reg[0x2A] == 0x00, "LED_RANGE1 locked to 31 mA");

	/* Start HR mode with excessive requested current -> clamped to 25 mA (PA=206) */
	CHECK(w1_ppg_start(&p, W1_PPG_HR, 100) == 0, "start HR clamps LED current");
	CHECK(f.reg[0x2A] == 0x00, "LED range remains 31 mA");
	CHECK(f.reg[0x23] == 206, "LED1_PA clamped to 25 mA (206/255 of 31 mA)");
	CHECK(f.reg[0x24] == 0 && f.reg[0x25] == 0, "LED2/LED3 off in HR mode");
	CHECK(f.reg[0x20] == 0x91, "LED_SEQ1 = Ambient + LED1");
	CHECK(f.reg[0x0D] == 0x04, "running in LP_MODE");

	/* Read 24-bit FIFO samples */
	push_fifo(&f, W1_PPG_TAG_LED1, 123456u);
	push_fifo(&f, W1_PPG_TAG_AMBIENT, 512u);
	struct w1_ppg_sample out[4];
	int n = w1_ppg_read_fifo(&p, out, 4);
	CHECK(n == 2, "read 2 FIFO samples");
	CHECK(out[0].tag == W1_PPG_TAG_LED1 && out[0].value == 123456u, "LED1 tag+19b value");
	CHECK(out[1].tag == W1_PPG_TAG_AMBIENT && out[1].value == 512u, "Ambient tag+19b value");

	/* SpO2 mode */
	CHECK(w1_ppg_start(&p, W1_PPG_SPO2, 12) == 0, "start SpO2 at 12 mA");
	CHECK(f.reg[0x23] == 0 && f.reg[0x24] == 99 && f.reg[0x25] == 99, "IR + Red PA == 99");
	CHECK(f.reg[0x20] == 0x32 && f.reg[0x21] == 0x09, "LED_SEQ = LED2, LED3, Ambient");

	/* Shutdown */
	CHECK(w1_ppg_shutdown(&p) == 0, "shutdown succeeds");
	CHECK(p.mode == W1_PPG_OFF && f.reg[0x0D] == 0x02, "SHDN=1");
	CHECK(f.reg[0x23] == 0 && f.reg[0x24] == 0 && f.reg[0x25] == 0, "all LEDs zeroed");

	printf("ppg: %d checks, %d failed\n", checks, fails);
	if (fails != 0) {
		return 1;
	}
	printf("test_ppg: TEST PASSED\n");
	return 0;
}
