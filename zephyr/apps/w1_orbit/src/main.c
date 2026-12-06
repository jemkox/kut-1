/*
 * Orbit: the Watch 1 GFX demo on Zephyr (scene in orbit_scene.c). Loads the
 * tiles and maps with the engine's DMA, checks them by reading VRAM back,
 * then animates TE-locked, one frame per tear signal. After
 * CONFIG_ORBIT_CHECK_FRAMES frames it prints "W1 GFX PASS" (or
 * "W1 GFX FAIL <reason>"), waits a second and carries on.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/sys_io.h>
#include <watch1/gfx.h>
#include "orbit_scene.h"

#define VRAM DT_REG_ADDR_BY_IDX(DT_NODELABEL(gfx), 1)

static uint32_t tiles[ORBIT_NTILES * 32] __aligned(4);
static uint32_t maps[2][512] __aligned(4);
static uint16_t pal[80];

static int check_vram(uint32_t word, const uint32_t *want, size_t n)
{
	int bad = 0;

	for (size_t i = 0; i < n; i++) {
		bad += sys_read32(VRAM + 4 * (word + i)) != want[i];
	}
	return bad;
}

static int fail(const char *why, int v)
{
	printk("W1 GFX FAIL %s %d\n", why, v);
	return 0;
}

int main(void)
{
	const struct device *gfx = DEVICE_DT_GET(DT_NODELABEL(gfx));
	struct orbit_frame f;
	uint16_t f0;
	uint32_t t0;
	int ret;

	if (!device_is_ready(gfx)) {
		return fail("device", 0);
	}
	orbit_tiles(tiles);
	orbit_maps(maps[0], maps[1]);
	orbit_palette(pal);

	ret = w1_gfx_vram_load(gfx, ORBIT_TILES, tiles, ARRAY_SIZE(tiles));
	ret = ret ? ret : w1_gfx_vram_load(gfx, ORBIT_MAP0, maps, 1024);
	if (ret) {
		return fail("dma", ret);
	}
	ret = check_vram(ORBIT_TILES, tiles, ARRAY_SIZE(tiles)) +
	      check_vram(ORBIT_MAP0, maps[0], 1024);
	if (ret) {
		return fail("vram words", ret);
	}
	w1_gfx_palette(gfx, 0, pal, ARRAY_SIZE(pal));
	w1_gfx_window(gfx, ORBIT_X0, ORBIT_Y0, ORBIT_X1, ORBIT_Y1);
	w1_gfx_backdrop(gfx, ORBIT_BACKDROP);
	w1_gfx_key(gfx, ORBIT_KEY);
	w1_gfx_bg(gfx, 0, ORBIT_MAP0);
	w1_gfx_bg(gfx, 1, ORBIT_MAP1);
	w1_gfx_sprites(gfx, ORBIT_OAM, ORBIT_NSPR);
	ret = w1_gfx_panel_on(gfx);
	if (ret) {
		return fail("panel", ret);
	}
	w1_gfx_enable(gfx, W1_GFX_TE_SYNC | W1_GFX_SPR | W1_GFX_BG0 | W1_GFX_BG1);
	printk("orbit: scene loaded, %d tiles, %d sprites\n", ORBIT_NTILES, ORBIT_NSPR);

	f0 = w1_gfx_frame_count(gfx);
	t0 = k_uptime_get_32();
	for (uint32_t n = 0;; n++) {
		orbit_frame(n, &f);
		w1_gfx_vram_write(gfx, ORBIT_OAM, f.oam, ARRAY_SIZE(f.oam));
		w1_gfx_scroll(gfx, 0, f.bg0_sx, f.bg0_sy);
		w1_gfx_scroll(gfx, 1, f.bg1_sx, f.bg1_sy);
		ret = w1_gfx_frame(gfx, K_MSEC(1000));
		if (ret) {
			return fail("frame timeout at", n);
		}
		if (n + 1 == CONFIG_ORBIT_CHECK_FRAMES) {
			uint16_t done = w1_gfx_frame_count(gfx) - f0;

			if (done != CONFIG_ORBIT_CHECK_FRAMES) {
				return fail("frame count", done);
			}
			printk("W1 GFX PASS frames=%u, %u ms\n", done, k_uptime_get_32() - t0);
			k_msleep(1000);
		}
	}
	return 0;
}
