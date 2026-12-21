/*
 * w1_ppg.c — Analog Devices MAXM86161 driver (w1_ppg.h).
 * Register map per Analog Devices MAXM86161 datasheet rev 2.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_ppg.h"

#include <errno.h>

#define R_INT_STATUS1     0x00
#define R_INT_ENABLE1     0x02 /* [7] A_FULL_EN */
#define R_FIFO_DATA_CNT   0x07
#define R_FIFO_DATA       0x08 /* 3 bytes/sample: [23:19] tag, [18:0] data */
#define R_FIFO_CONFIG1    0x09 /* FIFO_A_FULL threshold */
#define R_FIFO_CONFIG2    0x0A /* [4] FLUSH_FIFO, [1] FIFO_RO */
#define R_SYSTEM_CTRL     0x0D /* [2] LP_MODE, [1] SHDN, [0] RESET */
#define R_PPG_CONFIG1     0x11 /* [3:2] ADC_RGE (2=16uA), [1:0] TINT (3=117us) */
#define R_PPG_CONFIG2     0x12 /* [7:3] PPG_SR (0=25 sps), [2:0] SMP_AVE */
#define R_LED_SEQ1        0x20 /* [7:4] LEDC2, [3:0] LEDC1 */
#define R_LED_SEQ2        0x21 /* [7:4] LEDC4, [3:0] LEDC3 */
#define R_LED_SEQ3        0x22 /* [7:4] LEDC6, [3:0] LEDC5 */
#define R_LED1_PA         0x23
#define R_LED2_PA         0x24
#define R_LED3_PA         0x25
#define R_LED_RANGE1      0x2A /* 0x00 = 31 mA full scale on LED1/2/3 */
#define R_PART_ID         0xFF /* fixed 0x36 */

#define PART_ID_VAL       0x36
#define SYS_RESET         0x01
#define SYS_SHDN          0x02
#define SYS_LP_MODE       0x04

/* LED sequence slot codes */
#define SEQ_NONE          0x0
#define SEQ_LED1          0x1 /* Green */
#define SEQ_LED2          0x2 /* IR */
#define SEQ_LED3          0x3 /* Red */
#define SEQ_AMBIENT       0x9 /* Direct ambient exposure */

static int wr(struct w1_ppg *p, uint8_t reg, uint8_t val)
{
	return p->ops->write(p->ops->ctx, reg, val);
}

static int rd(struct w1_ppg *p, uint8_t reg, uint8_t *buf, uint8_t n)
{
	return p->ops->read(p->ops->ctx, reg, buf, n);
}

static uint8_t ma_to_pa(uint8_t ma)
{
	if (ma == 0) {
		return 0;
	}
	if (ma > W1_PPG_MAX_MA) {
		ma = W1_PPG_MAX_MA;
	}
	/* 31 mA full-scale across 255 steps -> pa = round(ma * 255 / 31) */
	uint32_t v = ((uint32_t)ma * 255u + 15u) / 31u;
	return v > 255u ? 255u : (uint8_t)v;
}

int w1_ppg_init(struct w1_ppg *p, const struct w1_ppg_ops *ops)
{
	uint8_t id = 0, sc = 0;

	if (!p || !ops || !ops->write || !ops->read) {
		return -EINVAL;
	}
	p->ops = ops;
	p->ready = false;
	p->mode = W1_PPG_OFF;

	if (rd(p, R_PART_ID, &id, 1) != 0) {
		return -EIO;
	}
	if (id != PART_ID_VAL) {
		return -ENODEV;
	}

	/* Soft reset */
	if (wr(p, R_SYSTEM_CTRL, SYS_RESET) != 0) {
		return -EIO;
	}
	for (int i = 0; i < 16; i++) {
		if (rd(p, R_SYSTEM_CTRL, &sc, 1) != 0) {
			return -EIO;
		}
		if ((sc & SYS_RESET) == 0) {
			break;
		}
	}
	if (sc & SYS_RESET) {
		return -ETIMEDOUT;
	}

	/* Enter shutdown while configuring */
	if (wr(p, R_SYSTEM_CTRL, SYS_SHDN) != 0) {
		return -EIO;
	}
	/* Lock 31 mA full-scale range for KUT-1 rail safety; zero PA */
	if (wr(p, R_LED_RANGE1, 0x00) != 0 ||
	    wr(p, R_LED1_PA, 0x00) != 0 ||
	    wr(p, R_LED2_PA, 0x00) != 0 ||
	    wr(p, R_LED3_PA, 0x00) != 0) {
		return -EIO;
	}
	/* PPG_CONFIG1: 16 uA ADC range (2<<2), 117.3 us integration (3) = 0x0B
	 * PPG_CONFIG2: 25 sps (0<<3), 2x sample average (1) = 0x01 */
	if (wr(p, R_PPG_CONFIG1, 0x0B) != 0 ||
	    wr(p, R_PPG_CONFIG2, 0x01) != 0) {
		return -EIO;
	}
	/* FIFO: almost-full at 16 samples left, rollover on, flush */
	if (wr(p, R_FIFO_CONFIG1, 0x10) != 0 ||
	    wr(p, R_FIFO_CONFIG2, 0x12) != 0) {
		return -EIO;
	}

	p->ready = true;
	return 0;
}

int w1_ppg_shutdown(struct w1_ppg *p)
{
	if (!p) {
		return -EINVAL;
	}
	if (wr(p, R_INT_ENABLE1, 0x00) != 0 ||
	    wr(p, R_LED1_PA, 0x00) != 0 ||
	    wr(p, R_LED2_PA, 0x00) != 0 ||
	    wr(p, R_LED3_PA, 0x00) != 0 ||
	    wr(p, R_SYSTEM_CTRL, SYS_SHDN) != 0) {
		return -EIO;
	}
	p->mode = W1_PPG_OFF;
	return 0;
}

int w1_ppg_start(struct w1_ppg *p, enum w1_ppg_mode mode, uint8_t led_ma)
{
	uint8_t seq1 = 0, seq2 = 0, pa1 = 0, pa2 = 0, pa3 = 0;

	if (!p) {
		return -EINVAL;
	}
	if (mode == W1_PPG_OFF) {
		return w1_ppg_shutdown(p);
	}
	uint8_t pa = ma_to_pa(led_ma ? led_ma : 1u);

	switch (mode) {
	case W1_PPG_HR:
		seq1 = (uint8_t)((SEQ_AMBIENT << 4) | SEQ_LED1);
		seq2 = 0x00;
		pa1 = pa;
		break;
	case W1_PPG_SPO2:
		seq1 = (uint8_t)((SEQ_LED3 << 4) | SEQ_LED2);
		seq2 = SEQ_AMBIENT;
		pa2 = pa;
		pa3 = pa;
		break;
	default:
		return -EINVAL;
	}

	/* Shut down, flush FIFO, apply sequence and clamped PA, then wake in LP_MODE */
	if (wr(p, R_SYSTEM_CTRL, SYS_SHDN) != 0 ||
	    wr(p, R_LED_RANGE1, 0x00) != 0 ||
	    wr(p, R_LED_SEQ1, seq1) != 0 ||
	    wr(p, R_LED_SEQ2, seq2) != 0 ||
	    wr(p, R_LED_SEQ3, 0x00) != 0 ||
	    wr(p, R_LED1_PA, pa1) != 0 ||
	    wr(p, R_LED2_PA, pa2) != 0 ||
	    wr(p, R_LED3_PA, pa3) != 0 ||
	    wr(p, R_FIFO_CONFIG2, 0x12) != 0 ||
	    wr(p, R_INT_ENABLE1, 0x00) != 0 || /* polled mode: leave PPG_INT_N masked so EXP_INT_N doesn't latch low */
	    wr(p, R_SYSTEM_CTRL, SYS_LP_MODE) != 0) {
		return -EIO;
	}
	p->mode = mode;
	return 0;
}

int w1_ppg_read_fifo(struct w1_ppg *p, struct w1_ppg_sample *out, size_t max_samples)
{
	uint8_t cnt = 0;

	if (!p || (!out && max_samples > 0)) {
		return -EINVAL;
	}
	if (rd(p, R_FIFO_DATA_CNT, &cnt, 1) != 0) {
		return -EIO;
	}
	size_t n = cnt;
	if (n > max_samples) {
		n = max_samples;
	}
	for (size_t i = 0; i < n; i++) {
		uint8_t b[3];

		if (rd(p, R_FIFO_DATA, b, 3) != 0) {
			return -EIO;
		}
		uint32_t word = ((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 8) | b[2];
		out[i].tag = (uint8_t)((word >> 19) & 0x1Fu);
		out[i].value = word & 0x7FFFFu;
	}
	return (int)n;
}
