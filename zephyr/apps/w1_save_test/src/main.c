/*
 * w1_save_test — the save partition through the NAND driver on the SoC
 * (drivers/flash/w1_spinand.c, common/w1save): the NAND's ID, a factory
 * bad block inside the partition (the testbench's +bad=130), records from
 * 100 bytes to 96 KB written, read back, rewritten, deleted, and all of it
 * again after a remount. Prints the time each step takes and
 * "W1 SAVE PASS".
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <errno.h>
#include <string.h>
#include <watch1/nand.h>
#include <watch1/save.h>

#define KEY_SETTINGS 0x53455454u   /* "SETT" */
#define KEY_GAME     0x47414D45u   /* "GAME" */
#define KEY_BIG      0x42494721u

static uint8_t buf[100 * 1024], want[100 * 1024];
static int errors;

#define CHECK(c) do { if (!(c)) { errors++; printk("FAIL line %d: %s\n", __LINE__, #c); } } while (0)

static void fill(uint8_t *p, uint32_t len, uint32_t seed)
{
	for (uint32_t i = 0; i < len; i++) {
		p[i] = (uint8_t)(seed * 31 + i * 7 + (i >> 9));
	}
}

static bool holds(uint32_t key, uint32_t len, uint32_t seed)
{
	fill(want, len, seed);
	return w1_save_read(key, buf, sizeof(buf)) == (int)len && memcmp(buf, want, len) == 0;
}

static uint32_t t0;
static void lap(const char *what)
{
	uint32_t t = k_cycle_get_32();

	/* the CLINT counts 1 MHz in the devicetree: k_cycle is in µs of the
	 * simulated timer (8 SoC cycles each) */
	printk("  %-34s %6u timer ticks\n", what, t - t0);
	t0 = k_cycle_get_32();
}

int main(void)
{
	int free0;

	printk("NAND id %04x\n", w1_nand_id());
	CHECK(w1_nand_id() == 0x0B37);
	CHECK(w1_nand_is_bad(130));
	free0 = w1_save_free();
	printk("save: %d blocks free\n", free0);
	CHECK(free0 == 127);
	CHECK(w1_save_read(KEY_SETTINGS, buf, sizeof(buf)) == -ENOENT);

	t0 = k_cycle_get_32();
	fill(want, 100, 1);
	CHECK(w1_save_write(KEY_SETTINGS, want, 100) == 0);
	lap("write 100 B");
	fill(want, 32768, 2);
	CHECK(w1_save_write(KEY_GAME, want, 32768) == 0);
	lap("write 32 KB");
	fill(want, 98304, 3);
	CHECK(w1_save_write(KEY_BIG, want, 98304) == 0);
	lap("write 96 KB");
	CHECK(holds(KEY_SETTINGS, 100, 1));
	lap("read 100 B");
	CHECK(holds(KEY_GAME, 32768, 2));
	lap("read 32 KB");
	CHECK(holds(KEY_BIG, 98304, 3));

	/* rewrite three times: the oldest copies get erased */
	for (uint32_t v = 10; v < 13; v++) {
		fill(want, 32768, v);
		CHECK(w1_save_write(KEY_GAME, want, 32768) == 0);
	}
	lap("3 rewrites of 32 KB");
	CHECK(holds(KEY_GAME, 32768, 12));
	CHECK(w1_save_delete(KEY_BIG) == 0);
	CHECK(w1_save_read(KEY_BIG, buf, sizeof(buf)) == -ENOENT);
	printk("save: %d blocks free\n", w1_save_free());
	CHECK(w1_save_free() == free0 - 3);   /* settings, game and its copy before */

	/* as after a reboot */
	CHECK(w1_save_mount() == 0);
	lap("mount (128 blocks)");
	CHECK(holds(KEY_SETTINGS, 100, 1));
	CHECK(holds(KEY_GAME, 32768, 12));
	CHECK(w1_save_read(KEY_BIG, buf, sizeof(buf)) == -ENOENT);
	CHECK(w1_save_free() == free0 - 3);

	if (errors == 0) {
		printk("W1 SAVE PASS\n");
	} else {
		printk("W1 SAVE FAIL (%d)\n", errors);
	}
	return 0;
}
