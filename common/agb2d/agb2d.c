/*
 * agb2d.c — the AGB2D reference model (agb2d.h). Written in the passes the
 * RTL makes: sprites into the OBJ line, each background into its own line,
 * then the compositor (windows, priorities, blending) pixel by pixel.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "agb2d.h"

#define IO(s, off) ((s)->io[(off) >> 1])

/* a line entry: bit 8 opaque, bits 7-0 the palette index */
#define OPQ 0x100

/* the OBJ line: bit 12 OBJ window, 11 semi-transparent, 10-9 priority
 * (4 = empty is kept as "no opaque pixel"), 8 opaque, 7-0 index */
struct obj_px {
	uint8_t idx, prio, opaque, semi, win;
};

static int32_t ref28(uint16_t lo, uint16_t hi)
{
	uint32_t v = ((uint32_t)hi << 16 | lo) & 0x0FFFFFFF;

	return (int32_t)(v << 4) >> 4;
}

void agb2d_reset(struct agb2d *s)
{
	memset(s, 0, sizeof(*s));
}

void agb2d_write_io(struct agb2d *s, unsigned off, uint16_t v)
{
	off &= ~1u;
	if (off >= AGB2D_IO_N * 2 || off == AGB_VCOUNT) {
		return;
	}
	s->io[off >> 1] = v;
	for (int b = 0; b < 2; b++) {
		unsigned x = b ? AGB_BG3X : AGB_BG2X, y = b ? AGB_BG3Y : AGB_BG2Y;

		if (off == x || off == x + 2) {
			s->ref_x[b] = ref28(IO(s, x), IO(s, x + 2));
		}
		if (off == y || off == y + 2) {
			s->ref_y[b] = ref28(IO(s, y), IO(s, y + 2));
		}
	}
}

void agb2d_vblank(struct agb2d *s)
{
	for (int b = 0; b < 2; b++) {
		unsigned x = b ? AGB_BG3X : AGB_BG2X, y = b ? AGB_BG3Y : AGB_BG2Y;

		s->ref_x[b] = ref28(IO(s, x), IO(s, x + 2));
		s->ref_y[b] = ref28(IO(s, y), IO(s, y + 2));
	}
}

/* ---- backgrounds ---- */

static void bg_text(const struct agb2d *s, int n, int y, uint16_t *line)
{
	uint16_t cnt = IO(s, AGB_BG0CNT + 2 * n), mos = IO(s, AGB_MOSAIC);
	unsigned hofs = IO(s, AGB_BG0HOFS + 4 * n) & 0x1FF, vofs = IO(s, AGB_BG0HOFS + 4 * n + 2) & 0x1FF;
	unsigned cb = ((cnt >> 2) & 3) * 0x4000, sb = ((cnt >> 8) & 31) * 0x800;
	unsigned wpx = cnt & 0x4000 ? 512 : 256, hpx = cnt & 0x8000 ? 512 : 256;
	int c256 = (cnt >> 7) & 1;
	int ym = (cnt & 0x40) ? y - y % (((mos >> 4) & 15) + 1) : y;
	unsigned ty = ((unsigned)ym + vofs) & (hpx - 1);

	for (int x = 0; x < AGB2D_W; x++) {
		unsigned tx = ((unsigned)x + hofs) & (wpx - 1);
		unsigned blk = (tx >> 8) + ((ty >> 8) ? (wpx == 512 ? 2 : 1) : 0);
		unsigned ma = sb + blk * 0x800 + (((ty & 255) >> 3) * 32 + ((tx & 255) >> 3)) * 2;
		uint16_t e;
		unsigned tile, px, py, a;
		uint8_t c;

		line[x] = 0;
		if (ma + 1 >= 0x10000) {
			continue;
		}
		e = (uint16_t)(s->vram[ma] | s->vram[ma + 1] << 8);
		tile = e & 0x3FF;
		px = (e & 0x400) ? 7 - (tx & 7) : tx & 7;
		py = (e & 0x800) ? 7 - (ty & 7) : ty & 7;
		if (c256) {
			a = cb + tile * 64 + py * 8 + px;
			if (a >= 0x10000) {
				continue;
			}
			c = s->vram[a];
			line[x] = c ? OPQ | c : 0;
		} else {
			a = cb + tile * 32 + py * 4 + px / 2;
			if (a >= 0x10000) {
				continue;
			}
			c = (s->vram[a] >> ((px & 1) * 4)) & 15;
			line[x] = c ? OPQ | (e >> 12) << 4 | c : 0;
		}
	}
}

static void bg_affine(const struct agb2d *s, int n, uint16_t *line)
{
	uint16_t cnt = IO(s, AGB_BG0CNT + 2 * n);
	unsigned pab = n == 2 ? AGB_BG2PA : AGB_BG3PA;
	int32_t pa = (int16_t)IO(s, pab), pc = (int16_t)IO(s, pab + 4);
	unsigned cb = ((cnt >> 2) & 3) * 0x4000, sb = ((cnt >> 8) & 31) * 0x800;
	int size = 128 << (cnt >> 14), wrap = (cnt >> 13) & 1;
	int32_t fx = s->ref_x[n - 2], fy = s->ref_y[n - 2];

	for (int x = 0; x < AGB2D_W; x++, fx += pa, fy += pc) {
		int tx = fx >> 8, ty = fy >> 8;
		unsigned ma, a;
		uint8_t c;

		line[x] = 0;
		if (wrap) {
			tx &= size - 1;
			ty &= size - 1;
		} else if (tx < 0 || ty < 0 || tx >= size || ty >= size) {
			continue;
		}
		ma = sb + (unsigned)(ty >> 3) * (unsigned)(size >> 3) + (unsigned)(tx >> 3);
		if (ma >= 0x10000) {
			continue;
		}
		a = cb + s->vram[ma] * 64u + (unsigned)(ty & 7) * 8 + (unsigned)(tx & 7);
		if (a >= 0x10000) {
			continue;
		}
		c = s->vram[a];
		line[x] = c ? OPQ | c : 0;
	}
}

/* ---- sprites ---- */

static const uint8_t obj_w[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const uint8_t obj_h[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};

static void sprites(const struct agb2d *s, int y, struct obj_px *ol)
{
	uint16_t dc = IO(s, AGB_DISPCNT), mos = IO(s, AGB_MOSAIC);
	int map1d = (dc >> 6) & 1;
	int mh = ((mos >> 8) & 15) + 1, mv = ((mos >> 12) & 15) + 1;
	/* the GBA's sprite time per line: 1210 cycles (954 with HBlank free);
	 * a normal sprite on the line costs its width, an affine one 10 + 2 x
	 * its box. The sprite that runs out draws the part of its box it paid
	 * for, from the left; the ones after it are not drawn */
	int bud = (dc & 0x20) ? 954 : 1210;

	for (int i = 0; i < 128 && bud > 0; i++) {
		uint16_t a0 = s->oam[4 * i], a1 = s->oam[4 * i + 1], a2 = s->oam[4 * i + 2];
		int aff = (a0 >> 8) & 1, dbl = aff && ((a0 >> 9) & 1);
		int mode = (a0 >> 10) & 3, shape = a0 >> 14, sz = a1 >> 14;
		int c256 = (a0 >> 13) & 1, mosaic = (a0 >> 12) & 1;
		int w, h, bw, bh, iy, sx, allow;
		int32_t pa = 256, pb = 0, pc = 0, pd = 256;

		if ((!aff && (a0 & 0x200)) || mode == 3 || shape == 3) {
			continue;
		}
		w = obj_w[shape][sz];
		h = obj_h[shape][sz];
		bw = dbl ? 2 * w : w;
		bh = dbl ? 2 * h : h;
		iy = (y - (a0 & 0xFF)) & 0xFF;
		if (iy >= bh) {
			continue;
		}
		allow = aff ? (bud > 10 ? (bud - 10) / 2 : 0) : bud;
		allow = allow < bw ? allow : bw;
		bud -= aff ? 10 + 2 * bw : bw;
		if (mosaic) {
			iy -= iy % mv;
		}
		sx = a1 & 0x1FF;
		if (sx >= 256) {
			sx -= 512;
		}
		if (aff) {
			int g = (a1 >> 9) & 31;

			pa = (int16_t)s->oam[16 * g + 3];
			pb = (int16_t)s->oam[16 * g + 7];
			pc = (int16_t)s->oam[16 * g + 11];
			pd = (int16_t)s->oam[16 * g + 15];
		}
		for (int px = sx < 0 ? 0 : sx; px < sx + allow && px < AGB2D_W; px++) {
			int ix = px - sx, tx, ty;
			unsigned tile, a;
			uint8_t c;

			if (mosaic) {
				ix -= ix % mh;
			}
			if (aff) {
				int dx = ix - bw / 2, dy = iy - bh / 2;

				tx = ((pa * dx + pb * dy) >> 8) + w / 2;
				ty = ((pc * dx + pd * dy) >> 8) + h / 2;
				if (tx < 0 || ty < 0 || tx >= w || ty >= h) {
					continue;
				}
			} else {
				tx = (a1 & 0x1000) ? w - 1 - ix : ix;
				ty = (a1 & 0x2000) ? h - 1 - iy : iy;
			}
			tile = a2 & 0x3FF;
			if (map1d) {
				tile += (unsigned)((ty >> 3) * (w >> 3) + (tx >> 3)) << c256;
			} else if (c256) {
				tile = (tile & ~1u) + (unsigned)(ty >> 3) * 32 + (unsigned)(tx >> 3) * 2;
			} else {
				tile += (unsigned)(ty >> 3) * 32 + (unsigned)(tx >> 3);
			}
			tile &= 0x3FF;
			/* OBJ VRAM wraps at 32 KB (an 8 bpp tile 1023) */
			if (c256) {
				a = 0x10000 + ((tile * 32 + (unsigned)(ty & 7) * 8 + (unsigned)(tx & 7)) & 0x7FFF);
				c = s->vram[a];
			} else {
				a = 0x10000 + tile * 32 + (unsigned)(ty & 7) * 4 + (unsigned)(tx & 7) / 2;
				c = (s->vram[a] >> ((tx & 1) * 4)) & 15;
				if (c) {
					c |= (a2 >> 12) << 4;
				}
			}
			if (!c) {
				continue;
			}
			if (mode == 2) {
				ol[px].win = 1;
			} else if (((a2 >> 10) & 3) < ol[px].prio) {
				ol[px].idx = c;
				ol[px].prio = (a2 >> 10) & 3;
				ol[px].opaque = 1;
				ol[px].semi = mode == 1;
			}
		}
	}
}

/* ---- the compositor ---- */

static int in_win(unsigned h, unsigned v, int x, int y)
{
	unsigned x1 = h >> 8, x2 = h & 0xFF, y1 = v >> 8, y2 = v & 0xFF;

	if (x2 > AGB2D_W || x1 > x2) {
		x2 = AGB2D_W;
	}
	if (y2 > AGB2D_H || y1 > y2) {
		y2 = AGB2D_H;
	}
	return (unsigned)x >= x1 && (unsigned)x < x2 && (unsigned)y >= y1 && (unsigned)y < y2;
}

static uint16_t blend(uint16_t a, uint16_t b, unsigned ea, unsigned eb)
{
	uint16_t r = 0;

	for (int sh = 0; sh < 15; sh += 5) {
		unsigned c = (((a >> sh) & 31) * ea + ((b >> sh) & 31) * eb) >> 4;

		r |= (uint16_t)((c > 31 ? 31 : c) << sh);
	}
	return r;
}

static uint16_t fade(uint16_t a, unsigned ey, int up)
{
	uint16_t r = 0;

	for (int sh = 0; sh < 15; sh += 5) {
		unsigned c = (a >> sh) & 31;

		c = up ? c + (((31 - c) * ey) >> 4) : c - ((c * ey) >> 4);
		r |= (uint16_t)(c << sh);
	}
	return r;
}

void agb2d_render_line(struct agb2d *s, int y, uint16_t out[AGB2D_W])
{
	static uint16_t bl[4][AGB2D_W];
	static struct obj_px ol[AGB2D_W];
	uint16_t dc = IO(s, AGB_DISPCNT), mos = IO(s, AGB_MOSAIC);
	uint16_t bc = IO(s, AGB_BLDCNT), ba = IO(s, AGB_BLDALPHA);
	uint16_t wi = IO(s, AGB_WININ), wo = IO(s, AGB_WINOUT);
	unsigned mode = dc & 7, bgen = (dc >> 8) & 15;
	unsigned eva = ba & 31, evb = (ba >> 8) & 31, evy = IO(s, AGB_BLDY) & 31;
	int mh = (mos & 15) + 1;
	int win_any = (dc >> 13) & 7;

	eva = eva > 16 ? 16 : eva;
	evb = evb > 16 ? 16 : evb;
	evy = evy > 16 ? 16 : evy;
	bgen &= mode == 0 ? 15 : mode == 1 ? 7 : mode == 2 ? 12 : 0;

	for (int x = 0; x < AGB2D_W; x++) {
		ol[x] = (struct obj_px){0, 4, 0, 0, 0};
	}
	if (dc & 0x1000) {
		sprites(s, y, ol);
	}
	for (int n = 0; n < 4; n++) {
		if (!(bgen >> n & 1)) {
			continue;
		}
		if (n < 2 || mode == 0) {
			bg_text(s, n, y, bl[n]);
		} else {
			bg_affine(s, n, bl[n]);
		}
	}
	for (int b = 0; b < 2; b++) {
		unsigned pab = b ? AGB_BG3PA : AGB_BG2PA;

		s->ref_x[b] += (int16_t)IO(s, pab + 2);
		s->ref_y[b] += (int16_t)IO(s, pab + 6);
	}

	for (int x = 0; x < AGB2D_W; x++) {
		unsigned mask = 0x3F;
		int top = 5, sec = 5, tp = 4, sp = 4;   /* layer: 0-3 BG, 4 OBJ, 5 backdrop */
		uint16_t ct, cs;

		if (dc & 0x80) {
			out[x] = 0x7FFF;
			continue;
		}
		if (win_any) {
			if ((dc & 0x2000) && in_win(IO(s, AGB_WIN0H), IO(s, AGB_WIN0V), x, y)) {
				mask = wi & 0x3F;
			} else if ((dc & 0x4000) && in_win(IO(s, AGB_WIN1H), IO(s, AGB_WIN1V), x, y)) {
				mask = (wi >> 8) & 0x3F;
			} else if ((dc & 0x9000) == 0x9000 && ol[x].win) {
				mask = (wo >> 8) & 0x3F;
			} else {
				mask = wo & 0x3F;
			}
		}
		/* the top two layers: OBJ first so a BG must be strictly in
		 * front of it, then the BGs in order */
		if ((mask & 0x10) && ol[x].opaque) {
			top = 4;
			tp = ol[x].prio;
		}
		for (int n = 0; n < 4; n++) {
			int p = IO(s, AGB_BG0CNT + 2 * n) & 3;
			int xm = (IO(s, AGB_BG0CNT + 2 * n) & 0x40) ? x - x % mh : x;

			if (!(bgen >> n & 1) || !(mask >> n & 1) || !(bl[n][xm] & OPQ)) {
				continue;
			}
			if (p < tp) {
				sec = top;
				sp = tp;
				top = n;
				tp = p;
			} else if (p < sp) {
				sec = n;
				sp = p;
			}
		}
#define COLOR(l) ((l) == 5 ? s->pal[0] : (l) == 4 ? s->pal[256 + ol[x].idx] \
		  : s->pal[bl[l][(IO(s, AGB_BG0CNT + 2 * (l)) & 0x40) ? x - x % mh : x] & 0xFF])
		ct = COLOR(top) & 0x7FFF;
		cs = COLOR(sec) & 0x7FFF;
#undef COLOR
		out[x] = ct;
		if (!(mask & 0x20)) {
			continue;
		}
		if (top == 4 && ol[x].semi && (bc >> (8 + sec) & 1)) {
			out[x] = blend(ct, cs, eva, evb);
		} else if (bc >> top & 1) {
			switch ((bc >> 6) & 3) {
			case 1:
				if (bc >> (8 + sec) & 1) {
					out[x] = blend(ct, cs, eva, evb);
				}
				break;
			case 2:
				out[x] = fade(ct, evy, 1);
				break;
			case 3:
				out[x] = fade(ct, evy, 0);
				break;
			}
		}
	}
}
