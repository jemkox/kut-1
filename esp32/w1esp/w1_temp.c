/*
 * w1_temp.c — Analog Devices MAX30208 driver (w1_temp.h).
 * Register map per Analog Devices MAX30208 datasheet rev 1.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_temp.h"

#include <errno.h>
#include <stddef.h>

#define R_INT_STATUS      0x00 /* [0] TEMP_RDY */
#define R_INT_ENABLE      0x01 /* [0] TEMP_RDY_EN */
#define R_FIFO_DATA_CNT   0x07 /* unread 16-bit samples in FIFO */
#define R_FIFO_DATA       0x08 /* 2 bytes big-endian signed, 0.005 C/LSB */
#define R_FIFO_CONFIG2    0x0A /* [4] FLUSH_FIFO, [1] FIFO_RO */
#define R_SYSTEM_CTRL     0x0C /* [0] RESET */
#define R_TEMP_SETUP      0x14 /* [7:6] RFU=11 (must stay 1), [0] CONVERT_T */
#define R_GPIO_SETUP      0x20 /* [7:6] GPIO1_MODE, [1:0] GPIO0_MODE */
#define R_PART_ID         0xFF /* fixed 0x30 */

#define PART_ID_VAL       0x30
#define SYS_RESET         0x01
#define TEMP_CONVERT_CMD  0xC1 /* RFU bits [7:6]=11 + CONVERT_T=1 */

static int wr(struct w1_temp *t, uint8_t reg, uint8_t val)
{
	return t->ops->write(t->ops->ctx, reg, val);
}

static int rd(struct w1_temp *t, uint8_t reg, uint8_t *buf, uint8_t n)
{
	return t->ops->read(t->ops->ctx, reg, buf, n);
}

int w1_temp_init(struct w1_temp *t, const struct w1_temp_ops *ops)
{
	uint8_t id = 0, sc = 0;

	if (!t || !ops || !ops->write || !ops->read) {
		return -EINVAL;
	}
	t->ops = ops;
	t->ready = false;

	if (rd(t, R_PART_ID, &id, 1) != 0) {
		return -EIO;
	}
	if (id != PART_ID_VAL) {
		return -ENODEV;
	}

	if (wr(t, R_SYSTEM_CTRL, SYS_RESET) != 0) {
		return -EIO;
	}
	for (int i = 0; i < 16; i++) {
		if (rd(t, R_SYSTEM_CTRL, &sc, 1) != 0) {
			return -EIO;
		}
		if ((sc & SYS_RESET) == 0) {
			break;
		}
	}
	if (sc & SYS_RESET) {
		return -ETIMEDOUT;
	}

	/* Keep GPIO0 & GPIO1 as high-Z inputs (0x00) and INT disabled so
	 * GPIO0/TEMP_INT_N stays pulled high by R609 (address stays 0x51). */
	if (wr(t, R_GPIO_SETUP, 0x00) != 0 ||
	    wr(t, R_INT_ENABLE, 0x00) != 0 ||
	    wr(t, R_FIFO_CONFIG2, 0x12) != 0) { /* FLUSH_FIFO | FIFO_RO */
		return -EIO;
	}

	t->ready = true;
	return 0;
}

int w1_temp_trigger(struct w1_temp *t)
{
	if (!t) {
		return -EINVAL;
	}
	/* Flush stale FIFO entries and start a single-shot conversion */
	if (wr(t, R_FIFO_CONFIG2, 0x12) != 0 ||
	    wr(t, R_TEMP_SETUP, TEMP_CONVERT_CMD) != 0) {
		return -EIO;
	}
	return 0;
}

int w1_temp_read_mc(struct w1_temp *t, int32_t *temp_mc)
{
	uint8_t st = 0, cnt = 0, b[2];

	if (!t || !temp_mc) {
		return -EINVAL;
	}
	if (rd(t, R_INT_STATUS, &st, 1) != 0 ||
	    rd(t, R_FIFO_DATA_CNT, &cnt, 1) != 0) {
		return -EIO;
	}
	if ((st & 0x01) == 0 && cnt == 0) {
		return -EAGAIN;
	}
	if (cnt == 0) {
		return -EAGAIN;
	}
	if (rd(t, R_FIFO_DATA, b, 2) != 0) {
		return -EIO;
	}
	int16_t raw = (int16_t)(((uint16_t)b[0] << 8) | b[1]);
	*temp_mc = (int32_t)raw * 5; /* 0.005 C = 5 millidegrees C per LSB */
	return 0;
}
