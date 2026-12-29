/*
 * lite.c — Watch 1 Lite-mode OS on the 466x466 round AMOLED (lite.h).
 *
 * W1 Deck Ice-Blue HUD (phone/deck/THEME.md): five swipeable screens around
 * the central watch face, plus interactive modal overlays for calls, find-watch
 * alerts, and timer completion:
 *
 *   CENTER        Watch face: precision seconds sweep ring, 96 px clock + SS,
 *                 date, live complication pill (timer / music / weather),
 *                 BLE link + unread badge, 10 s interactive notification toast,
 *                 long-press center to toggle HUD vs Minimal Stealth face.
 *   SWIPE UP      Games launcher: framed W1 tiles with system & SAVE badges,
 *                 instant press highlight, tap to launch on the FPGA.
 *   SWIPE DOWN    Notification inbox: last 6 notifications in PSRAM, swipe or
 *                 tap </> to page, DISMISS & canned REPLY over Gadgetbridge BLE.
 *   SWIPE LEFT    Media & Weather hub: live Gadgetbridge weather + Now Playing
 *                 with PREV / PLAY-PAUSE / NEXT / VOL- / VOL+ over BLE.
 *   SWIPE RIGHT   Tools & Quick Controls: background Stopwatch & Countdown
 *                 Timer, hardware AMOLED Brightness (25-100%), Find Phone,
 *                 Auto-Dim toggle, and Face Style toggle (persisted in NVS).
 *
 * LVGL runs in this thread only; other threads post via atomic flags / queues.
 * Large UI state buffers live in Octal PSRAM (shared_multi_heap) to keep
 * internal ESP32-S3 SRAM free.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/multi_heap/shared_multi_heap.h>
#include <zephyr/shell/shell.h>
#include <lvgl.h>

#include "charger.h"
#include "hal.h"
#include "lite.h"
#include "phone.h"
#include "sleep.h"
#include "w1_assets.h"
#include "w1proto.h"
#ifdef CONFIG_W1_DEVKIT_GAME
#include "devkit_game.h"
#endif

LOG_MODULE_REGISTER(w1_lite, LOG_LEVEL_INF);

LV_FONT_DECLARE(w1_font_clock_96);

/* ---- W1 Deck Ice-Blue HUD palette (phone/deck/THEME.md) ---- */
#define VOID      0x03070F
#define PURE_BLK  0x000000
#define GLASS     0x08162B
#define GLASS_HI  0x102C52
#define ICE       0x29D3FF
#define ICE_W     0xF4F9FF
#define SLATE     0x8EAED3
#define STEEL     0x1C3A5E
#define STEEL_DIM 0x0F2138
#define EMERALD   0x36D399
#define AMBER     0xFFCF5A
#define CRIMSON   0xFF5A4F

#define ROWS       4
#define ROW_Y0     122
#define ROW_H      64
#define TILE_W     308
#define INBOX_MAX  6
#define IDLE_DIM_MS 25000

enum page_id {
	PG_FACE = 0,
	PG_GAMES,
	PG_INBOX,
	PG_MEDIA,
	PG_TOOLS,
};

enum modal_kind {
	MOD_NONE = 0,
	MOD_CALL,
	MOD_FIND,
	MOD_TIMER,
	MOD_POWER,
};

struct inbox_item {
	uint32_t id;
	char app[32];
	char title[64];
	char body[148];
	char hhmm[8];
	bool can_reply;
};

struct lite_ev {
	uint8_t kind;
	uint8_t flags;
	uint16_t code;
	int16_t temp_c10;
	uint32_t id;
	char a[32];
	char b[64];
	char c[148];
};

enum {
	EV_NOTIFY = 1,
	EV_NOTIFY_DEL,
	EV_CALL,
	EV_WEATHER,
	EV_MUSIC,
	EV_FIND,
	EV_WAKE_BTN,
	EV_SET_PAGE,
	EV_SET_BRIGHT,
	EV_CROWN,
	EV_CROWN_HOLD,
};

/* small queue in DRAM; bulk UI state in PSRAM */
K_MSGQ_DEFINE(evq, sizeof(struct lite_ev), 6, 4);
K_MSGQ_DEFINE(touches, sizeof(struct w1_touch_event), 10, 4);
/* wakes the thread early: a touch, an event, the display handed back */
static K_SEM_DEFINE(kick, 0, 1);
static K_MUTEX_DEFINE(games_lock);

static atomic_t active = ATOMIC_INIT(1), phone_up, games_new, redraw;
static void (*play_cb)(uint32_t asset_id);

static struct {
	uint32_t id;
	char name[sizeof(((struct w1_asset *)0)->name)];
} games_buf[ROWS];
static int n_games = -1;

/* PSRAM-resident UI model & widget handles */
struct lite_mem {
	struct inbox_item inbox[INBOX_MAX];
	int n_inbox;
	int inbox_idx;
	int reply_idx;

	/* live weather */
	bool has_weather;
	int16_t w_temp_c10;
	uint8_t w_hum;
	uint16_t w_code;
	char w_txt[40];
	char w_loc[64];

	/* live music */
	bool has_music;
	uint8_t m_state;        /* 0 stopped, 1 playing, 2 paused */
	char m_artist[64];
	char m_track[64];

	/* incoming call */
	char call_name[64];
	char call_num[32];

	/* stopwatch & countdown timer */
	bool tools_timer_tab;   /* false = stopwatch, true = timer */
	bool sw_run;
	int64_t sw_acc_ms;
	int64_t sw_t0;
	bool tm_run;
	int32_t tm_set_s;
	int64_t tm_rem_ms;
	int64_t tm_t0;

	/* quick state */
	bool find_phone_on;
	struct w1_ui_prefs prefs;
	enum page_id page;
	enum modal_kind modal;
	bool screen_off;
	bool dimmed;
	int64_t last_act_ms;
	int64_t toast_until;
	uint32_t toast_id;
	int pressed_tile;

	/* LVGL shared styles */
	lv_style_t st_panel;
	lv_style_t st_card;
	lv_style_t st_btn;
	lv_style_t st_btn_hi;
	lv_style_t st_btn_em;
	lv_style_t st_btn_red;
	lv_style_t st_btn_amb;

	/* Face widgets */
	lv_obj_t *scr;
	lv_obj_t *sec_arc;
	lv_obj_t *ticks[12];
	lv_obj_t *sec_dot;
	lv_obj_t *top_dot;
	lv_obj_t *link_lbl;
	lv_obj_t *unread_lbl;
	lv_obj_t *time_lbl;
	lv_obj_t *sec_lbl;
	lv_obj_t *rule;
	lv_obj_t *date_lbl;
	lv_obj_t *comp_pill;
	lv_obj_t *comp_lbl;
	lv_obj_t *toast_card;
	lv_obj_t *toast_app;
	lv_obj_t *toast_lbl;
	lv_obj_t *hint_lbl;
	lv_obj_t *nav_dots[4];

	/* Games panel */
	lv_obj_t *pg_games;
	lv_obj_t *g_count;
	lv_obj_t *g_tiles[ROWS];
	lv_obj_t *g_names[ROWS];
	lv_obj_t *g_badges[ROWS];

	/* Inbox panel */
	lv_obj_t *pg_inbox;
	lv_obj_t *in_hdr;
	lv_obj_t *in_card;
	lv_obj_t *in_app;
	lv_obj_t *in_title;
	lv_obj_t *in_body;
	lv_obj_t *in_empty;
	lv_obj_t *in_btn_prev;
	lv_obj_t *in_btn_next;
	lv_obj_t *in_btn_dis;
	lv_obj_t *in_btn_rep;
	lv_obj_t *in_rep_lbl;

	/* Media & Weather panel */
	lv_obj_t *pg_media;
	lv_obj_t *mw_temp;
	lv_obj_t *mw_cond;
	lv_obj_t *mw_loc;
	lv_obj_t *mw_track;
	lv_obj_t *mw_artist;
	lv_obj_t *mw_play_btn;
	lv_obj_t *mw_play_lbl;

	/* Tools panel */
	lv_obj_t *pg_tools;
	lv_obj_t *tl_tab_sw;
	lv_obj_t *tl_tab_tm;
	lv_obj_t *tl_val;
	lv_obj_t *tl_act1;
	lv_obj_t *tl_act1_lbl;
	lv_obj_t *tl_act2;
	lv_obj_t *tl_act2_lbl;
	lv_obj_t *tl_preset;
	lv_obj_t *tl_preset_lbl;
	lv_obj_t *tl_bright_btn;
	lv_obj_t *tl_bright_lbl;
	lv_obj_t *tl_find_btn;
	lv_obj_t *tl_find_lbl;
	lv_obj_t *tl_dim_btn;
	lv_obj_t *tl_dim_lbl;
	lv_obj_t *tl_face_btn;
	lv_obj_t *tl_face_lbl;
	lv_obj_t *tl_hold_lbl;

	/* Modal overlay (reused for Call / Find Watch / Timer Done) */
	lv_obj_t *mod_layer;
	lv_obj_t *mod_arc;
	lv_obj_t *mod_tag;
	lv_obj_t *mod_title;
	lv_obj_t *mod_sub;
	lv_obj_t *mod_btn_l;
	lv_obj_t *mod_btn_l_lbl;
	lv_obj_t *mod_btn_r;
	lv_obj_t *mod_btn_r_lbl;
};

static struct lite_mem *lm;
static const struct device *disp_dev;

static const uint8_t bright_tbl[4] = {64, 128, 192, 255};
static const char *const bright_txt[4] = {"25%", "50%", "75%", "100%"};
static const char *const canned_lbl[3] = {"OK", "OMW", "BUSY"};
static const char *const wday_s[7] = {"SUN", "MON", "TUE", "WED", "THU", "FRI", "SAT"};
static const char *const mon_s[12] = {"JAN", "FEB", "MAR", "APR", "MAY", "JUN",
				      "JUL", "AUG", "SEP", "OCT", "NOV", "DEC"};

/* ---- helpers ---- */

static bool local_now(uint64_t *t)
{
	uint64_t u = hal.unix_ms(hal.ctx);

	if (u == 0) {
		return false;
	}
	*t = u / 1000 + (int64_t)hal.tz_offset_min(hal.ctx) * 60;
	return true;
}

static void upcase(char *s)
{
	for (; *s; s++) {
		*s = (char)toupper((unsigned char)*s);
	}
}

static bool hit(int x, int y, int rx, int ry, int rw, int rh)
{
	return x >= rx && x < rx + rw && y >= ry && y < ry + rh;
}

static lv_obj_t *mk_label(lv_obj_t *parent, const lv_font_t *font, uint32_t color, int space)
{
	lv_obj_t *l = lv_label_create(parent);

	lv_obj_set_style_text_font(l, font, 0);
	lv_obj_set_style_text_color(l, lv_color_hex(color), 0);
	if (space) {
		lv_obj_set_style_text_letter_space(l, space, 0);
	}
	return l;
}

static lv_obj_t *mk_box(lv_obj_t *parent, int w, int h, lv_style_t *st)
{
	lv_obj_t *o = lv_obj_create(parent);

	lv_obj_remove_style_all(o);
	lv_obj_set_size(o, w, h);
	if (st) {
		lv_obj_add_style(o, st, 0);
	}
	lv_obj_remove_flag(o, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
	return o;
}

static lv_obj_t *mk_btn(lv_obj_t *parent, int x, int y, int w, int h, lv_style_t *st,
			const lv_font_t *font, uint32_t txt_col, const char *txt,
			lv_obj_t **out_lbl)
{
	lv_obj_t *b = mk_box(parent, w, h, st);
	lv_obj_t *l = mk_label(b, font, txt_col, 2);

	lv_obj_set_pos(b, x, y);
	lv_label_set_text(l, txt);
	lv_obj_center(l);
	if (out_lbl) {
		*out_lbl = l;
	}
	return b;
}

/* point on a circle around the panel center: 0 = 12 o'clock, clockwise */
static void on_ring(lv_obj_t *o, int r, float turn, int size)
{
	float a = turn * 2.0f * 3.14159265f;

	lv_obj_set_pos(o, 233 + (int)lroundf(r * sinf(a)) - size / 2,
		       233 - (int)lroundf(r * cosf(a)) - size / 2);
}

static void apply_brightness(void)
{
	uint8_t lvl;

	if (!disp_dev || lm->screen_off) {
		return;
	}
	lvl = lm->dimmed ? 28 : bright_tbl[lm->prefs.bright_idx & 3];
	display_set_brightness(disp_dev, lvl);
}

static void wake_screen(void)
{
	lm->last_act_ms = k_uptime_get();
	if (lm->screen_off) {
		lm->screen_off = false;
		lm->dimmed = false;
		display_blanking_off(disp_dev);
		apply_brightness();
		return;
	}
	if (lm->dimmed) {
		lm->dimmed = false;
		apply_brightness();
	}
}

static void sleep_screen(void)
{
	if (!lm->screen_off) {
		lm->screen_off = true;
		display_blanking_on(disp_dev);
	}
}

/* ---- style setup (shared styles keep LVGL heap tiny) ---- */

static void init_styles(void)
{
	lv_style_init(&lm->st_panel);
	lv_style_set_bg_color(&lm->st_panel, lv_color_hex(VOID));
	lv_style_set_bg_opa(&lm->st_panel, LV_OPA_COVER);

	lv_style_init(&lm->st_card);
	lv_style_set_bg_color(&lm->st_card, lv_color_hex(GLASS));
	lv_style_set_bg_opa(&lm->st_card, LV_OPA_COVER);
	lv_style_set_border_color(&lm->st_card, lv_color_hex(STEEL));
	lv_style_set_border_width(&lm->st_card, 1);
	lv_style_set_radius(&lm->st_card, 8);

	lv_style_init(&lm->st_btn);
	lv_style_set_bg_color(&lm->st_btn, lv_color_hex(GLASS));
	lv_style_set_bg_opa(&lm->st_btn, LV_OPA_COVER);
	lv_style_set_border_color(&lm->st_btn, lv_color_hex(STEEL));
	lv_style_set_border_width(&lm->st_btn, 1);
	lv_style_set_radius(&lm->st_btn, 8);

	lv_style_init(&lm->st_btn_hi);
	lv_style_set_bg_color(&lm->st_btn_hi, lv_color_hex(GLASS_HI));
	lv_style_set_bg_opa(&lm->st_btn_hi, LV_OPA_COVER);
	lv_style_set_border_color(&lm->st_btn_hi, lv_color_hex(ICE));
	lv_style_set_border_width(&lm->st_btn_hi, 2);
	lv_style_set_radius(&lm->st_btn_hi, 8);

	lv_style_init(&lm->st_btn_em);
	lv_style_set_bg_color(&lm->st_btn_em, lv_color_hex(0x0B2E22));
	lv_style_set_bg_opa(&lm->st_btn_em, LV_OPA_COVER);
	lv_style_set_border_color(&lm->st_btn_em, lv_color_hex(EMERALD));
	lv_style_set_border_width(&lm->st_btn_em, 2);
	lv_style_set_radius(&lm->st_btn_em, 10);

	lv_style_init(&lm->st_btn_red);
	lv_style_set_bg_color(&lm->st_btn_red, lv_color_hex(0x320F12));
	lv_style_set_bg_opa(&lm->st_btn_red, LV_OPA_COVER);
	lv_style_set_border_color(&lm->st_btn_red, lv_color_hex(CRIMSON));
	lv_style_set_border_width(&lm->st_btn_red, 2);
	lv_style_set_radius(&lm->st_btn_red, 10);

	lv_style_init(&lm->st_btn_amb);
	lv_style_set_bg_color(&lm->st_btn_amb, lv_color_hex(0x2E240A));
	lv_style_set_bg_opa(&lm->st_btn_amb, LV_OPA_COVER);
	lv_style_set_border_color(&lm->st_btn_amb, lv_color_hex(AMBER));
	lv_style_set_border_width(&lm->st_btn_amb, 2);
	lv_style_set_radius(&lm->st_btn_amb, 8);
}

/* ---- refresh helpers ---- */

static void apply_face_style(void)
{
	bool min_mode = lm->prefs.face_style != 0;

	lv_obj_set_style_bg_color(lm->scr, lv_color_hex(min_mode ? PURE_BLK : VOID), 0);
	if (min_mode) {
		lv_obj_add_flag(lm->sec_arc, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(lm->rule, LV_OBJ_FLAG_HIDDEN);
		for (int i = 0; i < 4; i++) {
			lv_obj_add_flag(lm->nav_dots[i], LV_OBJ_FLAG_HIDDEN);
		}
		lv_obj_add_flag(lm->hint_lbl, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_remove_flag(lm->sec_arc, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(lm->rule, LV_OBJ_FLAG_HIDDEN);
		for (int i = 0; i < 4; i++) {
			lv_obj_remove_flag(lm->nav_dots[i], LV_OBJ_FLAG_HIDDEN);
		}
		if (lv_obj_has_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN)) {
			lv_obj_remove_flag(lm->hint_lbl, LV_OBJ_FLAG_HIDDEN);
		}
	}
}

static void refresh_top_status(void)
{
	bool linked = atomic_get(&phone_up) != 0;

	lv_obj_set_style_bg_color(lm->top_dot, lv_color_hex(linked ? ICE : STEEL), 0);
	lv_obj_set_style_text_color(lm->link_lbl, lv_color_hex(linked ? ICE : SLATE), 0);
	lv_label_set_text(lm->link_lbl, linked ? "W1  LINKED" : "W1  STANDBY");
	lv_obj_align(lm->link_lbl, LV_ALIGN_TOP_MID, 6, 62);
	lv_obj_align_to(lm->top_dot, lm->link_lbl, LV_ALIGN_OUT_LEFT_MID, -8, 0);

	if (lm->n_inbox > 0) {
		lv_label_set_text_fmt(lm->unread_lbl, LV_SYMBOL_BELL " %d", lm->n_inbox);
		lv_obj_remove_flag(lm->unread_lbl, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(lm->unread_lbl, LV_OBJ_FLAG_HIDDEN);
	}
}

static int64_t sw_elapsed_ms(int64_t now)
{
	return lm->sw_acc_ms + (lm->sw_run ? (now - lm->sw_t0) : 0);
}

static int64_t tm_left_ms(int64_t now)
{
	int64_t rem = lm->tm_rem_ms - (lm->tm_run ? (now - lm->tm_t0) : 0);

	return rem > 0 ? rem : 0;
}

static void refresh_complication(int64_t now)
{
	char buf[48];
	uint32_t col = SLATE;
	uint32_t bcol = STEEL;

	if (lm->tm_run) {
		int s = (int)((tm_left_ms(now) + 999) / 1000);

		snprintf(buf, sizeof(buf), "TMR  %02d:%02d", s / 60, s % 60);
		col = AMBER;
		bcol = AMBER;
	} else if (lm->sw_run) {
		int s = (int)(sw_elapsed_ms(now) / 1000);

		snprintf(buf, sizeof(buf), "SW  %02d:%02d", s / 60, s % 60);
		col = EMERALD;
		bcol = EMERALD;
	} else if (lm->has_music && lm->m_state == 1 && lm->m_track[0]) {
		snprintf(buf, sizeof(buf), LV_SYMBOL_AUDIO "  %.22s", lm->m_track);
		col = ICE;
		bcol = ICE;
	} else if (lm->has_weather) {
		int tc = lm->w_temp_c10 / 10;

		if (lm->w_txt[0]) {
			snprintf(buf, sizeof(buf), "%dC  %.16s", tc, lm->w_txt);
		} else {
			snprintf(buf, sizeof(buf), "%dC  %u%%", tc, lm->w_hum);
		}
		upcase(buf);
		col = ICE_W;
		bcol = STEEL;
	} else {
		lv_obj_add_flag(lm->comp_pill, LV_OBJ_FLAG_HIDDEN);
		return;
	}
	lv_label_set_text(lm->comp_lbl, buf);
	lv_obj_set_style_text_color(lm->comp_lbl, lv_color_hex(col), 0);
	lv_obj_set_style_border_color(lm->comp_pill, lv_color_hex(bcol), 0);
	if (lv_obj_has_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN)) {
		lv_obj_remove_flag(lm->comp_pill, LV_OBJ_FLAG_HIDDEN);
	}
}

static void refresh_games(void)
{
	k_mutex_lock(&games_lock, K_FOREVER);
	for (int i = 0; i < ROWS; i++) {
		if (i < n_games) {
			char sub[32] = "FPGA CONSOLE";
			bool hi = (lm->pressed_tile == i);

#ifdef CONFIG_W1_DEVKIT_GAME
			bool is_gb = false, has_save = false;

			if (devkit_game_meta(games_buf[i].id, &is_gb, &has_save)) {
				snprintf(sub, sizeof(sub), "%s%s",
					 is_gb ? "GBC  FPGA" : "RISC-V  BAL",
					 has_save ? "  " LV_SYMBOL_SAVE : "");
			}
#endif
			lv_label_set_text(lm->g_names[i], games_buf[i].name);
			lv_label_set_text(lm->g_badges[i], sub);
			lv_obj_remove_style(lm->g_tiles[i], hi ? &lm->st_btn : &lm->st_btn_hi, 0);
			lv_obj_add_style(lm->g_tiles[i], hi ? &lm->st_btn_hi : &lm->st_btn, 0);
			lv_obj_remove_flag(lm->g_tiles[i], LV_OBJ_FLAG_HIDDEN);
		} else {
			lv_obj_add_flag(lm->g_tiles[i], LV_OBJ_FLAG_HIDDEN);
		}
	}
	if (n_games < 0) {
		lv_label_set_text(lm->g_count, "NO GAMES INDEX");
	} else if (n_games == 0) {
		lv_label_set_text(lm->g_count, "NO GAMES LOADED");
	} else {
		lv_label_set_text_fmt(lm->g_count, "%d %s  READY", n_games,
				      n_games == 1 ? "SLOT" : "SLOTS");
	}
	k_mutex_unlock(&games_lock);
}

static void refresh_inbox(void)
{
	if (lm->n_inbox <= 0) {
		lm->inbox_idx = 0;
		lv_label_set_text(lm->in_hdr, "NOTIFICATIONS");
		lv_obj_add_flag(lm->in_card, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(lm->in_btn_prev, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(lm->in_btn_next, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(lm->in_btn_dis, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(lm->in_btn_rep, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(lm->in_empty, LV_OBJ_FLAG_HIDDEN);
		return;
	}
	if (lm->inbox_idx >= lm->n_inbox) {
		lm->inbox_idx = lm->n_inbox - 1;
	}
	if (lm->inbox_idx < 0) {
		lm->inbox_idx = 0;
	}
	struct inbox_item *it = &lm->inbox[lm->inbox_idx];
	char hdr[48];

	lv_obj_add_flag(lm->in_empty, LV_OBJ_FLAG_HIDDEN);
	lv_obj_remove_flag(lm->in_card, LV_OBJ_FLAG_HIDDEN);
	lv_obj_remove_flag(lm->in_btn_dis, LV_OBJ_FLAG_HIDDEN);
	lv_label_set_text_fmt(lm->in_hdr, "INBOX  %d / %d", lm->inbox_idx + 1, lm->n_inbox);

	snprintf(hdr, sizeof(hdr), "%s%s%s", it->app, it->hhmm[0] ? "  " : "", it->hhmm);
	lv_label_set_text(lm->in_app, hdr);
	lv_label_set_text(lm->in_title, it->title[0] ? it->title : "(no title)");
	lv_label_set_text(lm->in_body, it->body);

	if (lm->n_inbox > 1) {
		lv_obj_remove_flag(lm->in_btn_prev, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(lm->in_btn_next, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(lm->in_btn_prev, LV_OBJ_FLAG_HIDDEN);
		lv_obj_add_flag(lm->in_btn_next, LV_OBJ_FLAG_HIDDEN);
	}
	if (it->can_reply) {
		lv_label_set_text_fmt(lm->in_rep_lbl, "REPLY: %s", canned_lbl[lm->reply_idx % 3]);
		lv_obj_remove_flag(lm->in_btn_rep, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(lm->in_btn_rep, LV_OBJ_FLAG_HIDDEN);
	}
}

static void refresh_media(void)
{
	if (lm->has_weather) {
		char cond[56];

		lv_label_set_text_fmt(lm->mw_temp, "%d.%dC", lm->w_temp_c10 / 10,
				      abs(lm->w_temp_c10 % 10));
		snprintf(cond, sizeof(cond), "%s  %u%%",
			 lm->w_txt[0] ? lm->w_txt : "WEATHER", lm->w_hum);
		upcase(cond);
		lv_label_set_text(lm->mw_cond, cond);
		lv_label_set_text(lm->mw_loc, lm->w_loc[0] ? lm->w_loc : "PHONE SYNC");
	} else {
		lv_label_set_text(lm->mw_temp, "--C");
		lv_label_set_text(lm->mw_cond, "NO WEATHER SYNC");
		lv_label_set_text(lm->mw_loc, "LINK GADGETBRIDGE");
	}

	if (lm->has_music && (lm->m_track[0] || lm->m_artist[0])) {
		lv_label_set_text(lm->mw_track, lm->m_track[0] ? lm->m_track : "Unknown Track");
		lv_label_set_text(lm->mw_artist, lm->m_artist[0] ? lm->m_artist : "");
	} else {
		lv_label_set_text(lm->mw_track, "NO MEDIA PLAYING");
		lv_label_set_text(lm->mw_artist, "TAP PLAY TO START");
	}
	lv_label_set_text(lm->mw_play_lbl, lm->m_state == 1 ? LV_SYMBOL_PAUSE : LV_SYMBOL_PLAY);
	lv_obj_remove_style(lm->mw_play_btn, lm->m_state == 1 ? &lm->st_btn : &lm->st_btn_hi, 0);
	lv_obj_add_style(lm->mw_play_btn, lm->m_state == 1 ? &lm->st_btn_hi : &lm->st_btn, 0);
}

static void refresh_tools(int64_t now)
{
	bool tm = lm->tools_timer_tab;

	/* tabs */
	lv_obj_remove_style(lm->tl_tab_sw, tm ? &lm->st_btn_hi : &lm->st_btn, 0);
	lv_obj_add_style(lm->tl_tab_sw, tm ? &lm->st_btn : &lm->st_btn_hi, 0);
	lv_obj_remove_style(lm->tl_tab_tm, tm ? &lm->st_btn : &lm->st_btn_hi, 0);
	lv_obj_add_style(lm->tl_tab_tm, tm ? &lm->st_btn_hi : &lm->st_btn, 0);

	if (!tm) {
		int64_t ms = sw_elapsed_ms(now);
		int sec = (int)(ms / 1000);
		int tenth = (int)((ms / 100) % 10);

		lv_label_set_text_fmt(lm->tl_val, "%02d:%02d.%d", sec / 60, sec % 60, tenth);
		lv_label_set_text(lm->tl_act1_lbl, lm->sw_run ? "STOP" : "START");
		lv_obj_remove_style(lm->tl_act1, lm->sw_run ? &lm->st_btn_em : &lm->st_btn_red, 0);
		lv_obj_add_style(lm->tl_act1, lm->sw_run ? &lm->st_btn_red : &lm->st_btn_em, 0);
		lv_label_set_text(lm->tl_act2_lbl, "RESET");
		lv_obj_add_flag(lm->tl_preset, LV_OBJ_FLAG_HIDDEN);
	} else {
		int64_t ms = tm_left_ms(now);
		int sec = (int)((ms + 999) / 1000);

		lv_label_set_text_fmt(lm->tl_val, "%02d:%02d", sec / 60, sec % 60);
		lv_label_set_text(lm->tl_act1_lbl, lm->tm_run ? "PAUSE" : "START");
		lv_obj_remove_style(lm->tl_act1, lm->tm_run ? &lm->st_btn_em : &lm->st_btn_amb, 0);
		lv_obj_add_style(lm->tl_act1, lm->tm_run ? &lm->st_btn_amb : &lm->st_btn_em, 0);
		lv_label_set_text(lm->tl_act2_lbl, "RESET");
		lv_label_set_text_fmt(lm->tl_preset_lbl, "+1M (%dM)", lm->tm_set_s / 60);
		lv_obj_remove_flag(lm->tl_preset, LV_OBJ_FLAG_HIDDEN);
	}

	/* quick toggles */
	lv_label_set_text_fmt(lm->tl_bright_lbl, "BRT %s", bright_txt[lm->prefs.bright_idx & 3]);
	lv_label_set_text(lm->tl_find_lbl, lm->find_phone_on ? "RINGING" : "FIND PH");
	lv_obj_remove_style(lm->tl_find_btn, lm->find_phone_on ? &lm->st_btn : &lm->st_btn_amb, 0);
	lv_obj_add_style(lm->tl_find_btn, lm->find_phone_on ? &lm->st_btn_amb : &lm->st_btn, 0);

	lv_label_set_text(lm->tl_dim_lbl, lm->prefs.auto_dim ? "DIM ON" : "NO DIM");
	lv_obj_remove_style(lm->tl_dim_btn, lm->prefs.auto_dim ? &lm->st_btn : &lm->st_btn_hi, 0);
	lv_obj_add_style(lm->tl_dim_btn, lm->prefs.auto_dim ? &lm->st_btn_hi : &lm->st_btn, 0);

	lv_label_set_text(lm->tl_face_lbl, lm->prefs.face_style ? "MINIMAL" : "HUD");
	{
		/* what holding the crown opens */
		static const char *const h[4] = {"TOOLS", "MUSIC", "GAMES", "INBOX"};

		lv_label_set_text_fmt(lm->tl_hold_lbl, "HOLD: %s", h[lm->prefs.crown_hold & 3]);
	}
}

static void show_modal(enum modal_kind mk)
{
	lm->modal = mk;
	if (mk == MOD_NONE) {
		lv_obj_add_flag(lm->mod_layer, LV_OBJ_FLAG_HIDDEN);
		return;
	}
	wake_screen();
	if (mk == MOD_CALL) {
		lv_obj_set_style_arc_color(lm->mod_arc, lv_color_hex(EMERALD), LV_PART_INDICATOR);
		lv_label_set_text(lm->mod_tag, "INCOMING CALL");
		lv_obj_set_style_text_color(lm->mod_tag, lv_color_hex(EMERALD), 0);
		lv_label_set_text(lm->mod_title, lm->call_name[0] ? lm->call_name : "UNKNOWN");
		lv_label_set_text(lm->mod_sub, lm->call_num);
		lv_label_set_text(lm->mod_btn_l_lbl, "ACCEPT");
		lv_label_set_text(lm->mod_btn_r_lbl, "REJECT");
		lv_obj_remove_flag(lm->mod_btn_l, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(lm->mod_btn_r, LV_OBJ_FLAG_HIDDEN);
	} else if (mk == MOD_FIND) {
		lv_obj_set_style_arc_color(lm->mod_arc, lv_color_hex(ICE), LV_PART_INDICATOR);
		lv_label_set_text(lm->mod_tag, "PHONE PING");
		lv_obj_set_style_text_color(lm->mod_tag, lv_color_hex(ICE), 0);
		lv_label_set_text(lm->mod_title, "WATCH HERE");
		lv_label_set_text(lm->mod_sub, "TAP TO SILENCE");
		lv_obj_add_flag(lm->mod_btn_l, LV_OBJ_FLAG_HIDDEN);
		lv_label_set_text(lm->mod_btn_r_lbl, "DISMISS");
		lv_obj_remove_flag(lm->mod_btn_r, LV_OBJ_FLAG_HIDDEN);
	} else if (mk == MOD_POWER) {
		lv_obj_set_style_arc_color(lm->mod_arc, lv_color_hex(AMBER), LV_PART_INDICATOR);
		lv_label_set_text(lm->mod_tag, "POWER OFF");
		lv_obj_set_style_text_color(lm->mod_tag, lv_color_hex(AMBER), 0);
		lv_label_set_text(lm->mod_title, "TURN OFF?");
		lv_label_set_text(lm->mod_sub, "ONLY THE CHARGER WAKES IT");
		lv_label_set_text(lm->mod_btn_l_lbl, "CANCEL");
		lv_label_set_text(lm->mod_btn_r_lbl, "OFF");
		lv_obj_remove_flag(lm->mod_btn_l, LV_OBJ_FLAG_HIDDEN);
		lv_obj_remove_flag(lm->mod_btn_r, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_set_style_arc_color(lm->mod_arc, lv_color_hex(AMBER), LV_PART_INDICATOR);
		lv_label_set_text(lm->mod_tag, "COUNTDOWN");
		lv_obj_set_style_text_color(lm->mod_tag, lv_color_hex(AMBER), 0);
		lv_label_set_text(lm->mod_title, "TIME UP");
		lv_label_set_text(lm->mod_sub, "TAP TO DISMISS");
		lv_obj_add_flag(lm->mod_btn_l, LV_OBJ_FLAG_HIDDEN);
		lv_label_set_text(lm->mod_btn_r_lbl, "OK");
		lv_obj_remove_flag(lm->mod_btn_r, LV_OBJ_FLAG_HIDDEN);
	}
	lv_obj_remove_flag(lm->mod_layer, LV_OBJ_FLAG_HIDDEN);
}

static void show_page(enum page_id pg)
{
	lm->page = pg;
	lm->pressed_tile = -1;
	lv_obj_add_flag(lm->pg_games, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(lm->pg_inbox, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(lm->pg_media, LV_OBJ_FLAG_HIDDEN);
	lv_obj_add_flag(lm->pg_tools, LV_OBJ_FLAG_HIDDEN);
	if (pg == PG_GAMES) {
		refresh_games();
		lv_obj_remove_flag(lm->pg_games, LV_OBJ_FLAG_HIDDEN);
	} else if (pg == PG_INBOX) {
		refresh_inbox();
		lv_obj_remove_flag(lm->pg_inbox, LV_OBJ_FLAG_HIDDEN);
	} else if (pg == PG_MEDIA) {
		refresh_media();
		lv_obj_remove_flag(lm->pg_media, LV_OBJ_FLAG_HIDDEN);
	} else if (pg == PG_TOOLS) {
		refresh_tools(k_uptime_get());
		lv_obj_remove_flag(lm->pg_tools, LV_OBJ_FLAG_HIDDEN);
	} else {
		refresh_top_status();
		refresh_complication(k_uptime_get());
	}
}

/* ---- build LVGL tree (once, at boot) ---- */

static void build_ui(void)
{
	init_styles();
	lm->scr = lv_screen_active();
	lv_obj_set_style_bg_color(lm->scr, lv_color_hex(VOID), 0);
	lv_obj_set_scrollbar_mode(lm->scr, LV_SCROLLBAR_MODE_OFF);

	/* === PANEL 0: WATCH FACE === */
	lm->sec_arc = lv_arc_create(lm->scr);
	lv_obj_set_size(lm->sec_arc, 444, 444);
	lv_obj_center(lm->sec_arc);
	lv_arc_set_rotation(lm->sec_arc, 270);
	lv_arc_set_bg_angles(lm->sec_arc, 0, 360);
	lv_arc_set_range(lm->sec_arc, 0, 60);
	lv_arc_set_value(lm->sec_arc, 0);
	lv_obj_remove_style(lm->sec_arc, NULL, LV_PART_KNOB);
	lv_obj_remove_flag(lm->sec_arc, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_style_arc_width(lm->sec_arc, 3, LV_PART_MAIN);
	lv_obj_set_style_arc_color(lm->sec_arc, lv_color_hex(STEEL_DIM), LV_PART_MAIN);
	lv_obj_set_style_arc_width(lm->sec_arc, 3, LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(lm->sec_arc, lv_color_hex(ICE), LV_PART_INDICATOR);
	lv_obj_set_style_arc_rounded(lm->sec_arc, true, LV_PART_INDICATOR);

	for (int i = 0; i < 12; i++) {
		bool q = (i % 3) == 0;
		int sz = q ? 6 : 4;
		lv_obj_t *t = mk_box(lm->scr, sz, sz, NULL);

		lv_obj_set_style_bg_color(t, lv_color_hex(q ? ICE : STEEL), 0);
		lv_obj_set_style_bg_opa(t, LV_OPA_COVER, 0);
		lv_obj_set_style_radius(t, LV_RADIUS_CIRCLE, 0);
		on_ring(t, 211, i / 12.0f, sz);
		lm->ticks[i] = t;
	}

	lm->sec_dot = mk_box(lm->scr, 8, 8, NULL);
	lv_obj_set_style_bg_color(lm->sec_dot, lv_color_hex(ICE_W), 0);
	lv_obj_set_style_bg_opa(lm->sec_dot, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(lm->sec_dot, LV_RADIUS_CIRCLE, 0);
	on_ring(lm->sec_dot, 220, 0.0f, 8);
	lv_obj_add_flag(lm->sec_dot, LV_OBJ_FLAG_HIDDEN);

	/* top link status + unread bell */
	lm->link_lbl = mk_label(lm->scr, &lv_font_montserrat_12, SLATE, 3);
	lv_label_set_text(lm->link_lbl, "W1  STANDBY");
	lv_obj_align(lm->link_lbl, LV_ALIGN_TOP_MID, 6, 62);

	lm->top_dot = mk_box(lm->scr, 6, 6, NULL);
	lv_obj_set_style_bg_color(lm->top_dot, lv_color_hex(STEEL), 0);
	lv_obj_set_style_bg_opa(lm->top_dot, LV_OPA_COVER, 0);
	lv_obj_set_style_radius(lm->top_dot, LV_RADIUS_CIRCLE, 0);
	lv_obj_align_to(lm->top_dot, lm->link_lbl, LV_ALIGN_OUT_LEFT_MID, -8, 0);

	lm->unread_lbl = mk_label(lm->scr, &lv_font_montserrat_12, ICE, 1);
	lv_label_set_text(lm->unread_lbl, "");
	lv_obj_align(lm->unread_lbl, LV_ALIGN_TOP_MID, 0, 82);
	lv_obj_add_flag(lm->unread_lbl, LV_OBJ_FLAG_HIDDEN);

	/* hero clock HH:MM + SS */
	lm->time_lbl = mk_label(lm->scr, &w1_font_clock_96, ICE_W, 0);
	lv_label_set_text(lm->time_lbl, "--:--");
	lv_obj_align(lm->time_lbl, LV_ALIGN_CENTER, -12, -32);

	lm->sec_lbl = mk_label(lm->scr, &lv_font_montserrat_20, ICE, 1);
	lv_label_set_text(lm->sec_lbl, "");
	lv_obj_align_to(lm->sec_lbl, lm->time_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -24);

	lm->rule = mk_box(lm->scr, 172, 1, NULL);
	lv_obj_set_style_bg_color(lm->rule, lv_color_hex(ICE), 0);
	lv_obj_set_style_bg_opa(lm->rule, LV_OPA_40, 0);
	lv_obj_align(lm->rule, LV_ALIGN_CENTER, 0, 26);

	lm->date_lbl = mk_label(lm->scr, &lv_font_montserrat_14, SLATE, 4);
	lv_label_set_text(lm->date_lbl, "SYNC TIME");
	lv_obj_align(lm->date_lbl, LV_ALIGN_CENTER, 0, 46);

	/* live complication pill (timer / music / weather) */
	lm->comp_pill = mk_box(lm->scr, 224, 30, &lm->st_card);
	lv_obj_set_style_radius(lm->comp_pill, 15, 0);
	lv_obj_align(lm->comp_pill, LV_ALIGN_CENTER, 0, 86);
	lm->comp_lbl = mk_label(lm->comp_pill, &lv_font_montserrat_14, ICE_W, 1);
	lv_label_set_long_mode(lm->comp_lbl, LV_LABEL_LONG_DOT);
	lv_obj_set_width(lm->comp_lbl, 204);
	lv_obj_set_style_text_align(lm->comp_lbl, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_center(lm->comp_lbl);
	lv_obj_add_flag(lm->comp_pill, LV_OBJ_FLAG_HIDDEN);

	/* 10-second notification toast card */
	lm->toast_card = mk_box(lm->scr, 310, 80, &lm->st_btn_hi);
	lv_obj_set_style_pad_all(lm->toast_card, 8, 0);
	lv_obj_align(lm->toast_card, LV_ALIGN_CENTER, 0, 114);
	lv_obj_add_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN);
	lm->toast_app = mk_label(lm->toast_card, &lv_font_montserrat_12, ICE, 2);
	lv_obj_align(lm->toast_app, LV_ALIGN_TOP_LEFT, 2, 0);
	lm->toast_lbl = mk_label(lm->toast_card, &lv_font_montserrat_14, ICE_W, 0);
	lv_obj_set_width(lm->toast_lbl, 288);
	lv_obj_set_height(lm->toast_lbl, 44);
	lv_label_set_long_mode(lm->toast_lbl, LV_LABEL_LONG_DOT);
	lv_obj_align(lm->toast_lbl, LV_ALIGN_TOP_LEFT, 2, 18);

	/* bottom hint + subtle 4-direction nav dots */
	lm->hint_lbl = mk_label(lm->scr, &lv_font_montserrat_12, STEEL, 3);
	lv_label_set_text(lm->hint_lbl, LV_SYMBOL_UP "  GAMES");
	lv_obj_align(lm->hint_lbl, LV_ALIGN_BOTTOM_MID, 0, -40);

	static const int nd_pos[4][2] = {{233, 38}, {233, 428}, {38, 233}, {428, 233}};
	for (int i = 0; i < 4; i++) {
		lm->nav_dots[i] = mk_box(lm->scr, 4, 4, NULL);
		lv_obj_set_style_bg_color(lm->nav_dots[i], lv_color_hex(STEEL), 0);
		lv_obj_set_style_bg_opa(lm->nav_dots[i], LV_OPA_COVER, 0);
		lv_obj_set_style_radius(lm->nav_dots[i], LV_RADIUS_CIRCLE, 0);
		lv_obj_set_pos(lm->nav_dots[i], nd_pos[i][0] - 2, nd_pos[i][1] - 2);
	}

	/* === PANEL 1: GAMES LAUNCHER === */
	lm->pg_games = mk_box(lm->scr, 466, 466, &lm->st_panel);
	lv_obj_add_flag(lm->pg_games, LV_OBJ_FLAG_HIDDEN);
	{
		lv_obj_t *t = mk_label(lm->pg_games, &lv_font_montserrat_14, ICE, 5);
		lv_label_set_text(t, "CONSOLES");
		lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 58);

		lm->g_count = mk_label(lm->pg_games, &lv_font_montserrat_12, SLATE, 2);
		lv_label_set_text(lm->g_count, "");
		lv_obj_align(lm->g_count, LV_ALIGN_TOP_MID, 0, 82);

		lv_obj_t *f = mk_label(lm->pg_games, &lv_font_montserrat_12, STEEL, 3);
		lv_label_set_text(f, LV_SYMBOL_DOWN "  WATCH FACE");
		lv_obj_align(f, LV_ALIGN_BOTTOM_MID, 0, -38);
	}
	for (int i = 0; i < ROWS; i++) {
		lv_obj_t *tile = mk_box(lm->pg_games, TILE_W, ROW_H - 8, &lm->st_btn);
		lv_obj_t *bar = mk_box(tile, 4, ROW_H - 8, NULL);
		lv_obj_t *ic = mk_label(tile, &lv_font_montserrat_14, ICE, 0);

		lv_obj_set_pos(tile, (466 - TILE_W) / 2, ROW_Y0 + i * ROW_H);
		lv_obj_add_flag(tile, LV_OBJ_FLAG_HIDDEN);
		lv_obj_set_style_bg_color(bar, lv_color_hex(ICE), 0);
		lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
		lv_obj_align(bar, LV_ALIGN_LEFT_MID, 0, 0);

		lm->g_names[i] = mk_label(tile, &lv_font_montserrat_20, ICE_W, 1);
		lv_obj_set_width(lm->g_names[i], 236);
		lv_label_set_long_mode(lm->g_names[i], LV_LABEL_LONG_DOT);
		lv_obj_align(lm->g_names[i], LV_ALIGN_TOP_LEFT, 16, 6);

		lm->g_badges[i] = mk_label(tile, &lv_font_montserrat_12, SLATE, 2);
		lv_obj_align(lm->g_badges[i], LV_ALIGN_BOTTOM_LEFT, 16, -6);

		lv_label_set_text(ic, LV_SYMBOL_PLAY);
		lv_obj_align(ic, LV_ALIGN_RIGHT_MID, -14, 0);
		lm->g_tiles[i] = tile;
	}

	/* === PANEL 2: NOTIFICATION INBOX === */
	lm->pg_inbox = mk_box(lm->scr, 466, 466, &lm->st_panel);
	lv_obj_add_flag(lm->pg_inbox, LV_OBJ_FLAG_HIDDEN);
	lm->in_hdr = mk_label(lm->pg_inbox, &lv_font_montserrat_14, ICE, 4);
	lv_label_set_text(lm->in_hdr, "NOTIFICATIONS");
	lv_obj_align(lm->in_hdr, LV_ALIGN_TOP_MID, 0, 58);

	lm->in_empty = mk_label(lm->pg_inbox, &lv_font_montserrat_20, SLATE, 2);
	lv_label_set_text(lm->in_empty, "ALL CLEAR");
	lv_obj_align(lm->in_empty, LV_ALIGN_CENTER, 0, -6);

	lm->in_card = mk_box(lm->pg_inbox, 336, 170, &lm->st_card);
	lv_obj_set_style_pad_all(lm->in_card, 12, 0);
	lv_obj_set_pos(lm->in_card, 65, 96);
	lm->in_app = mk_label(lm->in_card, &lv_font_montserrat_12, ICE, 2);
	lv_obj_align(lm->in_app, LV_ALIGN_TOP_LEFT, 0, 0);
	lm->in_title = mk_label(lm->in_card, &lv_font_montserrat_20, ICE_W, 0);
	lv_obj_set_width(lm->in_title, 310);
	lv_label_set_long_mode(lm->in_title, LV_LABEL_LONG_DOT);
	lv_obj_align(lm->in_title, LV_ALIGN_TOP_LEFT, 0, 20);
	lm->in_body = mk_label(lm->in_card, &lv_font_montserrat_14, SLATE, 0);
	lv_obj_set_width(lm->in_body, 310);
	lv_obj_set_height(lm->in_body, 96);
	lv_label_set_long_mode(lm->in_body, LV_LABEL_LONG_DOT);
	lv_obj_align(lm->in_body, LV_ALIGN_TOP_LEFT, 0, 50);

	lm->in_btn_prev = mk_btn(lm->pg_inbox, 56, 282, 54, 46, &lm->st_btn,
				 &lv_font_montserrat_14, ICE_W, LV_SYMBOL_LEFT, NULL);
	lm->in_btn_dis = mk_btn(lm->pg_inbox, 120, 282, 108, 46, &lm->st_btn_red,
				&lv_font_montserrat_14, ICE_W, "DISMISS", NULL);
	lm->in_btn_rep = mk_btn(lm->pg_inbox, 238, 282, 108, 46, &lm->st_btn_hi,
				&lv_font_montserrat_12, ICE_W, "REPLY: OK", &lm->in_rep_lbl);
	lm->in_btn_next = mk_btn(lm->pg_inbox, 356, 282, 54, 46, &lm->st_btn,
				 &lv_font_montserrat_14, ICE_W, LV_SYMBOL_RIGHT, NULL);
	{
		lv_obj_t *f = mk_label(lm->pg_inbox, &lv_font_montserrat_12, STEEL, 3);
		lv_label_set_text(f, LV_SYMBOL_UP "  WATCH FACE");
		lv_obj_align(f, LV_ALIGN_BOTTOM_MID, 0, -38);
	}

	/* === PANEL 3: MEDIA & WEATHER === */
	lm->pg_media = mk_box(lm->scr, 466, 466, &lm->st_panel);
	lv_obj_add_flag(lm->pg_media, LV_OBJ_FLAG_HIDDEN);
	{
		lv_obj_t *h = mk_label(lm->pg_media, &lv_font_montserrat_14, ICE, 4);
		lv_label_set_text(h, "WEATHER & MEDIA");
		lv_obj_align(h, LV_ALIGN_TOP_MID, 0, 52);

		lv_obj_t *wcard = mk_box(lm->pg_media, 326, 94, &lm->st_card);
		lv_obj_set_pos(wcard, 70, 84);
		lm->mw_temp = mk_label(wcard, &lv_font_montserrat_28, ICE_W, 0);
		lv_obj_align(lm->mw_temp, LV_ALIGN_LEFT_MID, 16, 0);
		lm->mw_cond = mk_label(wcard, &lv_font_montserrat_14, ICE, 1);
		lv_obj_set_width(lm->mw_cond, 178);
		lv_label_set_long_mode(lm->mw_cond, LV_LABEL_LONG_DOT);
		lv_obj_align(lm->mw_cond, LV_ALIGN_TOP_RIGHT, -12, 22);
		lm->mw_loc = mk_label(wcard, &lv_font_montserrat_12, SLATE, 2);
		lv_obj_set_width(lm->mw_loc, 178);
		lv_label_set_long_mode(lm->mw_loc, LV_LABEL_LONG_DOT);
		lv_obj_align(lm->mw_loc, LV_ALIGN_BOTTOM_RIGHT, -12, -20);

		lv_obj_t *mcard = mk_box(lm->pg_media, 356, 72, &lm->st_card);
		lv_obj_set_pos(mcard, 55, 192);
		lm->mw_track = mk_label(mcard, &lv_font_montserrat_20, ICE_W, 0);
		lv_obj_set_width(lm->mw_track, 328);
		lv_label_set_long_mode(lm->mw_track, LV_LABEL_LONG_DOT);
		lv_obj_set_style_text_align(lm->mw_track, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_align(lm->mw_track, LV_ALIGN_TOP_MID, 0, 12);
		lm->mw_artist = mk_label(mcard, &lv_font_montserrat_14, SLATE, 1);
		lv_obj_set_width(lm->mw_artist, 328);
		lv_label_set_long_mode(lm->mw_artist, LV_LABEL_LONG_DOT);
		lv_obj_set_style_text_align(lm->mw_artist, LV_TEXT_ALIGN_CENTER, 0);
		lv_obj_align(lm->mw_artist, LV_ALIGN_BOTTOM_MID, 0, -10);

		/* transport controls */
		mk_btn(lm->pg_media, 76, 280, 86, 52, &lm->st_btn, &lv_font_montserrat_20,
		       ICE_W, LV_SYMBOL_PREV, NULL);
		lm->mw_play_btn = mk_btn(lm->pg_media, 178, 280, 110, 52, &lm->st_btn_hi,
					 &lv_font_montserrat_20, ICE_W, LV_SYMBOL_PLAY,
					 &lm->mw_play_lbl);
		mk_btn(lm->pg_media, 304, 280, 86, 52, &lm->st_btn, &lv_font_montserrat_20,
		       ICE_W, LV_SYMBOL_NEXT, NULL);

		mk_btn(lm->pg_media, 118, 344, 108, 44, &lm->st_btn, &lv_font_montserrat_14,
		       SLATE, "VOL -", NULL);
		mk_btn(lm->pg_media, 240, 344, 108, 44, &lm->st_btn, &lv_font_montserrat_14,
		       SLATE, "VOL +", NULL);

		lv_obj_t *f = mk_label(lm->pg_media, &lv_font_montserrat_12, STEEL, 3);
		lv_label_set_text(f, LV_SYMBOL_RIGHT "  WATCH FACE");
		lv_obj_align(f, LV_ALIGN_BOTTOM_MID, 0, -34);
	}

	/* === PANEL 4: TOOLS & QUICK CONTROLS === */
	lm->pg_tools = mk_box(lm->scr, 466, 466, &lm->st_panel);
	lv_obj_add_flag(lm->pg_tools, LV_OBJ_FLAG_HIDDEN);
	{
		lm->tl_tab_sw = mk_btn(lm->pg_tools, 114, 58, 114, 36, &lm->st_btn_hi,
				       &lv_font_montserrat_12, ICE_W, "STOPWATCH", NULL);
		lm->tl_tab_tm = mk_btn(lm->pg_tools, 238, 58, 114, 36, &lm->st_btn,
				       &lv_font_montserrat_12, ICE_W, "TIMER", NULL);

		lm->tl_val = mk_label(lm->pg_tools, &lv_font_montserrat_28, ICE_W, 2);
		lv_label_set_text(lm->tl_val, "00:00.0");
		lv_obj_align(lm->tl_val, LV_ALIGN_TOP_MID, 0, 108);

		lm->tl_act1 = mk_btn(lm->pg_tools, 76, 154, 104, 46, &lm->st_btn_em,
				     &lv_font_montserrat_14, ICE_W, "START", &lm->tl_act1_lbl);
		lm->tl_act2 = mk_btn(lm->pg_tools, 190, 154, 96, 46, &lm->st_btn,
				     &lv_font_montserrat_14, SLATE, "RESET", &lm->tl_act2_lbl);
		lm->tl_preset = mk_btn(lm->pg_tools, 296, 154, 96, 46, &lm->st_btn_hi,
				       &lv_font_montserrat_12, ICE, "+1M (3M)", &lm->tl_preset_lbl);
		lv_obj_add_flag(lm->tl_preset, LV_OBJ_FLAG_HIDDEN);

		/* divider */
		lv_obj_t *div = mk_box(lm->pg_tools, 280, 1, NULL);
		lv_obj_set_style_bg_color(div, lv_color_hex(STEEL), 0);
		lv_obj_set_style_bg_opa(div, LV_OPA_COVER, 0);
		lv_obj_align(div, LV_ALIGN_TOP_MID, 0, 218);

		/* 2x2 quick control grid */
		lm->tl_bright_btn = mk_btn(lm->pg_tools, 76, 234, 150, 52, &lm->st_btn,
					   &lv_font_montserrat_14, ICE_W, "BRT 100%",
					   &lm->tl_bright_lbl);
		lm->tl_find_btn = mk_btn(lm->pg_tools, 240, 234, 150, 52, &lm->st_btn,
					 &lv_font_montserrat_14, ICE_W, "FIND PH",
					 &lm->tl_find_lbl);
		lm->tl_dim_btn = mk_btn(lm->pg_tools, 76, 298, 150, 52, &lm->st_btn_hi,
					&lv_font_montserrat_14, ICE_W, "DIM ON",
					&lm->tl_dim_lbl);
		lm->tl_face_btn = mk_btn(lm->pg_tools, 240, 298, 150, 52, &lm->st_btn,
					 &lv_font_montserrat_14, ICE_W, "HUD",
					 &lm->tl_face_lbl);
		mk_btn(lm->pg_tools, 92, 362, 134, 38, &lm->st_btn, &lv_font_montserrat_12,
		       ICE_W, "HOLD: TOOLS", &lm->tl_hold_lbl);
		mk_btn(lm->pg_tools, 240, 362, 134, 38, &lm->st_btn, &lv_font_montserrat_12,
		       SLATE, "POWER OFF", NULL);

		lv_obj_t *f = mk_label(lm->pg_tools, &lv_font_montserrat_12, STEEL, 3);
		lv_label_set_text(f, LV_SYMBOL_LEFT "  WATCH FACE");
		lv_obj_align(f, LV_ALIGN_BOTTOM_MID, 0, -38);
	}

	/* === MODAL OVERLAY (Call / Find Watch / Timer Done) === */
	lm->mod_layer = mk_box(lm->scr, 466, 466, &lm->st_panel);
	lv_obj_add_flag(lm->mod_layer, LV_OBJ_FLAG_HIDDEN);
	lm->mod_arc = lv_arc_create(lm->mod_layer);
	lv_obj_set_size(lm->mod_arc, 444, 444);
	lv_obj_center(lm->mod_arc);
	lv_arc_set_bg_angles(lm->mod_arc, 0, 360);
	lv_arc_set_range(lm->mod_arc, 0, 100);
	lv_arc_set_value(lm->mod_arc, 100);
	lv_obj_remove_style(lm->mod_arc, NULL, LV_PART_KNOB);
	lv_obj_remove_flag(lm->mod_arc, LV_OBJ_FLAG_CLICKABLE);
	lv_obj_set_style_arc_width(lm->mod_arc, 6, LV_PART_INDICATOR);
	lv_obj_set_style_arc_color(lm->mod_arc, lv_color_hex(ICE), LV_PART_INDICATOR);

	lm->mod_tag = mk_label(lm->mod_layer, &lv_font_montserrat_14, ICE, 4);
	lv_obj_align(lm->mod_tag, LV_ALIGN_TOP_MID, 0, 104);
	lm->mod_title = mk_label(lm->mod_layer, &lv_font_montserrat_28, ICE_W, 1);
	lv_obj_set_width(lm->mod_title, 340);
	lv_label_set_long_mode(lm->mod_title, LV_LABEL_LONG_DOT);
	lv_obj_set_style_text_align(lm->mod_title, LV_TEXT_ALIGN_CENTER, 0);
	lv_obj_align(lm->mod_title, LV_ALIGN_CENTER, 0, -34);
	lm->mod_sub = mk_label(lm->mod_layer, &lv_font_montserrat_14, SLATE, 2);
	lv_obj_align(lm->mod_sub, LV_ALIGN_CENTER, 0, 14);

	lm->mod_btn_l = mk_btn(lm->mod_layer, 82, 294, 142, 62, &lm->st_btn_em,
			       &lv_font_montserrat_20, ICE_W, "ACCEPT", &lm->mod_btn_l_lbl);
	lm->mod_btn_r = mk_btn(lm->mod_layer, 242, 294, 142, 62, &lm->st_btn_red,
			       &lv_font_montserrat_20, ICE_W, "REJECT", &lm->mod_btn_r_lbl);

	apply_face_style();
	refresh_top_status();
}

/* ---- inbox management ---- */

static void inbox_add(uint32_t id, const char *app, const char *title, const char *body,
		      bool can_reply)
{
	/* shift down so newest is at index 0 */
	int move = MIN(lm->n_inbox, INBOX_MAX - 1);

	if (move > 0) {
		memmove(&lm->inbox[1], &lm->inbox[0], (size_t)move * sizeof(lm->inbox[0]));
	}
	if (lm->n_inbox < INBOX_MAX) {
		lm->n_inbox++;
	}
	struct inbox_item *it = &lm->inbox[0];
	uint64_t t;

	memset(it, 0, sizeof(*it));
	it->id = id;
	it->can_reply = can_reply;
	snprintf(it->app, sizeof(it->app), "%s", app[0] ? app : "ALERT");
	upcase(it->app);
	snprintf(it->title, sizeof(it->title), "%s", title);
	snprintf(it->body, sizeof(it->body), "%s", body);
	if (local_now(&t)) {
		snprintf(it->hhmm, sizeof(it->hhmm), "%02u:%02u",
			 (unsigned)(t % 86400 / 3600), (unsigned)(t % 3600 / 60));
	}
	lm->inbox_idx = 0;
}

static void inbox_remove_at(int idx)
{
	if (idx < 0 || idx >= lm->n_inbox) {
		return;
	}
	for (int i = idx; i + 1 < lm->n_inbox; i++) {
		lm->inbox[i] = lm->inbox[i + 1];
	}
	lm->n_inbox--;
	if (lm->inbox_idx >= lm->n_inbox && lm->n_inbox > 0) {
		lm->inbox_idx = lm->n_inbox - 1;
	}
}

static void inbox_remove_id(uint32_t id)
{
	for (int i = 0; i < lm->n_inbox; i++) {
		if (lm->inbox[i].id == id) {
			inbox_remove_at(i);
			break;
		}
	}
}

/* ---- touch dispatch ---- */

static int game_row_at(int x, int y)
{
	int x0 = (466 - TILE_W) / 2;

	if (x < x0 - 12 || x >= x0 + TILE_W + 12 || y < ROW_Y0) {
		return -1;
	}
	int i = (y - ROW_Y0) / ROW_H;

	k_mutex_lock(&games_lock, K_FOREVER);
	bool ok = i >= 0 && i < n_games && (y - ROW_Y0) % ROW_H < ROW_H - 4;
	k_mutex_unlock(&games_lock);
	return ok ? i : -1;
}

static void handle_tap(int x, int y)
{
	int64_t now = k_uptime_get();

	if (lm->modal != MOD_NONE) {
		if (lm->modal == MOD_CALL) {
			if (hit(x, y, 60, 270, 173, 100)) {
				phone_notify_action(W1_CALL_ID, 2, 0);
				show_modal(MOD_NONE);
			} else if (hit(x, y, 233, 270, 173, 100)) {
				phone_notify_action(W1_CALL_ID, 3, 0);
				show_modal(MOD_NONE);
			}
		} else if (lm->modal == MOD_POWER) {
			if (hit(x, y, 233, 270, 173, 100)) {
				show_modal(MOD_NONE);
				show_page(PG_FACE);
				charger_request_power_off();
			} else if (hit(x, y, 60, 270, 173, 100)) {
				show_modal(MOD_NONE);
			}
		} else {
			show_modal(MOD_NONE);
		}
		return;
	}

	switch (lm->page) {
	case PG_FACE:
		if (!lv_obj_has_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN) &&
		    hit(x, y, 70, 300, 326, 100)) {
			lv_obj_add_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN);
			lm->toast_until = 0;
			show_page(PG_INBOX);
		} else if (!lv_obj_has_flag(lm->comp_pill, LV_OBJ_FLAG_HIDDEN) &&
			   hit(x, y, 100, 295, 266, 54)) {
			show_page((lm->tm_run || lm->sw_run) ? PG_TOOLS : PG_MEDIA);
		}
		break;

	case PG_GAMES: {
		int idx = game_row_at(x, y);

		if (idx >= 0) {
			uint32_t id = 0;

			k_mutex_lock(&games_lock, K_FOREVER);
			if (idx < n_games) {
				id = games_buf[idx].id;
			}
			k_mutex_unlock(&games_lock);
			if (id && play_cb) {
				LOG_INF("starting game 0x%x", id);
				show_page(PG_FACE);
				play_cb(id);
			}
		}
		break;
	}

	case PG_INBOX:
		if (lm->n_inbox <= 0) {
			break;
		}
		if (lm->n_inbox > 1 && hit(x, y, 42, 270, 74, 70)) {
			lm->inbox_idx = (lm->inbox_idx + lm->n_inbox - 1) % lm->n_inbox;
			refresh_inbox();
		} else if (lm->n_inbox > 1 && hit(x, y, 348, 270, 74, 70)) {
			lm->inbox_idx = (lm->inbox_idx + 1) % lm->n_inbox;
			refresh_inbox();
		} else if (hit(x, y, 114, 270, 120, 70)) {
			uint32_t id = lm->inbox[lm->inbox_idx].id;

			if (id) {
				phone_notify_action(id, 1, 0);
			}
			inbox_remove_at(lm->inbox_idx);
			refresh_inbox();
			refresh_top_status();
		} else if (lm->inbox[lm->inbox_idx].can_reply && hit(x, y, 234, 270, 120, 70)) {
			uint32_t id = lm->inbox[lm->inbox_idx].id;

			phone_notify_action(id, 4, (uint8_t)(lm->reply_idx % 3));
			lm->reply_idx = (lm->reply_idx + 1) % 3;
			inbox_remove_at(lm->inbox_idx);
			refresh_inbox();
			refresh_top_status();
		}
		break;

	case PG_MEDIA:
		if (hit(x, y, 66, 272, 104, 66)) {
			phone_music_cmd(3);     /* previous */
		} else if (hit(x, y, 172, 272, 122, 66)) {
			phone_music_cmd(1);     /* play/pause */
			lm->m_state = (lm->m_state == 1) ? 2 : 1;
			lm->has_music = true;
			refresh_media();
		} else if (hit(x, y, 296, 272, 104, 66)) {
			phone_music_cmd(2);     /* next */
		} else if (hit(x, y, 108, 338, 124, 58)) {
			phone_music_cmd(5);     /* vol down */
		} else if (hit(x, y, 234, 338, 124, 58)) {
			phone_music_cmd(4);     /* vol up */
		}
		break;

	case PG_TOOLS:
		if (hit(x, y, 108, 48, 124, 52)) {
			lm->tools_timer_tab = false;
			refresh_tools(now);
		} else if (hit(x, y, 234, 48, 124, 52)) {
			lm->tools_timer_tab = true;
			refresh_tools(now);
		} else if (hit(x, y, 68, 146, 118, 60)) {
			if (!lm->tools_timer_tab) {
				if (lm->sw_run) {
					lm->sw_acc_ms += now - lm->sw_t0;
					lm->sw_run = false;
				} else {
					lm->sw_t0 = now;
					lm->sw_run = true;
				}
			} else {
				if (lm->tm_run) {
					lm->tm_rem_ms = tm_left_ms(now);
					lm->tm_run = false;
				} else {
					if (lm->tm_rem_ms <= 0) {
						lm->tm_rem_ms = (int64_t)lm->tm_set_s * 1000;
					}
					lm->tm_t0 = now;
					lm->tm_run = true;
				}
			}
			refresh_tools(now);
		} else if (hit(x, y, 186, 146, 106, 60)) {
			if (!lm->tools_timer_tab) {
				lm->sw_run = false;
				lm->sw_acc_ms = 0;
			} else {
				lm->tm_run = false;
				lm->tm_rem_ms = (int64_t)lm->tm_set_s * 1000;
			}
			refresh_tools(now);
		} else if (lm->tools_timer_tab && hit(x, y, 292, 146, 108, 60)) {
			lm->tm_set_s += 60;
			if (lm->tm_set_s > 600) {
				lm->tm_set_s = 60;
			}
			if (!lm->tm_run) {
				lm->tm_rem_ms = (int64_t)lm->tm_set_s * 1000;
			}
			refresh_tools(now);
		} else if (hit(x, y, 68, 226, 164, 66)) {
			lm->prefs.bright_idx = (uint8_t)((lm->prefs.bright_idx + 1) & 3);
			hal_set_ui_prefs(&lm->prefs);
			apply_brightness();
			refresh_tools(now);
		} else if (hit(x, y, 234, 226, 164, 66)) {
			lm->find_phone_on = !lm->find_phone_on;
			phone_find_phone(lm->find_phone_on);
			refresh_tools(now);
		} else if (hit(x, y, 68, 292, 164, 66)) {
			lm->prefs.auto_dim = lm->prefs.auto_dim ? 0 : 1;
			hal_set_ui_prefs(&lm->prefs);
			refresh_tools(now);
		} else if (hit(x, y, 234, 292, 164, 66)) {
			lm->prefs.face_style = lm->prefs.face_style ? 0 : 1;
			hal_set_ui_prefs(&lm->prefs);
			apply_face_style();
			refresh_tools(now);
		} else if (hit(x, y, 84, 358, 148, 46)) {
			lm->prefs.crown_hold = (uint8_t)((lm->prefs.crown_hold + 1) & 3);
			hal_set_ui_prefs(&lm->prefs);
			refresh_tools(now);
		} else if (hit(x, y, 234, 358, 148, 46)) {
			show_modal(MOD_POWER);
		}
		break;
	}
}

static void on_touch(const struct w1_touch_event *ev)
{
	static int down_x, down_y;
	static bool woke_only;
	int px = ev->x * 2, py = ev->y * 2;

	if (ev->event == W1_TOUCH_DOWN) {
		if (lm->screen_off || lm->dimmed) {
			wake_screen();
			woke_only = true;
			return;
		}
		woke_only = false;
		lm->last_act_ms = k_uptime_get();
		down_x = px;
		down_y = py;
		if (lm->page == PG_GAMES && lm->modal == MOD_NONE) {
			int r = game_row_at(px, py);

			if (r != lm->pressed_tile) {
				lm->pressed_tile = r;
				refresh_games();
			}
		}
		return;
	}
	if (woke_only) {
		if (ev->event == W1_TOUCH_UP) {
			woke_only = false;
		}
		return;
	}
	lm->last_act_ms = k_uptime_get();

	if (lm->page == PG_GAMES && ev->event != W1_TOUCH_MOVE && lm->pressed_tile >= 0) {
		lm->pressed_tile = -1;
		refresh_games();
	}

	if (lm->modal != MOD_NONE) {
		if (ev->event == W1_TOUCH_UP && abs(px - down_x) < 30 && abs(py - down_y) < 30) {
			handle_tap(down_x, down_y);
		}
		return;
	}

	switch (ev->event) {
	case W1_SWIPE_UP:
		if (lm->page == PG_FACE) {
			show_page(PG_GAMES);
		} else if (lm->page == PG_INBOX) {
			show_page(PG_FACE);
		}
		break;
	case W1_SWIPE_DOWN:
		if (lm->page == PG_GAMES) {
			show_page(PG_FACE);
		} else if (lm->page == PG_FACE) {
			show_page(PG_INBOX);
		}
		break;
	case W1_SWIPE_LEFT:
		if (lm->page == PG_FACE) {
			show_page(PG_MEDIA);
		} else if (lm->page == PG_TOOLS) {
			show_page(PG_FACE);
		} else if (lm->page == PG_INBOX && lm->n_inbox > 1) {
			lm->inbox_idx = (lm->inbox_idx + 1) % lm->n_inbox;
			refresh_inbox();
		}
		break;
	case W1_SWIPE_RIGHT:
		if (lm->page == PG_FACE) {
			show_page(PG_TOOLS);
		} else if (lm->page == PG_MEDIA) {
			show_page(PG_FACE);
		} else if (lm->page == PG_INBOX && lm->n_inbox > 1) {
			lm->inbox_idx = (lm->inbox_idx + lm->n_inbox - 1) % lm->n_inbox;
			refresh_inbox();
		}
		break;
	case W1_TOUCH_LONG:
		if (lm->page == PG_FACE && abs(px - 233) < 90 && abs(py - 233) < 90) {
			lm->prefs.face_style = lm->prefs.face_style ? 0 : 1;
			hal_set_ui_prefs(&lm->prefs);
			apply_face_style();
		}
		break;
	case W1_TOUCH_UP:
		if (abs(px - down_x) < 28 && abs(py - down_y) < 28) {
			handle_tap(down_x, down_y);
		}
		break;
	default:
		break;
	}
}

static void handle_ev(const struct lite_ev *e)
{
	switch (e->kind) {
	case EV_NOTIFY: {
		char t[220];

		inbox_add(e->id, e->a, e->b, e->c, e->flags != 0);
		wake_screen();
		refresh_top_status();
		if (lm->page == PG_INBOX) {
			refresh_inbox();
		} else if (lm->modal == MOD_NONE) {
			snprintf(t, sizeof(t), "%s%s%s", e->b, e->b[0] && e->c[0] ? "\n" : "", e->c);
			lv_label_set_text(lm->toast_app, lm->inbox[0].app);
			lv_label_set_text(lm->toast_lbl, t);
			lv_obj_add_flag(lm->comp_pill, LV_OBJ_FLAG_HIDDEN);
			lv_obj_add_flag(lm->hint_lbl, LV_OBJ_FLAG_HIDDEN);
			lv_obj_remove_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN);
			lm->toast_id = e->id;
			lm->toast_until = k_uptime_get() + 10000;
		}
		break;
	}
	case EV_NOTIFY_DEL:
		inbox_remove_id(e->id);
		if (lm->toast_until && lm->toast_id == e->id) {
			lv_obj_add_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN);
			lm->toast_until = 0;
		}
		refresh_top_status();
		if (lm->page == PG_INBOX) {
			refresh_inbox();
		}
		break;
	case EV_CALL:
		if (e->flags) {
			snprintf(lm->call_name, sizeof(lm->call_name), "%s", e->b);
			snprintf(lm->call_num, sizeof(lm->call_num), "%s", e->a);
			show_modal(MOD_CALL);
		} else if (lm->modal == MOD_CALL) {
			show_modal(MOD_NONE);
		}
		break;
	case EV_WEATHER:
		lm->has_weather = true;
		lm->w_temp_c10 = e->temp_c10;
		lm->w_hum = e->flags;
		lm->w_code = e->code;
		snprintf(lm->w_txt, sizeof(lm->w_txt), "%s", e->a);
		snprintf(lm->w_loc, sizeof(lm->w_loc), "%s", e->b);
		if (lm->page == PG_MEDIA) {
			refresh_media();
		} else if (lm->page == PG_FACE) {
			refresh_complication(k_uptime_get());
		}
		break;
	case EV_MUSIC:
		lm->has_music = true;
		lm->m_state = e->flags;
		snprintf(lm->m_artist, sizeof(lm->m_artist), "%s", e->a);
		snprintf(lm->m_track, sizeof(lm->m_track), "%s", e->b);
		if (lm->page == PG_MEDIA) {
			refresh_media();
		} else if (lm->page == PG_FACE) {
			refresh_complication(k_uptime_get());
		}
		break;
	case EV_FIND:
		if (e->flags) {
			show_modal(MOD_FIND);
		} else if (lm->modal == MOD_FIND) {
			show_modal(MOD_NONE);
		}
		break;
	case EV_WAKE_BTN:
		if (lm->screen_off || lm->dimmed) {
			wake_screen();
		} else if (lm->modal != MOD_NONE) {
			show_modal(MOD_NONE);
		} else if (lm->page != PG_FACE) {
			show_page(PG_FACE);
		} else {
			sleep_screen();
		}
		break;
	case EV_CROWN: {
		/* the turning crown (src/crown.c): temp_c10 = detents, + forward.
		 * Screen off or dim: the turn only wakes it. Face: forward opens
		 * the inbox, back the games (like the swipes). Inbox: one item a
		 * detent; back past the first goes to the face. Elsewhere back
		 * returns to the face. */
		int st = e->temp_c10;
		bool was_off = lm->screen_off || lm->dimmed;

		wake_screen();
		if (was_off || st == 0 || lm->modal != MOD_NONE) {
			break;
		}
		if (lm->page == PG_FACE) {
			show_page(st > 0 ? PG_INBOX : PG_GAMES);
		} else if (lm->page == PG_INBOX && lm->n_inbox > 0) {
			int i = lm->inbox_idx + st;

			if (i < 0) {
				show_page(PG_FACE);
			} else {
				lm->inbox_idx = i >= lm->n_inbox ? lm->n_inbox - 1 : i;
				refresh_inbox();
			}
		} else if (st < 0) {
			show_page(PG_FACE);
		}
		break;
	}
	case EV_CROWN_HOLD: {
		/* holding the crown: the page chosen on the tools page, or back to
		 * the face if it is already open. A call or alarm stays up. */
		static const uint8_t to[4] = {PG_TOOLS, PG_MEDIA, PG_GAMES, PG_INBOX};
		enum page_id pg = (enum page_id)to[lm->prefs.crown_hold & 3];

		wake_screen();
		if (lm->modal == MOD_NONE) {
			show_page(lm->page == pg ? PG_FACE : pg);
		}
		break;
	}
	case EV_SET_PAGE:
		wake_screen();
		if (e->flags <= PG_TOOLS) {
			show_page((enum page_id)e->flags);
		}
		break;
	case EV_SET_BRIGHT:
		if (disp_dev) {
			wake_screen();
			display_set_brightness(disp_dev, e->flags);
		}
		break;
	default:
		break;
	}
}

/* ---- clock update ---- */

static void update_clock(int64_t now_ms)
{
	static int64_t last_min = -1, last_sec = -1;
	uint64_t t;
	char b[24];

	if (!local_now(&t)) {
		return;
	}
	if ((int64_t)(t / 60) != last_min) {
		struct w1_date d = w1_date_from_days((int32_t)(t / 86400));

		last_min = (int64_t)(t / 60);
		snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(t % 86400 / 3600),
			 (unsigned)(t % 3600 / 60));
		lv_label_set_text(lm->time_lbl, b);
		lv_obj_align_to(lm->sec_lbl, lm->time_lbl, LV_ALIGN_OUT_RIGHT_BOTTOM, 6, -24);
		snprintf(b, sizeof(b), "%s  %02u %s", wday_s[d.wday], d.day, mon_s[d.month - 1]);
		lv_label_set_text(lm->date_lbl, b);
	}
	if ((int64_t)t != last_sec) {
		int s = (int)(t % 60);

		last_sec = (int64_t)t;
		snprintf(b, sizeof(b), "%02d", s);
		lv_label_set_text(lm->sec_lbl, b);
		lv_obj_remove_flag(lm->sec_dot, LV_OBJ_FLAG_HIDDEN);
		on_ring(lm->sec_dot, 220, s / 60.0f, 8);
		if (lm->prefs.face_style == 0) {
			lv_arc_set_value(lm->sec_arc, s == 0 ? 60 : s);
		}
		if (lm->page == PG_FACE) {
			refresh_complication(now_ms);
		}
	}
}

/* ---- Lite UI thread ---- */

/* KUT-1's start-up screen (src/kut_logo.c, tools/make_kut_logo.py), 2 s over
 * the built face: Bozkurt howling in kok, the Gokturk flag's sky blue, a
 * white ring of Gokturk runes all round the edge, and the name in runes.
 * The images are alpha only (A8): each takes its colour from image_recolor */
extern const lv_image_dsc_t kut_ring, kut_wolf;

#define KOK_BLUE 0x5DB8EE

static void splash_image(lv_obj_t *parent, const lv_image_dsc_t *src, uint32_t colour,
			 int32_t dy, lv_align_t align)
{
	lv_obj_t *img = lv_image_create(parent);

	lv_image_set_src(img, src);
	lv_obj_set_style_image_recolor(img, lv_color_hex(colour), 0);
	lv_obj_set_style_image_recolor_opa(img, LV_OPA_COVER, 0);
	lv_obj_align(img, align, 0, dy);
}

static void show_splash(const struct device *disp)
{
	lv_obj_t *s = lv_obj_create(lv_layer_top());
	int64_t until = k_uptime_get() + 2000;

	lv_obj_remove_style_all(s);
	lv_obj_set_size(s, LV_PCT(100), LV_PCT(100));
	lv_obj_set_style_bg_color(s, lv_color_hex(VOID), 0);
	lv_obj_set_style_bg_opa(s, LV_OPA_COVER, 0);
	splash_image(s, &kut_ring, 0xFFFFFF, 0, LV_ALIGN_CENTER);
	splash_image(s, &kut_wolf, KOK_BLUE, -22, LV_ALIGN_CENTER);
	lv_timer_handler();
	display_blanking_off(disp);
	while (k_uptime_get() < until) {
		lv_timer_handler();
		k_msleep(20);
	}
	lv_obj_delete(s);
}

static void lite_thread(void *a, void *b, void *c)
{
	bool shown = false;
	atomic_val_t linked = -1;
	int64_t last_tool_tick = 0;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	disp_dev = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
	if (!device_is_ready(disp_dev)) {
		LOG_ERR("no display");
		return;
	}
	lm = shared_multi_heap_alloc(SMH_REG_ATTR_EXTERNAL, sizeof(*lm));
	if (!lm) {
		LOG_ERR("no PSRAM for Lite UI state");
		return;
	}
	memset(lm, 0, sizeof(*lm));
	hal_get_ui_prefs(&lm->prefs);
	lm->tm_set_s = 180;                     /* 3 min default countdown */
	lm->tm_rem_ms = 180000;
	lm->pressed_tile = -1;
	lm->last_act_ms = k_uptime_get();
	build_ui();
	show_splash(disp_dev);

	for (;;) {
		struct lite_ev e;
		struct w1_touch_event ev;
		int64_t now;

		if (!atomic_get(&active)) {
			k_msgq_purge(&touches);
			k_msleep(200);          /* FPGA / game owns the display */
			continue;
		}
		if (atomic_cas(&redraw, 1, 0)) {
			lm->screen_off = false;
			lm->dimmed = false;
			lm->last_act_ms = k_uptime_get();
			apply_brightness();
			lv_obj_invalidate(lv_screen_active());
		}
		while (k_msgq_get(&touches, &ev, K_NO_WAIT) == 0) {
			on_touch(&ev);
		}
		while (k_msgq_get(&evq, &e, K_NO_WAIT) == 0) {
			handle_ev(&e);
		}
		if (atomic_cas(&games_new, 1, 0) && lm->page == PG_GAMES) {
			refresh_games();
		}
		now = k_uptime_get();

		/* expire notification toast */
		if (lm->toast_until && now > lm->toast_until) {
			lv_obj_add_flag(lm->toast_card, LV_OBJ_FLAG_HIDDEN);
			lm->toast_until = 0;
			if (lm->prefs.face_style == 0) {
				lv_obj_remove_flag(lm->hint_lbl, LV_OBJ_FLAG_HIDDEN);
			}
			refresh_complication(now);
		}

		/* background timer expiration */
		if (lm->tm_run && tm_left_ms(now) == 0) {
			lm->tm_run = false;
			lm->tm_rem_ms = 0;
			show_modal(MOD_TIMER);
			if (lm->page == PG_TOOLS) {
				refresh_tools(now);
			}
		}

		/* live 10 Hz update when Stopwatch/Timer page is open & running */
		if (lm->page == PG_TOOLS && (lm->sw_run || lm->tm_run) &&
		    now - last_tool_tick >= 100) {
			last_tool_tick = now;
			refresh_tools(now);
		}

		if (atomic_get(&phone_up) != linked) {
			linked = atomic_get(&phone_up);
			refresh_top_status();
		}

		/* idle auto-dim on Watch Face (never dims during modal alerts) */
		if (lm->prefs.auto_dim && !lm->screen_off && !lm->dimmed &&
		    lm->page == PG_FACE && lm->modal == MOD_NONE &&
		    !lm->toast_until && now - lm->last_act_ms >= IDLE_DIM_MS) {
			lm->dimmed = true;
			apply_brightness();
		}

		/* an unanswered power-off question goes away by itself */
		if (lm->modal == MOD_POWER && now - lm->last_act_ms >= 15000) {
			show_modal(MOD_NONE);
		}

		/* then off, on every page: the A10 case has no button to do it, and
		 * the watch only sleeps with the screen off. "NO DIM" keeps it on */
		if (CONFIG_W1_SCREEN_OFF_S > 0 && lm->prefs.auto_dim && !lm->screen_off &&
		    lm->modal == MOD_NONE && !lm->toast_until &&
		    now - lm->last_act_ms >= CONFIG_W1_SCREEN_OFF_S * 1000) {
			sleep_screen();
		}

		if (!lm->screen_off) {
			update_clock(now);
			lv_timer_handler();
			if (!shown) {
				apply_brightness();
				display_blanking_off(disp_dev);
				shown = true;
				LOG_INF("Watch 1 HUD up (5 panels, brightness %s)",
					bright_txt[lm->prefs.bright_idx & 3]);
			}
		}
		/* with the screen off, wait for a touch or an event (src/sleep.c) */
		w1_sleep_hold(W1_AWAKE_SCREEN, !lm->screen_off);
		k_sem_take(&kick, K_MSEC(k_msgq_num_used_get(&touches) ? 0 : lm->screen_off ? 1000 : 40));
	}
}

K_THREAD_STACK_DEFINE(lite_stack, 6144);
static struct k_thread lite_tid;

/* ---- public API ---- */

static void post_ev(const struct lite_ev *e)
{
	if (k_msgq_put(&evq, e, K_NO_WAIT) != 0) {
		struct lite_ev drop;

		k_msgq_get(&evq, &drop, K_NO_WAIT);
		k_msgq_put(&evq, e, K_NO_WAIT);
	}
	k_sem_give(&kick);
}

void lite_start(void (*play_game)(uint32_t asset_id))
{
	play_cb = play_game;
	k_thread_create(&lite_tid, lite_stack, K_THREAD_STACK_SIZEOF(lite_stack), lite_thread,
			NULL, NULL, NULL, 7, 0, K_NO_WAIT);
	k_thread_name_set(&lite_tid, "lite");
}

void lite_set_active(bool on)
{
	if (on && !atomic_get(&active)) {
		atomic_set(&redraw, 1);
	}
	atomic_set(&active, on);
	k_sem_give(&kick);
}

void lite_notify_ex(uint32_t id, const char *app, const char *title, const char *body,
		    bool can_reply)
{
	struct lite_ev e = {.kind = EV_NOTIFY, .flags = can_reply ? 1 : 0, .id = id};

	snprintf(e.a, sizeof(e.a), "%s", app ? app : "");
	snprintf(e.b, sizeof(e.b), "%s", title ? title : "");
	snprintf(e.c, sizeof(e.c), "%s", body ? body : "");
	post_ev(&e);
}

void lite_notify(const char *app, const char *title, const char *body)
{
	lite_notify_ex(0, app, title, body, false);
}

void lite_notify_del(uint32_t id)
{
	struct lite_ev e = {.kind = EV_NOTIFY_DEL, .id = id};

	post_ev(&e);
}

void lite_call(bool on, const char *name, const char *number)
{
	struct lite_ev e = {.kind = EV_CALL, .flags = on ? 1 : 0};

	snprintf(e.a, sizeof(e.a), "%s", number ? number : "");
	snprintf(e.b, sizeof(e.b), "%s", name ? name : "");
	post_ev(&e);
}

void lite_weather(int16_t temp_c10, uint8_t hum, uint16_t code, const char *txt, const char *loc)
{
	struct lite_ev e = {.kind = EV_WEATHER, .flags = hum, .code = code, .temp_c10 = temp_c10};

	snprintf(e.a, sizeof(e.a), "%s", txt ? txt : "");
	snprintf(e.b, sizeof(e.b), "%s", loc ? loc : "");
	post_ev(&e);
}

void lite_music(uint8_t state, const char *artist, const char *track)
{
	struct lite_ev e = {.kind = EV_MUSIC, .flags = state};

	snprintf(e.a, sizeof(e.a), "%s", artist ? artist : "");
	snprintf(e.b, sizeof(e.b), "%s", track ? track : "");
	post_ev(&e);
}

void lite_find_watch(bool on)
{
	struct lite_ev e = {.kind = EV_FIND, .flags = on ? 1 : 0};

	post_ev(&e);
}

void lite_crown(int steps)
{
	struct lite_ev e = {.kind = EV_CROWN};

	e.temp_c10 = (int16_t)(steps > 100 ? 100 : steps < -100 ? -100 : steps);
	post_ev(&e);
}

void lite_crown_press(bool held)
{
	/* a short push does what the side button does: back to the face, close
	 * what is open, screen off on the face */
	struct lite_ev e = {.kind = held ? EV_CROWN_HOLD : EV_WAKE_BTN};

	post_ev(&e);
}

void lite_wake_button(void)
{
	struct lite_ev e = {.kind = EV_WAKE_BTN};

	post_ev(&e);
}

void lite_phone(bool connected)
{
	atomic_set(&phone_up, connected);
}

void lite_games(const struct w1_asset *a, int n)
{
	k_mutex_lock(&games_lock, K_FOREVER);
	n_games = n < 0 ? -1 : 0;
	for (int i = 0; i < n && n_games < ROWS; i++) {
		if (a[i].kind == W1_ASSET_GB) {
			games_buf[n_games].id = a[i].id;
			snprintf(games_buf[n_games].name, sizeof(games_buf[0].name), "%s", a[i].name);
			n_games++;
		}
	}
	k_mutex_unlock(&games_lock);
	atomic_set(&games_new, 1);
}

void lite_touch(const struct w1_touch_event *ev)
{
	k_msgq_put(&touches, ev, K_NO_WAIT);
	k_sem_give(&kick);
}

/* ---- shell: "ui ..." for live testing and control over USB ---- */

static int cmd_ui_page(const struct shell *sh, size_t argc, char **argv)
{
	int p = atoi(argv[1]);
	struct lite_ev e = {.kind = EV_SET_PAGE, .flags = (uint8_t)CLAMP(p, 0, PG_TOOLS)};

	ARG_UNUSED(argc);
	post_ev(&e);
	shell_print(sh, "page -> %d", e.flags);
	return 0;
}

static int cmd_ui_bright(const struct shell *sh, size_t argc, char **argv)
{
	int v = CLAMP(atoi(argv[1]), 10, 255);
	struct lite_ev e = {.kind = EV_SET_BRIGHT, .flags = (uint8_t)v};

	ARG_UNUSED(argc);
	post_ev(&e);
	shell_print(sh, "brightness -> %d", v);
	return 0;
}

static int cmd_ui_notify(const struct shell *sh, size_t argc, char **argv)
{
	lite_notify_ex(1001, argv[1], argv[2], argc > 3 ? argv[3] : "", true);
	shell_print(sh, "notification posted");
	return 0;
}

static int cmd_ui_weather(const struct shell *sh, size_t argc, char **argv)
{
	int16_t c10 = (int16_t)(atoi(argv[1]) * 10);
	uint8_t hum = argc > 2 ? (uint8_t)CLAMP(atoi(argv[2]), 0, 100) : 50;

	lite_weather(c10, hum, 800, argc > 3 ? argv[3] : "Clear", argc > 4 ? argv[4] : "Turin");
	shell_print(sh, "weather posted");
	return 0;
}

static int cmd_ui_music(const struct shell *sh, size_t argc, char **argv)
{
	lite_music(1, argv[1], argc > 2 ? argv[2] : "");
	shell_print(sh, "music posted");
	return 0;
}

static int cmd_ui_call(const struct shell *sh, size_t argc, char **argv)
{
	bool on = strcmp(argv[1], "off") != 0;

	lite_call(on, on ? argv[1] : "", argc > 2 ? argv[2] : "");
	shell_print(sh, "call %s", on ? "shown" : "cleared");
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(ui_cmds,
	SHELL_CMD_ARG(page, NULL, "page <0..4>: 0=face 1=games 2=inbox 3=media 4=tools", cmd_ui_page, 2, 0),
	SHELL_CMD_ARG(bright, NULL, "bright <10..255>: set AMOLED brightness", cmd_ui_bright, 2, 0),
	SHELL_CMD_ARG(notify, NULL, "notify <app> <title> [body]", cmd_ui_notify, 3, 1),
	SHELL_CMD_ARG(weather, NULL, "weather <tempC> [hum] [cond] [city]", cmd_ui_weather, 2, 3),
	SHELL_CMD_ARG(music, NULL, "music <artist> [track]", cmd_ui_music, 2, 1),
	SHELL_CMD_ARG(call, NULL, "call <name|off> [number]", cmd_ui_call, 2, 1),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(ui, &ui_cmds, "Watch 1 HUD control & live test", NULL);
