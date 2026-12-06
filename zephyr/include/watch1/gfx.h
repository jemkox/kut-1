/*
 * Watch 1 GFX engine driver (SYSTEM_CONTRACT.md §5.7): two 16 x 16 tile
 * layers and up to 64 sprites composed line by line from GFX_VRAM and sent
 * to the AMOLED over QSPI. A tile engine has no framebuffer, so this is its
 * own API rather than Zephyr's display API.
 *
 * VRAM positions are word indices (0..2047 with 8 KB populated). Calls that
 * change what the engine draws from must not overlap a frame: call them
 * between w1_gfx_frame() calls, or with CONT clear.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef WATCH1_GFX_H_
#define WATCH1_GFX_H_

#include <zephyr/device.h>
#include <zephyr/kernel.h>
#include <stdint.h>
#include <stddef.h>

/* CTRL bits (w1_gfx_enable); the driver adds EN and IRQ_EN */
#define W1_GFX_TE_SYNC  BIT(1)   /* each frame starts on a TE rising edge */
#define W1_GFX_CONT     BIT(2)   /* frames back to back */
#define W1_GFX_SPR      BIT(4)
#define W1_GFX_BG0      BIT(5)
#define W1_GFX_BG1      BIT(6)
#define W1_GFX_SKIP     BIT(7)   /* with CONT: a frame only when the picture changed */

/* copy words from RAM into VRAM with the engine's DMA and wait for it;
 * src must be word aligned and in RAM. -EIO on a bus error */
int w1_gfx_vram_load(const struct device *dev, uint32_t word, const void *src, size_t words);
/* store words into VRAM from the CPU (small updates: sprite tables, map cells) */
void w1_gfx_vram_write(const struct device *dev, uint32_t word, const uint32_t *src,
		       size_t words);
/* palette entries first..first+n-1 (colour = PAL[palette * 16 + index]), RGB565 */
void w1_gfx_palette(const struct device *dev, unsigned int first, const uint16_t *rgb565,
		    size_t n);
/* the panel area each frame covers, inclusive (x1 <= 465, y1 <= 465); widened
 * to even starts and sizes, which the CO5300 requires */
void w1_gfx_window(const struct device *dev, uint16_t x0, uint16_t y0, uint16_t x1,
		   uint16_t y1);
void w1_gfx_backdrop(const struct device *dev, uint16_t rgb565);
/* the colour index that is transparent (BG1, sprites) or shows the backdrop (BG0) */
void w1_gfx_key(const struct device *dev, uint8_t index);
/* layer 0 or 1: its 32 x 32 map at VRAM word map (a multiple of 512) */
void w1_gfx_bg(const struct device *dev, int layer, uint32_t map);
void w1_gfx_scroll(const struct device *dev, int layer, uint16_t sx, uint16_t sy);
/* sprite table at VRAM word table (a multiple of 128), count sprites (0..64) */
void w1_gfx_sprites(const struct device *dev, uint32_t table, unsigned int count);
/* a panel command with 0..4 parameter bytes; waits until it has been sent */
int w1_gfx_panel_cmd(const struct device *dev, uint8_t cmd, const uint8_t *param, size_t n);
/* wake the panel with the module maker's init sequence: QSPI mode, 16-bit
 * colour, TE on, full brightness, sleep out, display on (takes 120 ms) */
int w1_gfx_panel_on(const struct device *dev);
/* set CTRL (W1_GFX_* bits); 0 stops the engine */
void w1_gfx_enable(const struct device *dev, uint32_t flags);
/* draw one frame (START) and wait until it has been sent; -EAGAIN on timeout */
int w1_gfx_frame(const struct device *dev, k_timeout_t timeout);
/* wait for the next frame of a CONT engine to finish */
int w1_gfx_wait(const struct device *dev, k_timeout_t timeout);
/* frames completed since reset (16 bits, wraps) */
uint16_t w1_gfx_frame_count(const struct device *dev);

#endif
