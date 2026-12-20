/*
 * test_haptic.c — the DRV2605L driver (esp32/w1esp/w1_haptic.c) against a
 * register model of the chip: reset values, the device ID, standby (GO is
 * ignored there), auto-calibration (about 600 ms, failing without a motor),
 * the waveform sequencer (effects and waits played in time, GO clearing at
 * the end). Part of `make esp_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_haptic.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct {
	uint8_t r[256];
	uint32_t now, busy_until;
	bool present, motor, wrong_id;
	int misuse;               /* GO in standby, a sequence with the wrong library, ... */
	int plays[128], waits;
	int cal_runs;
} M;

static void reset_regs(void)
{
	memset(M.r, 0, sizeof(M.r));
	M.r[0x00] = (uint8_t)((M.wrong_id ? 3 : 7) << 5);
	M.r[0x01] = 0x40;                 /* standby after reset */
	M.r[0x03] = 1;
	M.r[0x16] = 0x3E;
	M.r[0x17] = 0x8C;
	M.r[0x18] = 0x0C;
	M.r[0x19] = 0x6C;
	M.r[0x1A] = 0x36;
	M.r[0x1B] = 0x93;
	M.r[0x1C] = 0xF5;
	M.r[0x1D] = 0xA0;
	M.r[0x1E] = 0x20;
}

static int m_write(void *c, uint8_t reg, uint8_t v)
{
	(void)c;
	if (!M.present) {
		return -EIO;
	}
	if (reg == 0x01 && (v & 0x80)) {
		reset_regs();
		return 0;
	}
	M.r[reg] = v;
	if (reg == 0x0C) {
		uint8_t mode = M.r[0x01] & 7;

		if (!(v & 1)) {
			M.busy_until = M.now;        /* stop */
			return 0;
		}
		if (M.r[0x01] & 0x40) {
			M.misuse++;                  /* the chip ignores GO in standby */
			M.r[0x0C] = 0;
			return 0;
		}
		if (mode == 7) {                 /* auto-calibration */
			M.cal_runs++;
			if (!(M.r[0x1A] & 0x80) || M.r[0x16] == 0 || M.r[0x17] < M.r[0x16]) {
				M.misuse++;
			}
			M.busy_until = M.now + 600;
			if (M.motor) {
				M.r[0x00] &= (uint8_t)~0x08;
				M.r[0x18] = 0x0D;
				M.r[0x19] = 0x93;
				M.r[0x1A] = (uint8_t)((M.r[0x1A] & ~3) | 2);
			} else {
				M.r[0x00] |= 0x08;       /* DIAG_RESULT: failed */
			}
		} else if (mode == 0) {          /* the sequencer: effects ~ 60 ms each */
			uint32_t t = 0;

			if (M.r[0x03] != 6) {
				M.misuse++;
			}
			for (int i = 0; i < 8 && M.r[0x04 + i]; i++) {
				uint8_t s = M.r[0x04 + i];

				if (s & 0x80) {
					t += 10u * (s & 0x7F);
					M.waits++;
				} else {
					t += 60;
					M.plays[s]++;
				}
			}
			M.busy_until = M.now + t;
		}
	}
	return 0;
}

static int m_read(void *c, uint8_t reg, uint8_t *v)
{
	(void)c;
	if (!M.present) {
		return -EIO;
	}
	if (reg == 0x0C) {
		M.r[0x0C] = M.now < M.busy_until ? 1 : 0;
	}
	*v = M.r[reg];
	return 0;
}

static void m_sleep(void *c, uint32_t ms)
{
	(void)c;
	M.now += ms;
}

static const struct w1_haptic_ops ops = {NULL, m_write, m_read, m_sleep};

static void fresh(bool present, bool motor)
{
	memset(&M, 0, sizeof(M));
	M.present = present;
	M.motor = motor;
	reset_regs();
}

/* the app's loop: poll every 20 ms until done or ms passed */
static void run(struct w1_haptic *h, uint32_t ms)
{
	for (uint32_t t = 0; t < ms; t += 20) {
		w1_haptic_poll(h);
		M.now += 20;
	}
}

int main(void)
{
	struct w1_haptic h;
	int plays;

	/* start-up: A10 VG0415001W calibrated with its numbers, library 6, standby */
	fresh(true, true);
	CHECK(w1_haptic_init(&h, &ops, &w1_haptic_vg0415) == 0);
	CHECK(M.cal_runs == 1 && M.misuse == 0);
	CHECK(M.r[0x16] == 16 && M.r[0x17] == 22 && M.r[0x1B] == (0x80 | 16));
	CHECK((M.r[0x1A] & 0x80) && M.r[0x03] == 6 && (M.r[0x01] & 0x40));
	CHECK(h.cal_comp == 0x0D && h.cal_bemf == 0x93 && h.bemf_gain == 2);
	CHECK(M.now >= 600 && M.now < 700);
	printf("haptic: VG0415001W calibrated in %u ms\n", M.now);

	/* legacy donor 0625 table still valid */
	fresh(true, true);
	CHECK(w1_haptic_init(&h, &ops, &w1_haptic_lra0625) == 0);
	CHECK(M.r[0x16] == 27 && M.r[0x17] == 39 && M.r[0x1B] == (0x80 | 14));

	/* no chip, another chip, no motor */
	fresh(false, true);
	CHECK(w1_haptic_init(&h, &ops, &w1_haptic_lra0625) == -EIO);
	CHECK(w1_haptic_play(&h, 1, 0) == -EIO);
	fresh(true, true);
	M.wrong_id = true;
	reset_regs();
	CHECK(w1_haptic_init(&h, &ops, &w1_haptic_lra0625) == -EIO);
	fresh(true, false);
	CHECK(w1_haptic_init(&h, &ops, &w1_haptic_lra0625) == -EAGAIN);
	CHECK(M.r[0x01] & 0x40);

	/* one effect: played once, then standby again */
	fresh(true, true);
	w1_haptic_init(&h, &ops, &w1_haptic_lra0625);
	CHECK(w1_haptic_play(&h, W1_FX_DOUBLE_CLICK, 0) == 0);
	CHECK(M.r[0x04] == W1_FX_DOUBLE_CLICK && M.r[0x05] == 0);
	CHECK(w1_haptic_busy(&h));
	run(&h, 200);
	CHECK(!w1_haptic_busy(&h) && M.plays[W1_FX_DOUBLE_CLICK] == 1 && (M.r[0x01] & 0x40));

	/* ten plays 100 ms apart: groups of the sequencer, a gap between all */
	CHECK(w1_haptic_play(&h, W1_FX_BUZZ, 9) == 0);
	run(&h, 3000);
	CHECK(M.plays[W1_FX_BUZZ] == 10 && M.waits == 9);
	CHECK(!w1_haptic_busy(&h) && (M.r[0x01] & 0x40));

	/* until stopped (find the watch) */
	CHECK(w1_haptic_play(&h, W1_FX_PULSING_STRONG, W1_HAPTIC_FOREVER) == 0);
	run(&h, 3000);
	plays = M.plays[W1_FX_PULSING_STRONG];
	CHECK(plays >= 15 && w1_haptic_busy(&h));
	CHECK(w1_haptic_stop(&h) == 0);
	run(&h, 1000);
	CHECK(M.plays[W1_FX_PULSING_STRONG] == plays && !w1_haptic_busy(&h) && (M.r[0x01] & 0x40));
	printf("haptic: until stopped, %d plays in 3 s\n", plays);

	/* a new effect while one plays replaces it */
	CHECK(w1_haptic_play(&h, W1_FX_BUZZ, 20) == 0);
	run(&h, 100);
	CHECK(w1_haptic_play(&h, W1_FX_STRONG_CLICK, 0) == 0);
	run(&h, 500);
	CHECK(M.plays[W1_FX_STRONG_CLICK] == 1 && !w1_haptic_busy(&h));

	CHECK(w1_haptic_play(&h, 0, 0) == -EINVAL && w1_haptic_play(&h, 124, 0) == -EINVAL);
	CHECK(M.misuse == 0);

	printf("haptic: %d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("test_haptic: TEST PASSED\n");
	}
	return fails != 0;
}
