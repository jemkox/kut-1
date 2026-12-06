/*
 * Orbit: the Watch 1 GFX demo scene, as plain C with no Zephyr dependency,
 * so the same code builds on a PC (tools/orbit_ref.c) to produce the scene
 * the reference renderer checks the panel's picture against.
 *
 * A banded planet on BG1, a slowly drifting starfield on BG0, and 24 orbs
 * on three tilted orbits plus four twinkling sparkles as sprites. An orb on
 * the far side of its orbit is hidden while the planet covers it.
 *
 * VRAM (words): tiles 0..895 (slots 0..27), sprite table 896..1023,
 * BG0 map 1024..1535, BG1 map 1536..2047.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ORBIT_SCENE_H
#define ORBIT_SCENE_H
#include <stdint.h>

#define ORBIT_TILES       0          /* VRAM word of tile slot 0 */
#define ORBIT_NTILES      22
#define ORBIT_OAM         896
#define ORBIT_MAP0        1024
#define ORBIT_MAP1        1536
#define ORBIT_NSPR        28
#define ORBIT_X0          38         /* 390 x 390 window, 60 fps at 75 MHz */
#define ORBIT_X1          427
#define ORBIT_Y0          38
#define ORBIT_Y1          427
#define ORBIT_KEY         0
#define ORBIT_BACKDROP    0x0844     /* deep night blue */

/* tile slots 0..ORBIT_NTILES-1, 32 words each */
void orbit_tiles(uint32_t *tiles);
/* the first 5 palettes (80 colours) */
void orbit_palette(uint16_t *pal);
/* BG0 (stars) and BG1 (planet) maps, 512 words each */
void orbit_maps(uint32_t *map0, uint32_t *map1);

struct orbit_frame {
	uint32_t oam[2 * ORBIT_NSPR];  /* sprite table words */
	uint16_t bg0_sx, bg0_sy;
	uint16_t bg1_sx, bg1_sy;
};
/* everything that moves, for frame n */
void orbit_frame(uint32_t n, struct orbit_frame *f);

#endif
