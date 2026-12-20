/*
 * w1_ppg.h — Optical HR/SpO2 sensor: Analog Devices MAXM86161 (U701, back flex,
 * I2C 0x62, powered by PPG_LDO_EN on TCA6416A P1_3, PPG_INT_N on P0_2).
 * Plain C11 over two I2C callbacks, tested on the PC against a register
 * model (tests/esp32/test_ppg.c).
 *
 * Power budget note (STATUS B2): KUT-1 caps LED range to 31 mA full-scale
 * (LED_RANGE1 = 0x00) and software-clamps pulse amplitude to W1_PPG_MAX_MA
 * (25 mA) so optical pulses never dip VBAT or overload TPS63900.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_PPG_H
#define W1_PPG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define W1_PPG_ADDR   0x62
#define W1_PPG_MAX_MA 25u

struct w1_ppg_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);            /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *buf, uint8_t n); /* burst read */
};

enum w1_ppg_mode {
	W1_PPG_OFF,  /* shutdown (<2 uA) */
	W1_PPG_HR,   /* LED1 (Green) + Ambient cancellation, 25 sps */
	W1_PPG_SPO2, /* LED2 (IR) + LED3 (Red) + Ambient, 25 sps */
};

/* 5-bit FIFO sample tag (MAXM86161 datasheet Table 1) */
enum w1_ppg_tag {
	W1_PPG_TAG_LED1    = 0x01, /* Green (LED1) */
	W1_PPG_TAG_LED2    = 0x02, /* IR (LED2) */
	W1_PPG_TAG_LED3    = 0x03, /* Red (LED3) */
	W1_PPG_TAG_AMBIENT = 0x04, /* Direct ambient */
	W1_PPG_TAG_INVALID = 0x1E,
	W1_PPG_TAG_EMPTY   = 0x1F,
};

struct w1_ppg_sample {
	uint8_t tag;    /* 5-bit FIFO tag (W1_PPG_TAG_*) */
	uint32_t value; /* 19-bit unsigned photodiode ADC count */
};

struct w1_ppg {
	const struct w1_ppg_ops *ops;
	bool ready;
	enum w1_ppg_mode mode;
};

/* Verify PART_ID (0x36), soft-reset, lock 31 mA LED range, leave in shutdown.
 * Returns 0, -EIO, -ENODEV, or -ETIMEDOUT. */
int w1_ppg_init(struct w1_ppg *p, const struct w1_ppg_ops *ops);

/* Start HR or SpO2 acquisition, or enter shutdown (W1_PPG_OFF).
 * led_ma is clamped to [1, W1_PPG_MAX_MA] when active. */
int w1_ppg_start(struct w1_ppg *p, enum w1_ppg_mode mode, uint8_t led_ma);

/* Put chip into low-power shutdown (SHDN=1). */
int w1_ppg_shutdown(struct w1_ppg *p);

/* Read up to max_samples from the 128-word FIFO; returns count read (>=0) or <0. */
int w1_ppg_read_fifo(struct w1_ppg *p, struct w1_ppg_sample *out, size_t max_samples);

#endif
