/*
 * w1_spinand.c — the watch's SPI NAND through NAND_CTRL (SYSTEM_CONTRACT.md
 * §5.4): raw pages (<watch1/nand.h>) and, on top, the `save` partition's
 * record store (<watch1/save.h>, common/w1save).
 *
 * Every operation is ROW (and FEAT), then CMD; the controller runs the SPI
 * sequence and polls the NAND, then raises DONE and PLIC source 4. Page
 * data goes through the 4 KB NAND_BUF window, the spare bytes through
 * NAND_CTRL + 0x100, both a word at a time.
 *
 * At init: RESET, unprotect the array (status register A0h = 0), ECC on
 * and buffer read mode (B0h = 18h, the W25N04KV's defaults), CTRL.QUAD. The pins are the boot ROM's to hand over: it
 * sets CTRL.BUS_EN after the ESP32's HELLO_RSP (§8); with
 * CONFIG_W1_SPINAND_TAKE_BUS the driver sets it itself.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/init.h>
#include <zephyr/irq.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/sys_io.h>
#include <zephyr/logging/log.h>
#include <watch1/nand.h>
#include <watch1/save.h>
#include "w1save.h"

LOG_MODULE_REGISTER(w1_spinand, LOG_LEVEL_INF);

#define NODE DT_NODELABEL(nand)
#define REGS DT_REG_ADDR_BY_NAME(NODE, regs)
#define BUF  DT_REG_ADDR_BY_NAME(NODE, buf)

#define CTRL   0x000
#define STATUS 0x004
#define CMD    0x008
#define ROW    0x00C
#define FEAT   0x010
#define ID     0x014
#define SPARE  0x100

#define CTRL_BUS_EN  BIT(0)
#define CTRL_QUAD    BIT(1)
#define CTRL_IRQ_EN  BIT(2)
#define ST_BUSY      BIT(0)
#define ST_DONE      BIT(1)
#define ST_FAIL      BIT(2)
#define ST_TIMEOUT   BIT(3)

enum { C_READ = 1, C_PROGRAM, C_ERASE, C_ID, C_GET, C_SET, C_RESET };

/* the save partition (§9.2) */
#define SAVE_FIRST_BLOCK (0x02000000u / (W1_NAND_PAGES * W1_NAND_PAGE))
#define SAVE_BLOCKS      (0x02000000u / (W1_NAND_PAGES * W1_NAND_PAGE))

static K_MUTEX_DEFINE(lock);
static K_SEM_DEFINE(done_sem, 0, 1);
static bool ready;

static inline void wr(uint32_t off, uint32_t v) { sys_write32(v, REGS + off); }
static inline uint32_t rd(uint32_t off) { return sys_read32(REGS + off); }

static void isr(const void *arg)
{
	ARG_UNUSED(arg);
	if (rd(STATUS) & ST_DONE) {
		/* leave DONE / FAIL for op() to read; quiet the line */
		wr(CTRL, rd(CTRL) & ~CTRL_IRQ_EN);
		k_sem_give(&done_sem);
	}
}

/* one command; the status bits, or -EIO / -ETIMEDOUT */
static int op(uint32_t cmd, uint32_t row, uint32_t feat)
{
	uint32_t st;

	wr(STATUS, ST_DONE | ST_FAIL | ST_TIMEOUT);
	k_sem_reset(&done_sem);
	wr(ROW, row);
	wr(FEAT, feat);
	wr(CTRL, rd(CTRL) | CTRL_IRQ_EN);
	wr(CMD, cmd);
	/* an erase takes up to 10 ms, a page read 230 µs: the controller
	 * gives up at 20 ms */
	if (k_sem_take(&done_sem, K_MSEC(100)) != 0) {
		return -ETIMEDOUT;
	}
	st = rd(STATUS);
	wr(STATUS, ST_DONE | ST_FAIL | ST_TIMEOUT);
	return (st & (ST_FAIL | ST_TIMEOUT)) ? -EIO : (int)st;
}

static void buf_in(uint8_t *data, uint8_t *spare)
{
	if (data) {
		for (uint32_t i = 0; i < W1_NAND_PAGE; i += 4) {
			sys_put_le32(sys_read32(BUF + i), data + i);
		}
	}
	if (spare) {
		for (uint32_t i = 0; i < W1_NAND_SPARE; i += 4) {
			sys_put_le32(rd(SPARE + i), spare + i);
		}
	}
}

static void buf_out(const uint8_t *data, const uint8_t *spare)
{
	for (uint32_t i = 0; i < W1_NAND_PAGE; i += 4) {
		sys_write32(data ? sys_get_le32(data + i) : 0xFFFFFFFFu, BUF + i);
	}
	for (uint32_t i = 0; i < W1_NAND_SPARE; i += 4) {
		wr(SPARE + i, spare ? sys_get_le32(spare + i) : 0xFFFFFFFFu);
	}
}

int w1_nand_read(uint32_t row, uint8_t *data, uint8_t *spare)
{
	int st;

	if (!ready) {
		return -ENODEV;
	}
	k_mutex_lock(&lock, K_FOREVER);
	st = op(C_READ, row, 0);
	if (st >= 0) {
		buf_in(data, spare);
		st = (st >> 4) & 3;     /* ECCS[1:0] */
	}
	k_mutex_unlock(&lock);
	return st;
}

int w1_nand_program(uint32_t row, const uint8_t *data, const uint8_t *spare)
{
	int st;

	if (!ready) {
		return -ENODEV;
	}
	k_mutex_lock(&lock, K_FOREVER);
	buf_out(data, spare);
	st = op(C_PROGRAM, row, 0);
	k_mutex_unlock(&lock);
	return st < 0 ? -EIO : 0;
}

int w1_nand_erase(uint32_t block)
{
	int st;

	if (!ready) {
		return -ENODEV;
	}
	k_mutex_lock(&lock, K_FOREVER);
	st = op(C_ERASE, block * W1_NAND_PAGES, 0);
	k_mutex_unlock(&lock);
	return st < 0 ? -EIO : 0;
}

bool w1_nand_is_bad(uint32_t block)
{
	int st;
	bool bad;

	if (!ready) {
		return true;
	}
	k_mutex_lock(&lock, K_FOREVER);
	st = op(C_READ, block * W1_NAND_PAGES, 0);
	bad = st < 0 || (rd(SPARE) & 0xFF) != 0xFF || (rd(SPARE + 128) & 0xFF) != 0xFF;
	k_mutex_unlock(&lock);
	return bad;
}

void w1_nand_mark_bad(uint32_t block)
{
	uint8_t spare[W1_NAND_SPARE];

	memset(spare, 0xFF, sizeof(spare));
	spare[0] = 0x00;
	w1_nand_program(block * W1_NAND_PAGES, NULL, spare);
	LOG_WRN("block %u marked bad", block);
}

int w1_nand_id(void)
{
	int st;

	k_mutex_lock(&lock, K_FOREVER);
	st = op(C_ID, 0, 0);
	if (st >= 0) {
		st = (int)(rd(ID) & 0xFF) << 8 | (int)((rd(ID) >> 8) & 0xFF);
	}
	k_mutex_unlock(&lock);
	return st;
}

/* ---- the save partition ---- */

#ifdef CONFIG_W1_SAVE
static struct w1save store;
static bool mounted;

static int s_read(void *c, uint32_t row, uint8_t *data)
{
	ARG_UNUSED(c);
	return w1_nand_read(row, data, NULL);
}
static bool s_bad(void *c, uint32_t block) { ARG_UNUSED(c); return w1_nand_is_bad(block); }
static int s_program(void *c, uint32_t row, const uint8_t *data)
{
	ARG_UNUSED(c);
	return w1_nand_program(row, data, NULL);
}
static int s_erase(void *c, uint32_t block) { ARG_UNUSED(c); return w1_nand_erase(block); }
static void s_mark_bad(void *c, uint32_t block) { ARG_UNUSED(c); w1_nand_mark_bad(block); }

static const struct w1save_nand save_nand = {
	NULL, s_read, s_bad, s_program, s_erase, s_mark_bad,
};
static K_MUTEX_DEFINE(save_lock);

#define SAVE_CALL(expr)                                                                    \
	do {                                                                               \
		int r_;                                                                    \
		if (!mounted) {                                                            \
			return -ENODEV;                                                    \
		}                                                                          \
		k_mutex_lock(&save_lock, K_FOREVER);                                       \
		r_ = (expr);                                                               \
		k_mutex_unlock(&save_lock);                                                \
		return r_;                                                                 \
	} while (0)

int w1_save_write(uint32_t key, const void *data, uint32_t len)
{
	SAVE_CALL(w1save_write(&store, key, data, len));
}

int w1_save_read(uint32_t key, void *buf, uint32_t max)
{
	SAVE_CALL(w1save_read(&store, key, buf, max));
}

int w1_save_delete(uint32_t key)
{
	SAVE_CALL(w1save_delete(&store, key));
}

int w1_save_free(void)
{
	SAVE_CALL((int)w1save_free(&store));
}

int w1_save_mount(void)
{
	int r;

	if (!ready) {
		return -ENODEV;
	}
	k_mutex_lock(&save_lock, K_FOREVER);
	r = w1save_mount(&store, &save_nand, SAVE_FIRST_BLOCK, SAVE_BLOCKS);
	mounted = r == 0;
	k_mutex_unlock(&save_lock);
	return r;
}
#endif

static int w1_spinand_init(void)
{
	uint32_t ctrl = (uint32_t)DT_PROP(NODE, sck_div) << 8;

	IRQ_CONNECT(DT_IRQN(NODE), DT_IRQ(NODE, priority), isr, NULL, 0);
	irq_enable(DT_IRQN(NODE));
	if (!(rd(CTRL) & CTRL_BUS_EN)) {
		if (!IS_ENABLED(CONFIG_W1_SPINAND_TAKE_BUS)) {
			LOG_ERR("NAND pins not handed over (CTRL.BUS_EN clear)");
			return 0;
		}
	}
	wr(CTRL, ctrl | CTRL_BUS_EN);
	ready = true;
	if (op(C_RESET, 0, 0) < 0 || op(C_SET, 0, 0xA0) < 0 ||
	    op(C_SET, 0, 0xB0 | 0x18 << 8) < 0) {
		LOG_ERR("NAND does not answer");
		ready = false;
		return 0;
	}
	wr(CTRL, ctrl | CTRL_BUS_EN | CTRL_QUAD);
#ifdef CONFIG_W1_SAVE
	w1_save_mount();
#endif
	return 0;
}

SYS_INIT(w1_spinand_init, POST_KERNEL, 60);
