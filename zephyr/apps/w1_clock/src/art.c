/*
 * art.c — 32 x 24 pixel art (art.h), drawn for this project, scaled 7
 * times into an RGB565 image.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "art.h"

#define W 32
#define H 24
#define S 7

/* the palette: see colour() */
static const char *const art[H] = {
	"................................",
	"...........wwwwwwwwww...........",
	"........wwwwwwwwwwwwwwww........",
	"......wwwwwwwwwwwwwwwwwwww......",
	".....wwwwwwwwwwwwwwwwwwwwww.....",
	"....wwwwwwwwwwwwwwwwwwwwwwww....",
	"...wwwwwwkkkwwwwwwwwkkkwwwwww...",
	"...wwwwwkwwkkwwwwwwkwwkkwwwww...",
	"..wwwwwwkwkkkwwwwwwkwkkkwwwwww..",
	"..wwwwwwkkkkkwwwwwwkkkkkwwwwww..",
	"..wwwwwwwkkkwwwwwwwwkkkwwwwwww..",
	"..wwwwwwwwwwwwwkkwwwwwwwwwwwww..",
	"..wwwpppwwwwwwkkkkwwwwwwpppwww..",
	"..wwwwwwwwwwwwwkkwwwwwwwwwwwww..",
	"..wwwwgwgwgwwwwrrwwwwgwgwgwwww..",
	"...wwwwwwwwwwwwwwwwwwwwwwwwww...",
	"...wwwwwwwwwwwwwwwwwwwwwwwwww...",
	"....wwwwwwwwwwwwwwwwwwwwwwww....",
	"....lwwwwwwwwwwwwwwwwwwwwwwl....",
	"...llwwwwwwwwwwwwwwwwwwwwwwll...",
	"..lllwwwwwwwwwwwwwwwwwwwwwwlll..",
	"..llllwwwwwwwwwwwwwwwwwwwwllll..",
	"....llllllllllllllllllllllll....",
	"................................",
};

static uint16_t px[W * S * H * S];
static lv_image_dsc_t img = {
	.header = {
		.magic = LV_IMAGE_HEADER_MAGIC,
		.cf = LV_COLOR_FORMAT_RGB565,
		.w = W * S,
		.h = H * S,
		.stride = W * S * 2,
	},
	.data_size = sizeof(px),
	.data = (const uint8_t *)px,
};
static lv_obj_t *layer;

static uint32_t colour(char c)
{
	switch (c) {
	case 'w': return 0xF4F7FA;
	case 'l': return 0xC9D4DC;
	case 'g': return 0x9AA7B0;
	case 'k': return 0x101418;
	case 'p': return 0xF6B9C8;
	case 'r': return 0xE58FA5;
	default:  return 0x000000;
	}
}

void art_build(lv_obj_t *scr)
{
	lv_obj_t *im, *lbl;

	for (int y = 0; y < H * S; y++) {
		for (int x = 0; x < W * S; x++) {
			px[y * W * S + x] = lv_color_to_u16(lv_color_hex(colour(art[y / S][x / S])));
		}
	}
	layer = lv_obj_create(scr);
	lv_obj_remove_style_all(layer);
	lv_obj_set_size(layer, LV_PCT(100), LV_PCT(100));
	lv_obj_set_style_bg_color(layer, lv_color_black(), 0);
	lv_obj_set_style_bg_opa(layer, LV_OPA_COVER, 0);
	im = lv_image_create(layer);
	lv_image_set_src(im, &img);
	lv_obj_align(im, LV_ALIGN_CENTER, 0, -24);
	lbl = lv_label_create(layer);
	lv_label_set_text(lbl, "5EA1 5EA1");
	lv_obj_set_style_text_font(lbl, &lv_font_montserrat_20, 0);
	lv_obj_set_style_text_color(lbl, lv_color_hex(0x36D399), 0);
	lv_obj_align(lbl, LV_ALIGN_CENTER, 0, 100);
	lv_obj_add_flag(layer, LV_OBJ_FLAG_HIDDEN);
}

void art_show(bool on)
{
	if (on) {
		lv_obj_remove_flag(layer, LV_OBJ_FLAG_HIDDEN);
	} else {
		lv_obj_add_flag(layer, LV_OBJ_FLAG_HIDDEN);
	}
}
