/*
 * W1 Clock: the HOME image's first watch face, LVGL on the display streamer
 * (drivers/display/w1_fbq.c). Black background (an AMOLED pixel that is off
 * draws no power), a ring that fills with the seconds, the time and the
 * date. Only what changed is redrawn, once a second: the ring's new segment
 * and, each minute, the time.
 *
 * The FPGA has no clock of its own: the time comes from the ESP32 over the
 * link (drivers/link: HELLO_RSP, then TIME_SYNC with the time zone,
 * contract §10.4). The face says HELLO(stage 2) once it is built, which
 * tells the ESP32 the boot worked. With no ESP32 answering (the plain
 * simulation) it starts from START_* below and counts with the uptime.
 * After two redrawn seconds it prints the time it shows and "W1 CLOCK
 * PASS" (the simulation's end marker) and carries on.
 *
 * Swiping up shows the games in the assets index (games.c); tapping one
 * starts it on its console image, swiping down goes back to the face.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/sys/printk.h>
#include <lvgl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <watch1/link.h>
#include "art.h"
#include "games.h"

/* 96 px tabular digits (src/w1_font_clock_96.c, make clock_font) */
LV_FONT_DECLARE(w1_font_clock_96);

/* without the ESP32: Friday 13 November 2026 10:08:57 */
#define START_UNIX 1794564537ull

#define RING_W 14
/* SYSCTL.SCRATCH: 1 while a second is redrawn (make zephyr_clock_prof) */
#define SYSCTL_SCRATCH 0x10005014u
#define ACCENT 0x36D399                 /* the ring's colour */

static const char *const wday[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char *const month[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
				      "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

static lv_obj_t *ring, *time_lbl, *date_lbl, *sec_lbl;

static void build_face(void)
{
	lv_obj_t *scr = lv_screen_active();

	lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
	lv_obj_set_scrollbar_mode(scr, LV_SCROLLBAR_MODE_OFF);

	/* the seconds ring: a dim track, filled clockwise from 12 o'clock */
	ring = lv_arc_create(scr);
	lv_obj_set_size(ring, 446, 446);
	lv_obj_center(ring);
	lv_arc_set_rotation(ring, 270);
	lv_arc_set_bg_angles(ring, 0, 360);
	lv_arc_set_range(ring, 0, 60);
	lv_obj_remove_style(ring, NULL, LV_PART_KNOB);
	lv_obj_remove_flag(ring, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_style_arc_width(ring, RING_W, LV_PART_MAIN);
	lv_obj_set_style_arc_color(ring, lv_color_hex(0x1C2A24), LV_PART_MAIN);
	lv_obj_set_style_arc_width(ring, RING_W, LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(ring, lv_color_hex(ACCENT), LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(ring, true, LV_PART_INDICATOR);

	time_lbl = lv_label_create(scr);
	lv_obj_set_style_text_font(time_lbl, &w1_font_clock_96, 0);
	lv_obj_set_style_text_color(time_lbl, lv_color_white(), 0);
	lv_obj_align(time_lbl, LV_ALIGN_CENTER, -14, -14);   /* the seconds sit to its right */

	sec_lbl = lv_label_create(scr);
	lv_obj_set_style_text_font(sec_lbl, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(sec_lbl, lv_color_hex(ACCENT), 0);
	lv_obj_align_to(sec_lbl, time_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 4, -26);

	date_lbl = lv_label_create(scr);
	lv_obj_set_style_text_font(date_lbl, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(date_lbl, lv_color_hex(0x9AA7A1), 0);
	lv_obj_align(date_lbl, LV_ALIGN_CENTER, 0, 62);
}

/* local time, seconds since 1970 */
static void show(uint64_t t)
{
	static int last_min = -1;
	uint32_t secs = (uint32_t)(t % 86400);
	int s = secs % 60, m = (secs / 60) % 60, h = secs / 3600;
	char buf[16];

	lv_arc_set_value(ring, s == 0 ? 60 : s);
	snprintf(buf, sizeof(buf), "%02d", s);
	lv_label_set_text(sec_lbl, buf);
	if (m != last_min) {
		last_min = m;
		snprintf(buf, sizeof(buf), "%02d:%02d", h, m);
		lv_label_set_text(time_lbl, buf);
		lv_obj_align_to(sec_lbl, time_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 4, -26);
		struct w1_date d = w1_date_from_days((int32_t)(t / 86400));

		snprintf(buf, sizeof(buf), "%s %u %s", wday[d.wday], d.day, month[d.month - 1]);
		lv_label_set_text(date_lbl, buf);
	}
}

static atomic_t art_req, games_req, game_pick;
static uint8_t down_x, down_y;               /* the last TOUCH_DOWN, pixels / 2 */

/* touch from the ESP32 (TOUCH_EVENT): the face says what came; a long
 * press in the middle shows a little something */
static uint8_t on_touch(uint8_t type, const uint8_t *p, uint16_t len, void *user)
{
	static const char *const name[] = {"?", "down", "up", "move", "long press", "swipe up",
					   "swipe down", "swipe left", "swipe right"};

	ARG_UNUSED(type);
	ARG_UNUSED(user);
	if (len < W1_TOUCH_EVENT_LEN || p[0] > W1_SWIPE_RIGHT) {
		return W1_ACK_UNKNOWN;
	}
	if (p[0] != W1_TOUCH_MOVE) {
		printk("W1 CLOCK touch %s at %u,%u\n", name[p[0]], p[1] * 2, p[2] * 2);
	}
	/* a long press in the middle (shown by main, LVGL's thread) */
	if (p[0] == W1_TOUCH_LONG && abs(p[1] * 2 - 233) < 70 && abs(p[2] * 2 - 233) < 70) {
		atomic_set(&art_req, 1);
	}
	/* the game list: swipe up / down; a tap (UP) picks, main decides */
	if (p[0] == W1_SWIPE_UP) {
		atomic_set(&games_req, 1);
	} else if (p[0] == W1_SWIPE_DOWN) {
		atomic_set(&games_req, 2);
	} else if (p[0] == W1_TOUCH_DOWN) {
		down_x = p[1];
		down_y = p[2];
	} else if (p[0] == W1_TOUCH_UP && abs(p[1] - down_x) < 10 && abs(p[2] - down_y) < 10) {
		/* a tap: lifted where it went down (a swipe ends far away) */
		atomic_set(&game_pick, 0x10000 | p[1] << 8 | p[2]);
	}
	return W1_ACK_OK;
}

/* what the phone sends (through the ESP32: Gadgetbridge, contract §10.4).
 * The face has no notification screen yet: it says what came and
 * dismisses a notification at once, which tells the phone. */
static uint8_t on_phone(uint8_t type, const uint8_t *p, uint16_t len, void *user)
{
	ARG_UNUSED(user);
	if (type == W1_NOTIFICATION && len >= 6) {
		const char *app = (const char *)p + 6, *title = app + strlen(app) + 1;
		uint8_t act[6];

		printk("W1 CLOCK notification %u from %s: %s\n", w1_get32(p), app, title);
		memcpy(act, p, 4);
		act[4] = 1;                             /* dismiss */
		act[5] = 0;
		w1_link_send(W1_NOTIFY_ACTION, act, sizeof(act), K_NO_WAIT);
	} else if (type == W1_NOTIFY_DELETE && len >= 4) {
		printk("W1 CLOCK notification %u gone\n", w1_get32(p));
	} else if (type == W1_WEATHER && len >= 5) {
		int16_t t = (int16_t)w1_get16(p);

		printk("W1 CLOCK weather %d.%d C, %u %% humidity, %.*s\n", t / 10, abs(t % 10),
		       p[4], len - 5, (const char *)p + 5);
	} else if (type == W1_MUSIC && len >= 3) {
		printk("W1 CLOCK music %s\n", p[0] == W1_MUSIC_PLAYING ? "playing" : "paused");
	}
	return W1_ACK_OK;
}

/* local time in ms: the link's wall clock and zone, or START_UNIX + uptime */
static uint64_t local_ms(void)
{
	uint64_t t;
	int16_t tz;

	if (w1_link_time(&t, &tz)) {
		return t + (int64_t)tz * 60000;
	}
	return START_UNIX * 1000 + (uint64_t)k_uptime_get();
}

int main(void)
{
	const struct device *disp = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	uint64_t last = UINT64_MAX;
	uint32_t shown = 0;

	if (!device_is_ready(disp)) {
		printk("W1 CLOCK FAIL display not ready\n");
		return 0;
	}
	build_face();
	art_build(lv_screen_active());
	games_build(lv_screen_active());
	if (IS_ENABLED(CONFIG_W1_CLOCK_ART_AT_START)) {
		atomic_set(&art_req, 1);
	}
	w1_link_register(W1_TOUCH_EVENT, on_touch, NULL);
	w1_link_register(W1_NOTIFICATION, on_phone, NULL);
	w1_link_register(W1_NOTIFY_DELETE, on_phone, NULL);
	w1_link_register(W1_WEATHER, on_phone, NULL);
	w1_link_register(W1_MUSIC, on_phone, NULL);
	w1_link_ready();
	if (!w1_link_wait_time(K_MSEC(200))) {
		printk("no time from the ESP32: counting from the built-in start\n");
	}
	for (;;) {
		uint64_t now = local_ms() / 1000;
		static int64_t art_until;

		switch (atomic_set(&games_req, 0)) {
		case 1:
			games_open();
			lv_timer_handler();
			break;
		case 2:
			games_close();
			lv_timer_handler();
			break;
		default:
			break;
		}
		{
			atomic_val_t t = atomic_set(&game_pick, 0);

			if (t && games_shown()) {
				uint32_t id = games_at((uint16_t)(((t >> 8) & 0xFF) * 2),
						       (uint16_t)((t & 0xFF) * 2));

				if (id) {
					games_start(id);
				}
			}
		}
		if (atomic_cas(&art_req, 1, 0)) {
			art_show(true);
			art_until = k_uptime_get() + 4000;
		} else if (art_until && k_uptime_get() > art_until &&
			   !IS_ENABLED(CONFIG_W1_CLOCK_ART_AT_START)) {
			art_show(false);
			art_until = 0;
		}

		if (now != last) {
			uint32_t t0 = k_cycle_get_32();

			last = now;
			/* the profiler's window: ordinary seconds (not the
			 * first screens, not a new minute, when the whole
			 * ring empties) */
			if (shown > 1 && now % 60 != 0) {
				sys_write32(1, SYSCTL_SCRATCH);
			}
			show(now);
			lv_timer_handler();
			sys_write32(0, SYSCTL_SCRATCH);
			if (shown++ == 0) {
				display_blanking_off(disp);
				printk("first screen: %u timer ticks\n", k_cycle_get_32() - t0);
			} else {
				printk("second %u: %u timer ticks\n", shown - 1,
				       k_cycle_get_32() - t0);
			}
			if (shown == 3) {
				struct w1_date d = w1_date_from_days((int32_t)(now / 86400));

				printk("W1 CLOCK shows %04d-%02u-%02u %02u:%02u:%02u\n", d.year,
				       d.month, d.day, (unsigned)(now % 86400 / 3600),
				       (unsigned)(now % 3600 / 60), (unsigned)(now % 60));
				printk("W1 CLOCK PASS\n");
			}
			if (shown == 10) {
				printk("W1 CLOCK 10 s\n");     /* end of make zephyr_clock_prof */
			}
		}
		k_msleep(MIN(lv_timer_handler(), 1000 - (uint32_t)(local_ms() % 1000)));
	}
	return 0;
}
