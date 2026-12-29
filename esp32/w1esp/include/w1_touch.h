/*
 * w1_touch.h — the CST820 touch controller's reports (contract §7.4) turned
 * into TOUCH_EVENT messages (§10.4): down, move, up, long press and the
 * four swipes. Plain C; the ESP-IDF code reads the chip over I2C and feeds
 * the reports in.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_TOUCH_H
#define W1_TOUCH_H

#include <stdbool.h>
#include <stdint.h>

#define W1_TOUCH_REPORT_LEN 15   /* bytes read from register 00h (CST820) */
#define W1_TOUCH_CHSC_LEN   7    /* bytes read from register 02h (CHSC6540 @ 0x2E) */
#define W1_TOUCH_MOVE_PX    8    /* a MOVE once the finger has gone this far */
#define W1_TOUCH_MOVE_MS    20   /* and not more often than this */
#define W1_TOUCH_LONG_MS    600  /* held this long within LONG_PX: LONG */
#define W1_TOUCH_LONG_PX    20
#define W1_TOUCH_SWIPE_PX   80   /* moved this far in under SWIPE_MS: a swipe */
#define W1_TOUCH_SWIPE_MS   600

struct w1_touch {
	bool down, long_sent;
	uint16_t x0, y0, x, y, mx, my;   /* panel pixels: start, now, last MOVE */
	uint32_t t0, tm;
};

struct w1_touch_event {
	uint8_t event, x, y;             /* W1_TOUCH_*, pixels / 2 */
	uint32_t t_ms;
};

/* fingers, x and y of the first point; false if the report is not one */
bool w1_touch_parse(const uint8_t r[W1_TOUCH_REPORT_LEN], uint8_t *fingers, uint16_t *x,
		    uint16_t *y);
/* Chipsemi CHSC6540 (I2C 0x2E, 7 bytes read starting at reg 0x02) */
bool w1_touch_parse_chsc6540(const uint8_t r[W1_TOUCH_CHSC_LEN], uint8_t *fingers, uint16_t *x,
			     uint16_t *y);
/* a point in the panel's own frame to the watch's, for a picture turned
 * rot degrees clockwise on the panel (0, 90, 180, 270; w1_amoled_set_rotation) */
void w1_touch_turn(uint16_t rot, uint16_t *x, uint16_t *y);
/* one sample; writes up to 2 events, returns how many */
int w1_touch_sample(struct w1_touch *t, bool pressed, uint16_t x, uint16_t y, uint32_t now_ms,
		    struct w1_touch_event ev[2]);
/* the 7-byte TOUCH_EVENT payload */
void w1_touch_payload(const struct w1_touch_event *ev, uint8_t p[7]);

#endif
