/*
 * font_gen.c — an LVGL 9 font (lv_font_fmt_txt, 4 bits a pixel, plain
 * bitmaps, no kerning) from a TrueType file, for a few characters at a
 * size LVGL does not ship: W1 Clock's large digits. Digits come out
 * tabular (all as wide as the widest, centred), so a clock does not shift
 * sideways as its digits change. Rendered on the PC with
 * the stb_truetype copy inside LVGL, so the watch does no font rendering
 * (no FPU on the FPGA's CPU).
 *
 *   font_gen FONT.ttf SIZE_PX CHARS NAME > NAME.c
 *
 * `make clock_font` writes zephyr/apps/w1_clock/src/w1_font_clock_96.c.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype_htcw.h"

int main(int argc, char **argv)
{
	stbtt_fontinfo f;
	unsigned char *ttf;
	long n;
	FILE *fp;
	float scale;
	int size, asc, desc, gap, nch, bitpos = 0;
	const char *chars, *name;

	if (argc != 5) {
		fprintf(stderr, "usage: font_gen FONT.ttf SIZE_PX CHARS NAME\n");
		return 2;
	}
	size = atoi(argv[2]);
	chars = argv[3];
	name = argv[4];
	nch = (int)strlen(chars);
	fp = fopen(argv[1], "rb");
	if (!fp) {
		perror(argv[1]);
		return 1;
	}
	fseek(fp, 0, SEEK_END);
	n = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	ttf = malloc((size_t)n);
	if (fread(ttf, 1, (size_t)n, fp) != (size_t)n) {
		return 1;
	}
	fclose(fp);
	if (!stbtt_InitFont(&f, ttf, stbtt_GetFontOffsetForIndex(ttf, 0))) {
		fprintf(stderr, "not a font\n");
		return 1;
	}
	scale = stbtt_ScaleForMappingEmToPixels(&f, (float)size);
	stbtt_GetFontVMetrics(&f, &asc, &desc, &gap);

	/* the characters must be one run of code points, in order */
	for (int i = 1; i < nch; i++) {
		if (chars[i] != chars[i - 1] + 1) {
			fprintf(stderr, "CHARS must be consecutive\n");
			return 1;
		}
	}

	printf("/*\n * %s: %s at %d px, characters \"%s\", 4 bits a pixel.\n"
	       " * Made by tools/font_gen.c (make clock_font); do not edit.\n"
	       " * The font is under the SIL Open Font License (OFL-Montserrat.txt).\n */\n",
	       name, strrchr(argv[1], '/') ? strrchr(argv[1], '/') + 1 : argv[1], size, chars);
	printf("#include <lvgl.h>\n\nstatic const uint8_t glyph_bitmap[] = {\n");

	struct { int idx, adv, w, h, ox, oy; } g[128];
	for (int c = 0; c < nch; c++) {
		int adv, lsb, x0, y0, x1, y1, w, h, k = 0;
		unsigned char *bm;
		unsigned char acc = 0;

		stbtt_GetCodepointHMetrics(&f, chars[c], &adv, &lsb);
		stbtt_GetCodepointBitmapBox(&f, chars[c], scale, scale, &x0, &y0, &x1, &y1);
		w = x1 - x0;
		h = y1 - y0;
		bm = calloc((size_t)(w * h) + 1, 1);
		stbtt_MakeCodepointBitmap(&f, bm, w, h, w, scale, scale, chars[c]);
		g[c].idx = bitpos / 8;
		g[c].adv = (int)lroundf((float)adv * scale * 16.0f);
		g[c].w = w;
		g[c].h = h;
		g[c].ox = x0;
		g[c].oy = -y1;              /* the box's bottom above the baseline */
		/* each glyph starts on a byte; pixels packed high nibble first */
		printf("    /* '%c' */\n   ", chars[c]);
		for (int i = 0; i < w * h; i++) {
			unsigned char v = (unsigned char)((bm[i] * 15 + 127) / 255);

			if ((i & 1) == 0) {
				acc = (unsigned char)(v << 4);
			} else {
				printf(" 0x%02x,", acc | v);
				if (++k % 16 == 0) {
					printf("\n   ");
				}
			}
		}
		if (w * h & 1) {
			printf(" 0x%02x,", acc);
		}
		bitpos += ((w * h + 1) / 2) * 8;
		printf("\n");
		free(bm);
	}
	{
		int wide = 0;

		for (int c = 0; c < nch; c++) {
			if (chars[c] >= '0' && chars[c] <= '9' && g[c].adv > wide) {
				wide = g[c].adv;
			}
		}
		for (int c = 0; c < nch; c++) {
			if (chars[c] >= '0' && chars[c] <= '9') {
				g[c].ox += (int)lroundf((float)(wide - g[c].adv) / 32.0f);
				g[c].adv = wide;
			}
		}
	}
	printf("};\n\nstatic const lv_font_fmt_txt_glyph_dsc_t glyph_dsc[] = {\n"
	       "    {.bitmap_index = 0, .adv_w = 0, .box_w = 0, .box_h = 0, .ofs_x = 0, .ofs_y = 0},\n");
	for (int c = 0; c < nch; c++) {
		printf("    {.bitmap_index = %d, .adv_w = %d, .box_w = %d, .box_h = %d, .ofs_x = %d, "
		       ".ofs_y = %d}, /* '%c' */\n", g[c].idx, g[c].adv, g[c].w, g[c].h, g[c].ox,
		       g[c].oy, chars[c]);
	}
	printf("};\n\nstatic const lv_font_fmt_txt_cmap_t cmaps[] = {\n"
	       "    {.range_start = %d, .range_length = %d, .glyph_id_start = 1, .unicode_list = NULL,\n"
	       "     .glyph_id_ofs_list = NULL, .list_length = 0, .type = LV_FONT_FMT_TXT_CMAP_FORMAT0_TINY},\n"
	       "};\n\n", chars[0], nch);
	printf("static const lv_font_fmt_txt_dsc_t font_dsc = {\n"
	       "    .glyph_bitmap = glyph_bitmap,\n    .glyph_dsc = glyph_dsc,\n    .cmaps = cmaps,\n"
	       "    .kern_dsc = NULL,\n    .kern_scale = 0,\n    .cmap_num = 1,\n    .bpp = 4,\n"
	       "    .kern_classes = 0,\n    .bitmap_format = 0,\n};\n\n");
	printf("const lv_font_t %s = {\n"
	       "    .get_glyph_dsc = lv_font_get_glyph_dsc_fmt_txt,\n"
	       "    .get_glyph_bitmap = lv_font_get_bitmap_fmt_txt,\n"
	       "    .line_height = %d,\n    .base_line = %d,\n    .subpx = LV_FONT_SUBPX_NONE,\n"
	       "    .underline_position = %d,\n    .underline_thickness = %d,\n"
	       "    .dsc = &font_dsc,\n};\n", name,
	       (int)lroundf((float)(asc - desc) * scale), (int)lroundf((float)-desc * scale),
	       (int)lroundf(-0.1f * (float)size), (int)lroundf(0.05f * (float)size) ? (int)lroundf(0.05f * (float)size) : 1);
	free(ttf);
	return 0;
}
