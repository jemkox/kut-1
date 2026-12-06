/*
 * gen.c — scenes for `make agb2d_test`: random VRAM, palette, OAM and
 * registers of one kind, plus writes between lines (scanline effects, VRAM
 * changes), and the frames the reference model (common/agb2d) draws from
 * them. tb/agb2d_tb.sv plays the same scene into the RTL and compares.
 *
 *   gen SCENE SEED FRAMES DIR
 * Scenes 0-5 are random (stress: maps and sprites far busier than a game's);
 * 6 and 7 are built like a game's overworld and battle screens, to measure
 * the engine's time on real work.
 * writes DIR/vram.hex (24 576 words), DIR/cmds.txt and DIR/expect.hex.
 * cmds.txt: "kind line addr data" in hex, one a line:
 *   0 - off v   a register halfword, before the start
 *   1 - i v     a palette halfword        2 - i v   an OAM halfword
 *   3 L off v   a register halfword, in the HBlank before line L (every frame)
 *   4 L a v     a VRAM word (byte address a), in the HBlank before line L
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "agb2d.h"

static uint32_t rs;
static uint32_t rnd(void)
{
	rs ^= rs << 13;
	rs ^= rs >> 17;
	rs ^= rs << 5;
	return rs;
}
static unsigned rn(unsigned n) { return rnd() % n; }
static int pct(unsigned p) { return rn(100) < p; }

#define MAXW 4096
#define AGB_BG1CNT_(n) (AGB_BG0CNT + 2 * (n))
static struct { int kind, line; unsigned a; uint32_t v; } lw[MAXW];
static int nlw;
static FILE *cf;
static struct agb2d S;

static void reg(unsigned off, uint16_t v)
{
	agb2d_write_io(&S, off, v);
	fprintf(cf, "0 0 %x %x\n", off, v);
}

static void line_reg(int line, unsigned off, uint16_t v)
{
	lw[nlw].kind = 3; lw[nlw].line = line; lw[nlw].a = off; lw[nlw].v = v;
	nlw++;
	fprintf(cf, "3 %x %x %x\n", line, off, v);
}

static void line_vram(int line, unsigned a, uint32_t v)
{
	lw[nlw].kind = 4; lw[nlw].line = line; lw[nlw].a = a; lw[nlw].v = v;
	nlw++;
	fprintf(cf, "4 %x %x %x\n", line, a, v);
}

/* a byte whose nibbles are often 0 (transparent) */
static uint8_t vbyte(void)
{
	uint8_t b = (uint8_t)rnd();

	if (pct(30)) b &= 0xF0;
	if (pct(30)) b &= 0x0F;
	return b;
}

static void affine(unsigned pab, int big)
{
	double a = (rn(360)) * 3.14159265 / 180, sc = big ? 0.5 + rn(150) / 100.0 : 1.0;
	int16_t pa = (int16_t)(cos(a) * 256 / sc), pb = (int16_t)(-sin(a) * 256 / sc);
	int16_t pc = (int16_t)(sin(a) * 256 / sc), pd = (int16_t)(cos(a) * 256 / sc);

	reg(pab, (uint16_t)pa); reg(pab + 2, (uint16_t)pb);
	reg(pab + 4, (uint16_t)pc); reg(pab + 6, (uint16_t)pd);
	/* the reference point: somewhere around the map, sometimes negative */
	{
		int32_t x = (int32_t)(rn(1 << 18)) - (1 << 16), y = (int32_t)(rn(1 << 18)) - (1 << 16);

		reg(pab + 8, (uint16_t)x); reg(pab + 10, (uint16_t)((uint32_t)x >> 16) & 0x0FFF);
		reg(pab + 12, (uint16_t)y); reg(pab + 14, (uint16_t)((uint32_t)y >> 16) & 0x0FFF);
	}
}

/* a text map of 2 x 2 metatiles from a small set, tiles from a tileset of
 * nt tiles at char block cb; mostly tile 0 (transparent) if sparse */
static void tilemap(unsigned sb, int nmeta, int nt, int sparse)
{
	uint16_t meta[64][4];

	for (int m = 0; m < nmeta; m++) {
		for (int k = 0; k < 4; k++) {
			meta[m][k] = (uint16_t)(1 + rn((unsigned)nt - 1)) | (uint16_t)(rn(4) << 12);
		}
	}
	for (int ty = 0; ty < 32; ty += 2) {
		for (int tx = 0; tx < 32; tx += 2) {
			int m = (int)rn((unsigned)nmeta);
			int empty = sparse && pct(80);

			for (int k = 0; k < 4; k++) {
				unsigned a = sb * 0x800 + (unsigned)(((ty + k / 2) * 32 + tx + k % 2) * 2);
				uint16_t e = empty ? 0 : meta[m][k];

				S.vram[a] = (uint8_t)e;
				S.vram[a + 1] = (uint8_t)(e >> 8);
			}
		}
	}
}

static void sprite(int i, int x, int y, int shape, int size, int tile, int prio, int aff)
{
	S.oam[4 * i] = (uint16_t)((y & 0xFF) | aff << 8 | shape << 14);
	S.oam[4 * i + 1] = (uint16_t)((x & 0x1FF) | size << 14 | (aff ? rn(4) << 9 : 0));
	S.oam[4 * i + 2] = (uint16_t)(tile | prio << 10 | rn(16) << 12);
}

/* 6: an overworld (four layers of metatile maps, a dozen 16 x 32 people);
 * 7: a battle (two 64 x 64 Pokemon, one turning, health boxes, a text box) */
static void game_like(int scene)
{
	uint16_t dc = 0x1F40;                   /* mode 0, BG0-3, OBJ, 1D */

	/* tile 0 of each char block empty */
	for (int cbk = 0; cbk < 4; cbk++) memset(S.vram + cbk * 0x4000, 0, 32);
	reg(AGB_BG0CNT, 0 << 2 | 31 << 8 | 0);      /* text box: cb 0, sb 31 */
	reg(AGB_BG1CNT_(1), 1 << 2 | 29 << 8 | 1);
	reg(AGB_BG1CNT_(2), 1 << 2 | 28 << 8 | 2);
	reg(AGB_BG1CNT_(3), 2 << 2 | 27 << 8 | 3);
	tilemap(31, 8, 40, 1);
	tilemap(29, scene == 6 ? 48 : 16, 200, scene == 6);
	tilemap(28, scene == 6 ? 48 : 24, 200, 0);
	tilemap(27, 4, 60, 0);
	for (int n = 0; n < 4; n++) {
		reg(AGB_BG0HOFS + 4 * n, (uint16_t)rn(512));
		reg(AGB_BG0HOFS + 4 * n + 2, (uint16_t)rn(512));
	}
	for (int i = 0; i < 128; i++) S.oam[4 * i] = 0x200;   /* off */
	if (scene == 6) {
		for (int i = 0; i < 12; i++) {
			sprite(i, (int)rn(240) - 8, (int)rn(160) - 16, 2, 2, i * 8, 2, 0);
		}
		for (int i = 12; i < 20; i++) {
			sprite(i, (int)rn(240), (int)rn(160), 1, 0, 100, 3, 0);   /* shadows */
		}
	} else {
		sprite(0, 140, 16, 0, 3, 0, 1, 1);      /* the foe, affine */
		S.oam[0] |= 0x200;                      /* double size */
		sprite(1, 30, 56, 0, 3, 64, 1, 0);      /* ours */
		for (int i = 2; i < 6; i++) sprite(i, i < 4 ? 10 + 32 * (i - 2) : 120 + 32 * (i - 4),
						     i < 4 ? 20 : 90, 1, 3, 128 + 32 * (i - 2), 0, 0);
		for (int i = 6; i < 30; i++) sprite(i, (int)rn(240), (int)rn(160), 0, 0, 300 + i, 0, 0);
	}
	for (int i = 0; i < 512; i++) fprintf(cf, "2 0 %x %x\n", i, S.oam[i]);
	reg(AGB_BLDCNT, 0x0F00 | 0x40 | 0x10);
	reg(AGB_BLDALPHA, 0x0A06);
	reg(AGB_DISPCNT, dc);
}

int main(int argc, char **argv)
{
	int scene, frames;
	char fn[512];
	FILE *f;
	uint16_t dc;

	if (argc != 5) {
		fprintf(stderr, "usage: gen SCENE SEED FRAMES DIR\n");
		return 2;
	}
	scene = atoi(argv[1]);
	rs = (uint32_t)strtoul(argv[2], NULL, 0) * 2654435761u + 1;
	frames = atoi(argv[3]);
	snprintf(fn, sizeof(fn), "%s/cmds.txt", argv[4]);
	cf = fopen(fn, "w");
	if (!cf) { perror(fn); return 1; }
	agb2d_reset(&S);

	for (unsigned i = 0; i < AGB2D_VRAM; i++) S.vram[i] = vbyte();
	/* text maps: tile numbers mostly within the character block */
	for (unsigned i = 0; i < 0x10000; i += 2) {
		if (pct(70)) {
			uint16_t e = (uint16_t)(rn(512) | (rnd() & 0xFC00));

			S.vram[i] = (uint8_t)e;
			S.vram[i + 1] = (uint8_t)(e >> 8);
		}
	}
	for (int i = 0; i < 512; i++) {
		S.pal[i] = (uint16_t)(rnd() & 0x7FFF);
		fprintf(cf, "1 0 %x %x\n", i, S.pal[i]);
	}
	for (int i = 0; i < 128; i++) {
		uint16_t a0, a1, a2;
		int aff = pct(scene >= 3 ? 30 : 0);

		a0 = (uint16_t)(rn(256) | aff << 8);
		if (aff ? pct(50) : pct(10)) a0 |= 0x200;
		a0 |= (uint16_t)((pct(70) ? 0 : pct(50) ? 1 : pct(70) ? 2 : 3) << 10);
		if (pct(scene >= 4 ? 20 : 5)) a0 |= 0x1000;
		if (pct(30)) a0 |= 0x2000;
		a0 |= (uint16_t)((pct(5) ? 3 : rn(3)) << 14);
		a1 = (uint16_t)((pct(80) ? rn(240) : rn(512)) | (rnd() & 0xFE00));
		a2 = (uint16_t)rnd();
		/* no sprites: all disabled (scene 5 tests line timing, so it
		 * must never run out of time) */
		if (scene < 3 || scene == 5) a0 = 0x200;
		S.oam[4 * i] = a0; S.oam[4 * i + 1] = a1; S.oam[4 * i + 2] = a2;
	}
	/* the affine parameters (OAM attribute 3) */
	for (int g = 0; g < 32; g++) {
		double a = rn(360) * 3.14159265 / 180, sc = 0.5 + rn(200) / 100.0;

		S.oam[16 * g + 3] = (uint16_t)(int16_t)(cos(a) * 256 / sc);
		S.oam[16 * g + 7] = (uint16_t)(int16_t)(-sin(a) * 256 / sc);
		S.oam[16 * g + 11] = (uint16_t)(int16_t)(sin(a) * 256 / sc);
		S.oam[16 * g + 15] = (uint16_t)(int16_t)(cos(a) * 256 / sc);
	}
	for (int i = 0; i < 512; i++) fprintf(cf, "2 0 %x %x\n", i, S.oam[i]);

	/* registers by scene */
	dc = scene == 1 ? 1 : scene == 2 ? 2 : scene == 4 ? (uint16_t)rn(3) : 0;
	dc |= 0x0F00;
	if (scene >= 3) dc |= 0x1000;
	if (pct(50)) dc |= 0x40;
	if (scene >= 4) dc |= (uint16_t)(rn(8) << 13);
	for (int n = 0; n < 4; n++) {
		uint16_t cnt = (uint16_t)(rn(4) | rn(4) << 2 | rn(32) << 8 | rn(4) << 14);

		if (pct(30)) cnt |= 0x80;
		if (pct(50)) cnt |= 0x2000;
		if (scene >= 4 && pct(30)) cnt |= 0x40;
		reg(AGB_BG0CNT + 2 * n, cnt);
		reg(AGB_BG0HOFS + 4 * n, (uint16_t)rn(512));
		reg(AGB_BG0HOFS + 4 * n + 2, (uint16_t)rn(512));
	}
	affine(AGB_BG2PA, scene != 1 || pct(50));
	affine(AGB_BG3PA, 1);
	if (scene >= 4) {
		reg(AGB_WIN0H, (uint16_t)(rn(240) << 8 | rn(250)));
		reg(AGB_WIN0V, (uint16_t)(rn(160) << 8 | rn(170)));
		reg(AGB_WIN1H, (uint16_t)(rn(240) << 8 | rn(250)));
		reg(AGB_WIN1V, (uint16_t)(rn(160) << 8 | rn(170)));
		reg(AGB_WININ, (uint16_t)(rnd() & 0x3F3F));
		reg(AGB_WINOUT, (uint16_t)(rnd() & 0x3F3F));
		reg(AGB_MOSAIC, (uint16_t)rnd());
		reg(AGB_BLDCNT, (uint16_t)(rnd() & 0x3FFF));
		reg(AGB_BLDALPHA, (uint16_t)(rnd() & 0x1F1F));
		reg(AGB_BLDY, (uint16_t)rn(20));
	} else if (scene == 3) {
		reg(AGB_BLDCNT, (uint16_t)(0x3F00 | 0x40));
		reg(AGB_BLDALPHA, 0x0808);
	}
	reg(AGB_DISPCNT, dc);
	if (scene == 4 && pct(5)) reg(AGB_DISPCNT, dc | 0x80);

	if (scene == 6 || scene == 7) game_like(scene);

	/* scanline effects: a wave on BG1, a window that grows, a fade */
	if (scene == 5) {
		reg(AGB_DISPCNT, 0x3F00 | 0x1000 | 0x40);
		reg(AGB_WININ, 0x3F);
		reg(AGB_WINOUT, 0x2F);
		reg(AGB_BLDCNT, 0xFF);
		for (int l = 0; l < 160; l++) {
			line_reg(l, AGB_BG0HOFS + 4, (uint16_t)(int)(8 * sin(l / 8.0) + 8));
			line_reg(l, AGB_WIN0H, (uint16_t)((120 - l / 2) << 8 | (120 + l / 2)));
			line_reg(l, AGB_BLDY, (uint16_t)(l / 10));
		}
		/* VRAM written between lines: the cache must not keep it */
		for (int k = 0; k < 64; k++) {
			unsigned a = rn(AGB2D_VRAM / 4) * 4;

			line_vram((int)rn(160), a, rnd());
		}
		reg(AGB_WIN0V, 160);
	}
	fclose(cf);

	snprintf(fn, sizeof(fn), "%s/vram.hex", argv[4]);
	f = fopen(fn, "w");
	for (unsigned i = 0; i < AGB2D_VRAM; i += 4) {
		fprintf(f, "%02x%02x%02x%02x\n", S.vram[i + 3], S.vram[i + 2], S.vram[i + 1], S.vram[i]);
	}
	fclose(f);

	snprintf(fn, sizeof(fn), "%s/expect.hex", argv[4]);
	f = fopen(fn, "w");
	for (int fr = 0; fr < frames; fr++) {
		for (int l = 0; l < AGB2D_LINES; l++) {
			uint16_t out[AGB2D_W];

			for (int k = 0; k < nlw; k++) {
				if (lw[k].line != l) continue;
				if (lw[k].kind == 3) {
					agb2d_write_io(&S, lw[k].a, (uint16_t)lw[k].v);
				} else {
					for (int b = 0; b < 4; b++) S.vram[lw[k].a + b] = (uint8_t)(lw[k].v >> 8 * b);
				}
			}
			if (l == 160) agb2d_vblank(&S);
			if (l >= AGB2D_H) continue;
			agb2d_render_line(&S, l, out);
			for (int x = 0; x < AGB2D_W; x++) fprintf(f, "%04x\n", out[x]);
		}
	}
	fclose(f);
	return 0;
}
