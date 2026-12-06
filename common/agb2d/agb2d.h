/*
 * agb2d.h — the reference model of AGB2D, the watch's GBA-style 2D engine
 * (docs/watch1/AGB2D.md): the line the RTL (rtl/agb2d/agb2d.sv) must draw,
 * pixel for pixel, from the same registers, VRAM, palette and OAM. Also the
 * renderer of the Gen 3 port on the PC.
 *
 * Registers keep the GBA's layout (byte offsets 0x00-0x55: DISPCNT ...
 * BLDY). Drawn: modes 0-2 (text and affine backgrounds), sprites (normal,
 * affine, double size, semi-transparent, OBJ window, 1D / 2D mapping),
 * windows 0 / 1 / OBJ, blending, mosaic. Not drawn: the bitmap modes 3-5
 * (backdrop only) and green swap.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AGB2D_MODEL_H
#define AGB2D_MODEL_H

#include <stdint.h>

#define AGB2D_W      240
#define AGB2D_H      160
#define AGB2D_LINES  228
#define AGB2D_VRAM   0x18000            /* 96 KB: BG 64 KB, OBJ 32 KB */
#define AGB2D_IO_N   0x2C               /* halfwords: 0x00-0x57 */

/* register byte offsets */
enum {
	AGB_DISPCNT = 0x00, AGB_DISPSTAT = 0x04, AGB_VCOUNT = 0x06,
	AGB_BG0CNT = 0x08, AGB_BG0HOFS = 0x10, AGB_BG2PA = 0x20, AGB_BG2X = 0x28,
	AGB_BG2Y = 0x2C, AGB_BG3PA = 0x30, AGB_BG3X = 0x38, AGB_BG3Y = 0x3C,
	AGB_WIN0H = 0x40, AGB_WIN1H = 0x42, AGB_WIN0V = 0x44, AGB_WIN1V = 0x46,
	AGB_WININ = 0x48, AGB_WINOUT = 0x4A, AGB_MOSAIC = 0x4C,
	AGB_BLDCNT = 0x50, AGB_BLDALPHA = 0x52, AGB_BLDY = 0x54,
};

struct agb2d {
	uint16_t io[AGB2D_IO_N];
	uint8_t  vram[AGB2D_VRAM];
	uint16_t pal[512];                  /* BG 0-255, OBJ 256-511 */
	uint16_t oam[512];
	int32_t  ref_x[2], ref_y[2];        /* BG2 / BG3 internal reference points */
};

void agb2d_reset(struct agb2d *s);
/* a register write (halfword); BGnX / BGnY reload the reference point */
void agb2d_write_io(struct agb2d *s, unsigned off, uint16_t v);
/* line y (0-159) with the registers as they are, BGR555 out; then the
 * reference points step by PB / PD */
void agb2d_render_line(struct agb2d *s, int y, uint16_t out[AGB2D_W]);
/* the start of VBlank (line 160): the reference points reload */
void agb2d_vblank(struct agb2d *s);

#endif
