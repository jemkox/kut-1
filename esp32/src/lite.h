/*
 * lite.h — Lite mode: the ESP32 draws the watch face itself while the FPGA
 * is off (contract §11, OFF = Lite mode). lite.c.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef LITE_H
#define LITE_H

#include <stdbool.h>
#include <stdint.h>
#include "w1_assets.h"
#include "w1_touch.h"

#ifdef CONFIG_W1_LITE
/* starts the face's thread (LVGL runs only there); a tapped game goes to
 * play_game, from that thread */
void lite_start(void (*play_game)(uint32_t asset_id));
/* the assets index for the game list (its GB games); n < 0: none read */
void lite_games(const struct w1_asset *a, int n);
/* a touch event while the face has the display */
void lite_touch(const struct w1_touch_event *ev);
/* the ESP32 owns the display (FPGA off) or not (the FPGA's turn) */
void lite_set_active(bool active);
/* a notification for the face (toast + inbox) */
void lite_notify(const char *app, const char *title, const char *body);
void lite_notify_ex(uint32_t id, const char *app, const char *title, const char *body,
		    bool can_reply);
void lite_notify_del(uint32_t id);
void lite_call(bool active, const char *name, const char *number);
void lite_weather(int16_t temp_c10, uint8_t hum, uint16_t code, const char *txt, const char *loc);
void lite_music(uint8_t state, const char *artist, const char *track);
void lite_find_watch(bool on);
void lite_wake_button(void);
/* the crown turned: steps detents (+ forward); 0 = only woke the watch */
void lite_crown(int steps);
/* the crown pushed: held = kept down for W1_CROWN_LONG_MS */
void lite_crown_press(bool held);
void lite_phone(bool connected);
#else
static inline void lite_start(void (*play_game)(uint32_t asset_id)) { (void)play_game; }
static inline void lite_games(const struct w1_asset *a, int n) { (void)a; (void)n; }
static inline void lite_touch(const struct w1_touch_event *ev) { (void)ev; }
static inline void lite_set_active(bool active) { (void)active; }
static inline void lite_notify(const char *app, const char *title, const char *body)
{
	(void)app; (void)title; (void)body;
}
static inline void lite_notify_ex(uint32_t id, const char *app, const char *title,
				  const char *body, bool can_reply)
{
	(void)id; (void)app; (void)title; (void)body; (void)can_reply;
}
static inline void lite_notify_del(uint32_t id) { (void)id; }
static inline void lite_call(bool active, const char *name, const char *number)
{
	(void)active; (void)name; (void)number;
}
static inline void lite_weather(int16_t temp_c10, uint8_t hum, uint16_t code,
				const char *txt, const char *loc)
{
	(void)temp_c10; (void)hum; (void)code; (void)txt; (void)loc;
}
static inline void lite_music(uint8_t state, const char *artist, const char *track)
{
	(void)state; (void)artist; (void)track;
}
static inline void lite_find_watch(bool on) { (void)on; }
static inline void lite_wake_button(void) {}
static inline void lite_crown(int steps) { (void)steps; }
static inline void lite_crown_press(bool held) { (void)held; }
static inline void lite_phone(bool connected) { (void)connected; }
#endif

#endif
