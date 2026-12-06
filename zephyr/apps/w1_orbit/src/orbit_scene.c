/*
 * Orbit scene (orbit_scene.h): tiles, palettes and maps drawn in code, and
 * the sprite positions for each frame. Integer arithmetic only, so a PC
 * build computes exactly what the watch does.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "orbit_scene.h"

#define RGB(r, g, b) ((uint16_t)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define ENT(tile, pal, hf, vf) ((uint32_t)(tile) | ((uint32_t)(pal) << 9) | \
				((uint32_t)(hf) << 13) | ((uint32_t)(vf) << 14))

enum { T_BLANK = 0, T_STAR1 = 1, T_ORB = 4, T_SPARK = 5, T_PLANET = 6 };
enum { P_STARS = 0, P_CYAN = 1, P_PLANET = 2, P_ROSE = 3, P_LIME = 4 };

static uint32_t hash(uint32_t x)
{
	x ^= x >> 16;
	x *= 0x7FEB352Du;
	x ^= x >> 15;
	x *= 0x846CA68Bu;
	x ^= x >> 16;
	return x;
}

/* sin of a (256 steps a turn) in Q12, Bhaskara I's approximation */
static int32_t isin(uint32_t a)
{
	int32_t x = a & 127;
	int32_t p = x * (128 - x);
	int32_t s = (16 * p << 12) / (81920 - 4 * p);

	return (a & 128) ? -s : s;
}

static int32_t icos(uint32_t a)
{
	return isin(a + 64);
}

static void put_px(uint32_t *tile, int x, int y, uint32_t v)
{
	uint32_t *w = &tile[y * 2 + (x >> 3)];

	*w = (*w & ~(15u << (4 * (x & 7)))) | (v << (4 * (x & 7)));
}

static void star_tile(uint32_t *t, uint32_t seed)
{
	for (int i = 0; i < 2 + (int)(seed & 1); i++) {
		uint32_t h = hash(seed * 31 + i);
		int x = 2 + (h & 7) + ((h >> 3) & 3), y = 2 + ((h >> 5) & 7) + ((h >> 8) & 3);

		put_px(t, x, y, 1 + ((h >> 10) % 3));
	}
	if (seed == 3) {                       /* one larger star */
		put_px(t, 7, 6, 1);
		put_px(t, 6, 7, 1);
		put_px(t, 8, 7, 1);
		put_px(t, 7, 8, 1);
		put_px(t, 7, 7, 2);
	}
}

void orbit_tiles(uint32_t *tiles)
{
	for (int i = 0; i < ORBIT_NTILES * 32; i++) {
		tiles[i] = 0;
	}
	for (uint32_t s = 1; s <= 3; s++) {
		star_tile(&tiles[32 * (T_STAR1 + s - 1)], s);
	}
	/* orb: a shaded ball, lit from the upper left */
	for (int y = 0; y < 16; y++) {
		for (int x = 0; x < 16; x++) {
			int dx = 2 * x - 15, dy = 2 * y - 15, d = dx * dx + dy * dy;
			int hx = 2 * x - 11, hy = 2 * y - 11, h = hx * hx + hy * hy;

			if (d < 169) {
				put_px(&tiles[32 * T_ORB], x, y,
				       h < 16 ? 4 : h < 48 ? 3 : d > 110 ? 1 : 2);
			}
		}
	}
	/* sparkle: a four-pointed glint */
	for (int i = -5; i <= 5; i++) {
		int a = i < 0 ? -i : i;
		uint32_t v = a == 0 ? 3 : a <= 2 ? 2 : 1;

		put_px(&tiles[32 * T_SPARK], 7 + i, 7, v);
		put_px(&tiles[32 * T_SPARK], 7, 7 + i, v);
		if (a == 1) {
			put_px(&tiles[32 * T_SPARK], 7 + i, 7 + i, 1);
			put_px(&tiles[32 * T_SPARK], 7 + i, 7 - i, 1);
		}
	}
	/* planet: a 64 x 64 banded disc in 4 x 4 tiles, darker at the limb */
	for (int y = 0; y < 64; y++) {
		for (int x = 0; x < 64; x++) {
			int dx = 2 * x - 63, dy = 2 * y - 63, d = dx * dx + dy * dy;
			int hx = dx + 26, hy = dy + 26;
			int band = ((y + ((dx * dx) >> 8)) / 7) % 3;
			uint32_t v;

			if (d >= 3844) {
				continue;
			}
			v = hx * hx + hy * hy < 220 ? 7 : (d > 2900 ? 4 : 1) + band;
			put_px(&tiles[32 * (T_PLANET + (y >> 4) * 4 + (x >> 4))], x & 15, y & 15, v);
		}
	}
}

void orbit_palette(uint16_t *pal)
{
	static const uint16_t p[5][8] = {
		[P_STARS]  = {0, RGB(90, 100, 150), RGB(230, 235, 255), RGB(255, 214, 140)},
		[P_CYAN]   = {0, RGB(0, 70, 110), RGB(0, 150, 200), RGB(90, 220, 255),
			      RGB(230, 255, 255)},
		[P_PLANET] = {0, RGB(232, 160, 72), RGB(214, 120, 64), RGB(240, 196, 120),
			      RGB(150, 90, 40), RGB(130, 66, 36), RGB(160, 120, 70),
			      RGB(255, 240, 210)},
		[P_ROSE]   = {0, RGB(90, 0, 70), RGB(190, 40, 150), RGB(255, 120, 220),
			      RGB(255, 230, 250)},
		[P_LIME]   = {0, RGB(30, 90, 20), RGB(90, 190, 40), RGB(180, 250, 110),
			      RGB(240, 255, 220)},
	};

	for (int i = 0; i < 80; i++) {
		pal[i] = (i & 15) < 8 ? p[i >> 4][i & 7] : 0;
	}
}

static void map_set(uint32_t *map, int r, int c, uint32_t ent)
{
	uint32_t *w = &map[r * 16 + (c >> 1)];

	*w = (c & 1) ? (*w & 0xFFFFu) | (ent << 16) : (*w & 0xFFFF0000u) | ent;
}

void orbit_maps(uint32_t *map0, uint32_t *map1)
{
	for (int i = 0; i < 512; i++) {
		map0[i] = map1[i] = 0;
	}
	for (int r = 0; r < 32; r++) {
		for (int c = 0; c < 32; c++) {
			uint32_t h = hash(r * 32 + c + 1000);

			if (h % 5 == 0) {
				map_set(map0, r, c, ENT(T_STAR1 + (h >> 8) % 3, P_STARS,
							(h >> 12) & 1, (h >> 13) & 1));
			}
		}
	}
	for (int r = 0; r < 4; r++) {          /* planet at layer pixels 208..271 */
		for (int c = 0; c < 4; c++) {
			map_set(map1, 13 + r, 13 + c, ENT(T_PLANET + r * 4 + c, P_PLANET, 0, 0));
		}
	}
}

static uint32_t spr0(int32_t x, int32_t y)
{
	return ((uint32_t)x & 0x3FF) | (((uint32_t)y & 0x3FF) << 16);
}

void orbit_frame(uint32_t n, struct orbit_frame *f)
{
	static const int32_t radius[3] = {70, 110, 150};
	static const int32_t tilt[3] = {96, 64, 120};      /* y / x of each ellipse, Q8 */
	static const int32_t speed[3] = {3, -2, 1};        /* 1/256 turn a frame */
	static const uint32_t pal[3] = {P_CYAN, P_ROSE, P_LIME};
	int32_t bob = (isin(n * 2) * 3) >> 12;
	int32_t cx = 233, cy = 233 - bob;   /* the planet's centre on screen */
	int k = 0;

	f->bg0_sx = n & 511;
	f->bg0_sy = (n / 3) & 511;
	f->bg1_sx = 7;
	f->bg1_sy = (uint16_t)(7 + bob);

	/* orbs: far side first, so the near side covers it */
	for (int pass = 0; pass < 2; pass++) {
		for (int o = 0; o < 3; o++) {
			for (int i = 0; i < 8; i++) {
				uint32_t a = (uint32_t)(o * 11 + i * 32 + speed[o] * (int32_t)n) & 255;
				int32_t s = isin(a);
				int32_t dx = (radius[o] * icos(a)) >> 12;
				int32_t dy = (((radius[o] * tilt[o]) >> 8) * s) >> 12;
				int far = s < 0, en = 1;

				if (far != (pass == 0)) {
					continue;
				}
				if (far && dx * dx + dy * dy < 37 * 37) {
					en = 0;    /* behind the planet */
				}
				f->oam[2 * k] = spr0(cx + dx - 8, cy + dy - 8);
				f->oam[2 * k + 1] = ENT(T_ORB, pal[o], 0, 0) | ((uint32_t)en << 15);
				k++;
			}
		}
	}
	/* sparkles: fixed places, each lit five frames in eight */
	for (int i = 0; i < 4; i++) {
		uint32_t h = hash(i + 77);
		int en = ((n + i * 3) & 7) < 5;

		f->oam[2 * k] = spr0(ORBIT_X0 + 10 + h % 350, ORBIT_Y0 + 10 + (h >> 10) % 350);
		f->oam[2 * k + 1] = ENT(T_SPARK, P_STARS, i & 1, 0) | ((uint32_t)en << 15);
		k++;
	}
}
