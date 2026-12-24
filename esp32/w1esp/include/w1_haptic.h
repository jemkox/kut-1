/*
 * w1_haptic.h — the vibration motor: a TI DRV2605L (I2C 0x5A, contract
 * §7.4) driving a 6 x 2.5 mm coin LRA (INEED LRA0625 class: 0.7 Vrms
 * rated, 0.75 Vrms at most, 260 Hz). Plain C over two I2C callbacks, tested
 * on the PC against a register model of the chip (tests/esp32/test_haptic.c).
 *
 * The DRV2605L plays its built-in effect library (the LRA library, 6):
 * effect IDs 1-123 as in TI's datasheet table, which the link's HAPTIC
 * message carries. At start-up the driver runs the chip's auto-calibration
 * for the LRA (about a second), then leaves it in standby between effects.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_HAPTIC_H
#define W1_HAPTIC_H

#include <stdbool.h>
#include <stdint.h>

/* a few library effects (DRV2605L datasheet, "Waveform Library Effects") */
enum {
	W1_FX_STRONG_CLICK = 1,     /* touch feedback */
	W1_FX_DOUBLE_CLICK = 10,    /* a notification */
	W1_FX_BUZZ = 47,            /* Buzz 1, 100 % */
	W1_FX_PULSING_STRONG = 52,  /* an incoming call, find the watch */
};

/* the LRA's numbers, as register values (w1_haptic.c says how they come
 * from the motor's datasheet) */
struct w1_haptic_lra {
	uint8_t rated_voltage;      /* 0x16 */
	uint8_t od_clamp;           /* 0x17 */
	uint8_t drive_time;         /* CONTROL1[4:0] */
};
extern const struct w1_haptic_lra w1_haptic_lra0625;   /* donor 6x2.5 mm, 0.7 Vrms, 260 Hz */
extern const struct w1_haptic_lra w1_haptic_vg0415;    /* A10 Vybronics VG0415001W: 4x1.5 mm, 0.40 Vrms, 240 Hz */

struct w1_haptic_ops {
	void *ctx;
	int (*write)(void *ctx, uint8_t reg, uint8_t val);   /* 0 or <0 */
	int (*read)(void *ctx, uint8_t reg, uint8_t *val);
	void (*sleep_ms)(void *ctx, uint32_t ms);
};

struct w1_haptic {
	const struct w1_haptic_ops *ops;
	bool ready;
	bool active;                 /* playing or awaiting standby transition */
	uint8_t effect, left;        /* plays still to come */
	bool forever;
	uint8_t cal_comp, cal_bemf, bemf_gain;   /* the calibration's results */
};

/* reset, calibrate, standby: 0, -EIO (no chip), -EAGAIN (calibration failed:
 * the motor is missing or its numbers are wrong) */
int w1_haptic_init(struct w1_haptic *h, const struct w1_haptic_ops *ops,
		   const struct w1_haptic_lra *lra);
#define W1_HAPTIC_FOREVER 255
/* play effect (1-123) repeat + 1 times, 100 ms apart (W1_HAPTIC_FOREVER:
 * until w1_haptic_stop); 0, -EINVAL, -EIO */
int w1_haptic_play(struct w1_haptic *h, uint8_t effect, uint8_t repeat);
/* stop now */
int w1_haptic_stop(struct w1_haptic *h);
/* call every few tens of ms: starts the next group of repeats when the
 * last has played, and puts the chip in standby when all have */
void w1_haptic_poll(struct w1_haptic *h);
/* still playing */
bool w1_haptic_busy(struct w1_haptic *h);

#endif
