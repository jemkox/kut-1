/*
 * games.c — the face's game list (games.h): the assets index (contract §9.2,
 * D-8: common/w1assets) read from the NAND, the console games on a screen of
 * their own, and the one tapped started with BOOT_SELECT (§13.2): the ESP32
 * shuts HOME down, plays it on its console image and boots HOME again after.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/crc.h>
#include <zephyr/sys/printk.h>
#include <lvgl.h>
#include <watch1/nand.h>
#include <watch1/link.h>
#include "w1_assets.h"
#include "games.h"

#define ROWS    6
#define ROW_Y0  120                     /* the first row's top, panel pixels */
#define ROW_H   40

static lv_obj_t *panel, *title, *rows[ROWS];
static struct w1_asset games[ROWS];
static int n_games;

static uint32_t crc32(uint32_t crc, const void *b, uint32_t n)
{
	return crc32_ieee_update(crc, b, n);
}

void games_build(lv_obj_t *scr)
{
	panel = lv_obj_create(scr);
	lv_obj_remove_style_all(panel);
	lv_obj_set_size(panel, 466, 466);
	lv_obj_set_style_bg_color(panel, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(panel, LV_OPA_COVER, 0);
	lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);

	title = lv_label_create(panel);
	lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(title, lv_color_hex(0x36D399), 0);
	lv_label_set_text(title, "GAMES");
	lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 70);
	for (int i = 0; i < ROWS; i++) {
		rows[i] = lv_label_create(panel);
		lv_obj_set_style_text_font(rows[i], &lv_font_montserrat_20, 0);
		lv_obj_set_style_text_color(rows[i], lv_color_white(), 0);
		lv_obj_align(rows[i], LV_ALIGN_TOP_MID, 0, ROW_Y0 + i * ROW_H + 8);
	}
}

/* the index: logical page 0 of the skip-bad-block assets partition */
static int read_index(void)
{
	static uint8_t page[W1_NAND_PAGE];
	static struct w1_asset all[W1_ASSETS_MAX];
	uint32_t b = W1_PART_ASSETS / (W1_NAND_PAGE * W1_NAND_PAGES);
	int n, k = 0;

	if (!IS_ENABLED(CONFIG_W1_SPINAND)) {
		return -1;              /* a board without the NAND (the sandbox) */
	}
	while (b < W1_NAND_BLOCKS && w1_nand_is_bad(b)) {
		b++;
	}
	if (b == W1_NAND_BLOCKS || w1_nand_read(b * W1_NAND_PAGES, page, NULL) < 0) {
		return -1;
	}
	n = w1_assets_parse(page, all, W1_ASSETS_MAX, crc32);
	for (int i = 0; i < n && k < ROWS; i++) {
		if (all[i].kind == W1_ASSET_GB) {
			games[k++] = all[i];
		}
	}
	return n < 0 ? n : k;
}

int games_open(void)
{
	n_games = read_index();
	for (int i = 0; i < ROWS; i++) {
		lv_label_set_text(rows[i], i < n_games ? games[i].name : "");
	}
	if (n_games <= 0) {
		lv_label_set_text(rows[0], n_games < 0 ? "no games index" : "no games yet");
	}
	lv_obj_remove_flag(panel, LV_OBJ_FLAG_HIDDEN);
	printk("W1 CLOCK games: %d\n", n_games);
	return n_games;
}

void games_close(void)
{
	lv_obj_add_flag(panel, LV_OBJ_FLAG_HIDDEN);
}

bool games_shown(void)
{
	return !lv_obj_has_flag(panel, LV_OBJ_FLAG_HIDDEN);
}

uint32_t games_at(uint16_t x, uint16_t y)
{
	int i = ((int)y - ROW_Y0) / ROW_H;

	ARG_UNUSED(x);
	if (y < ROW_Y0 || i >= n_games) {
		return 0;
	}
	return games[i].id;
}

int games_start(uint32_t asset_id)
{
	const struct w1_asset *a = NULL;
	uint8_t p[9];

	for (int i = 0; i < n_games; i++) {
		if (games[i].id == asset_id) {
			a = &games[i];
		}
	}
	if (!a) {
		return -1;
	}
	/* {image_id, asset_id, flags}: flags 0, HOME again after the game */
	w1_put32(p, a->image_id);
	w1_put32(p + 4, a->id);
	p[8] = 0;
	printk("W1 CLOCK starting %s\n", a->name);
	return w1_link_send(W1_BOOT_SELECT, p, sizeof(p), K_MSEC(100));
}
