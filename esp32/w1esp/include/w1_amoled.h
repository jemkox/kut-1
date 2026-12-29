/*
 * w1_amoled.h — the 1.43" 466 x 466 QSPI AMOLED (CO5300 on the watch's
 * TOH143XRT-01CG2 module, SH8601 or CO5300 on the Waveshare ESP32-S3 board; the same
 * protocol) driven by the ESP32-S3 in Lite mode. Plain C over one SPI
 * callback, tested against tb/co5300_model.sv (make amoled_test).
 *
 * The panel takes a transaction as: opcode, 24-bit address (command in its
 * middle byte) and command parameters on line D0, then for pixels (opcode
 * 32h) RGB565 on all four lines. The ESP32's SPI sends commands and
 * addresses on one line only and data on four, so every transaction here
 * is quad data: the single-line part spelled out on D0, one bit to a
 * nibble (0001 or 0000), and the pixels after it, two nibbles a byte, high
 * nibble first, high byte first.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_AMOLED_H
#define W1_AMOLED_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define W1_AMOLED_WIDTH 466
#define W1_AMOLED_HEIGHT 466

struct w1_amoled_ops {
	void *ctx;
	/* quad-data bytes of one transaction: CS falls before the first part
	 * and rises after the one with last = true; 0 or <0 */
	int (*write)(void *ctx, const uint8_t *b, size_t n, bool last);
	void (*sleep_ms)(void *ctx, uint32_t ms);
	/* panel power (the board's AMOLED_EN) and RESET (true = held in reset);
	 * may be NULL */
	void (*power)(void *ctx, bool on);
	void (*reset)(void *ctx, bool active);
	/* the same on one line (D0 only), for split mode; may be NULL */
	int (*write1)(void *ctx, const uint8_t *b, size_t n, bool last);
};

/* the controller's init sequence */
enum w1_amoled_chip {
	W1_AMOLED_CO5300,     /* the watch's TOH143XRT-01CG2 (the maker's sequence) */
	W1_AMOLED_SH8601,     /* the Waveshare ESP32-S3-Touch-AMOLED-1.43 */
	W1_AMOLED_CO5300_WS,  /* the same board's CO5300 version (Waveshare's sequence) */
};

struct w1_amoled {
	const struct w1_amoled_ops *ops;
	enum w1_amoled_chip chip;
	uint8_t level;                /* the last brightness asked for */
	uint16_t col0, row0;          /* where the visible pixels start in the driver */
	uint8_t buf[2048];            /* pixel bytes on their way out */
	bool single;                  /* everything on D0 (0x02 writes), no quad */
	bool split;                   /* commands and the pixel header through
				       * write1, the pixels quad through write */
	uint16_t rot;                 /* the picture's turn on the panel, degrees clockwise */
};

/* power, reset, the maker's init sequence, sleep out (120 ms); the panel
 * stays dark until w1_amoled_on(). col0: the module's first visible
 * column (6 on both boards). 0 or <0 */
int w1_amoled_init(struct w1_amoled *a, const struct w1_amoled_ops *ops,
		   enum w1_amoled_chip chip, uint16_t col0, uint16_t row0);
/* single-line mode, set before w1_amoled_init: commands and pixels both
 * go out on D0 as plain 0x02 writes (the bus is then single-line too) */
void w1_amoled_set_single(struct w1_amoled *a, bool single);
/* split mode (needs ops->write1): the panel's own framing, one line for
 * commands and the 0x32 header, four for the pixels */
void w1_amoled_set_split(struct w1_amoled *a, bool split);
/* the picture turned 0, 90, 180 or 270 degrees clockwise on the panel (the panel
 * cannot scan backwards itself: its drawing says so). KUT-1's panel sits a quarter
 * turn anticlockwise in the case, its flex at 9 o'clock, so it needs 90 */
int w1_amoled_set_rotation(struct w1_amoled *a, uint16_t degrees);
int w1_amoled_cmd(struct w1_amoled *a, uint8_t cmd, const uint8_t *p, size_t n);
int w1_amoled_on(struct w1_amoled *a, bool on);            /* display on / off */
int w1_amoled_brightness(struct w1_amoled *a, uint8_t level);
/* w x h pixels (native RGB565, rows pitch pixels apart) at x, y. The panel
 * takes even starts and sizes only: -EINVAL otherwise */
int w1_amoled_write(struct w1_amoled *a, uint16_t x, uint16_t y, uint16_t w, uint16_t h,
		    const uint16_t *px, uint16_t pitch);
/* sleep in / out while the screen is dark: display off alone keeps the panel's
 * converter, oscillator and scan running. The picture memory is kept. At least
 * 120 ms from one to the other (the caller's care) */
int w1_amoled_sleep(struct w1_amoled *a, bool sleep);

#endif
