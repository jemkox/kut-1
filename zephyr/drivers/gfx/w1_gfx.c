/*
 * Watch 1 GFX engine driver (include/watch1/gfx.h, contract §5.7). Frame
 * and VRAM DMA completion come in on PLIC source 5; the calling thread
 * sleeps on a semaphore until then.
 * SPDX-License-Identifier: Apache-2.0
 */
#define DT_DRV_COMPAT watch1_w1_gfx

#include <zephyr/device.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/sys_io.h>
#include <errno.h>
#include <watch1/gfx.h>

#define CTRL       0x000
#define START      0x004
#define STATUS     0x008
#define WIN_X      0x00C
#define WIN_Y      0x010
#define BACKDROP   0x014
#define BG_CFG(l)  (0x018 + 8 * (l))
#define BG_SCR(l)  (0x01C + 8 * (l))
#define SPR_CFG    0x028
#define PANEL_OFS  0x02C
#define KEY        0x030
#define FRAME      0x034
#define DCLK       0x038
#define DMA_SRC    0x040
#define DMA_DST    0x044
#define DMA_LEN    0x048
#define CMD        0x050
#define CMD_P      0x054
#define PAL(i)     (0x400 + 4 * (i))

#define CTRL_EN     BIT(0)
#define CTRL_IRQ_EN BIT(3)
#define ST_BUSY     BIT(0)
#define ST_DONE     BIT(1)
#define ST_DMA_BUSY BIT(2)
#define ST_DMA_DONE BIT(3)
#define ST_DMA_ERR  BIT(4)

#define DMA_MAX_WORDS 4095

struct w1_gfx_config {
	uintptr_t regs;
	uintptr_t vram;
	uint32_t vram_words;
	uint32_t sclk_div;
	uint32_t panel_ofs;
	void (*irq_config)(void);
};

struct w1_gfx_data {
	struct k_sem frame_done;
	struct k_sem dma_done;
	volatile uint32_t dma_err;
	struct k_mutex lock;
};

static inline void wr(const struct device *dev, uint32_t off, uint32_t v)
{
	const struct w1_gfx_config *cfg = dev->config;

	sys_write32(v, cfg->regs + off);
}

static inline uint32_t rd(const struct device *dev, uint32_t off)
{
	const struct w1_gfx_config *cfg = dev->config;

	return sys_read32(cfg->regs + off);
}

static void w1_gfx_isr(const struct device *dev)
{
	struct w1_gfx_data *data = dev->data;
	uint32_t st = rd(dev, STATUS);

	if (st & ST_DONE) {
		wr(dev, STATUS, ST_DONE);
		k_sem_give(&data->frame_done);
	}
	if (st & (ST_DMA_DONE | ST_DMA_ERR)) {
		wr(dev, STATUS, st & (ST_DMA_DONE | ST_DMA_ERR));
		if (st & ST_DMA_ERR) {
			data->dma_err = 1;
		}
		k_sem_give(&data->dma_done);
	}
}

int w1_gfx_vram_load(const struct device *dev, uint32_t word, const void *src, size_t words)
{
	const struct w1_gfx_config *cfg = dev->config;
	struct w1_gfx_data *data = dev->data;
	uintptr_t a = (uintptr_t)src;
	int ret = 0;

	if ((a & 3) || word + words > cfg->vram_words) {
		return -EINVAL;
	}
	k_mutex_lock(&data->lock, K_FOREVER);
	while (words && ret == 0) {
		uint32_t n = MIN(words, DMA_MAX_WORDS);

		k_sem_reset(&data->dma_done);
		data->dma_err = 0;
		wr(dev, DMA_SRC, a);
		wr(dev, DMA_DST, word);
		wr(dev, DMA_LEN, n);           /* starts the copy */
		if (k_sem_take(&data->dma_done, K_MSEC(100)) != 0) {
			ret = -EAGAIN;
		} else if (data->dma_err) {
			ret = -EIO;
		}
		a += 4 * n;
		word += n;
		words -= n;
	}
	k_mutex_unlock(&data->lock);
	return ret;
}

void w1_gfx_vram_write(const struct device *dev, uint32_t word, const uint32_t *src,
		       size_t words)
{
	const struct w1_gfx_config *cfg = dev->config;

	for (size_t i = 0; i < words && word + i < cfg->vram_words; i++) {
		sys_write32(src[i], cfg->vram + 4 * (word + i));
	}
}

void w1_gfx_palette(const struct device *dev, unsigned int first, const uint16_t *rgb565,
		    size_t n)
{
	for (size_t i = 0; i < n && first + i < 256; i++) {
		wr(dev, PAL(first + i), rgb565[i]);
	}
}

void w1_gfx_window(const struct device *dev, uint16_t x0, uint16_t y0, uint16_t x1,
		   uint16_t y1)
{
	/* CO5300 (CASET / RASET): the start and the size must be even; widen
	 * the window to the even pair around it (the panel offset is even) */
	x0 &= ~1u; y0 &= ~1u; x1 |= 1u; y1 |= 1u;
	wr(dev, WIN_X, x0 | ((uint32_t)x1 << 16));
	wr(dev, WIN_Y, y0 | ((uint32_t)y1 << 16));
}

void w1_gfx_backdrop(const struct device *dev, uint16_t rgb565)
{
	wr(dev, BACKDROP, rgb565);
}

void w1_gfx_key(const struct device *dev, uint8_t index)
{
	wr(dev, KEY, index & 15);
}

void w1_gfx_bg(const struct device *dev, int layer, uint32_t map)
{
	wr(dev, BG_CFG(layer & 1), map & 0x600);
}

void w1_gfx_scroll(const struct device *dev, int layer, uint16_t sx, uint16_t sy)
{
	wr(dev, BG_SCR(layer & 1), (sx & 511) | ((uint32_t)(sy & 511) << 16));
}

void w1_gfx_sprites(const struct device *dev, uint32_t table, unsigned int count)
{
	wr(dev, SPR_CFG, (table & 0x780) | ((uint32_t)MIN(count, 64u) << 16));
}

static int wait_idle(const struct device *dev)
{
	for (int i = 0; i < 100000; i++) {
		if (!(rd(dev, STATUS) & ST_BUSY)) {
			return 0;
		}
	}
	return -EAGAIN;
}

int w1_gfx_panel_cmd(const struct device *dev, uint8_t cmd, const uint8_t *param, size_t n)
{
	struct w1_gfx_data *data = dev->data;
	uint32_t p = 0;
	int ret;

	if (n > 4) {
		return -EINVAL;
	}
	for (size_t i = 0; i < n; i++) {
		p |= (uint32_t)param[i] << (8 * i);
	}
	k_mutex_lock(&data->lock, K_FOREVER);
	ret = wait_idle(dev);
	if (ret == 0) {
		wr(dev, CMD_P, p);
		wr(dev, CMD, cmd | ((uint32_t)n << 8));
		ret = wait_idle(dev);
	}
	k_mutex_unlock(&data->lock);
	return ret;
}

int w1_gfx_panel_on(const struct device *dev)
{
	/* the module maker's QSPI init (Tailor Pixels, TOH143XRT-01CG2,
	 * 2025-03-08): manufacturer page 20h settings, QSPI mode, RGB565, TE on
	 * (V-blank), brightness control on, full brightness, then sleep out and
	 * display on (datasheet 9.2: at least 120 ms between them) */
	static const struct {
		uint8_t cmd, n, p;
	} seq[] = {
		{0xFE, 1, 0x20}, {0x19, 1, 0x10}, {0x1C, 1, 0xA0}, {0xFE, 1, 0x00},
		{0xC4, 1, 0x80}, {0x3A, 1, 0x55}, {0x35, 1, 0x00}, {0x53, 1, 0x20},
		{0x51, 1, 0xFF}, {0x63, 1, 0xFF}, {0x11, 0, 0},
	};
	int ret = 0;

	for (size_t i = 0; i < ARRAY_SIZE(seq) && ret == 0; i++) {
		ret = w1_gfx_panel_cmd(dev, seq[i].cmd, &seq[i].p, seq[i].n);
	}
	k_msleep(120);
	return ret ? ret : w1_gfx_panel_cmd(dev, 0x29, NULL, 0);
}

void w1_gfx_enable(const struct device *dev, uint32_t flags)
{
	wr(dev, CTRL, flags ? (flags | CTRL_EN | CTRL_IRQ_EN) : CTRL_IRQ_EN);
}

int w1_gfx_frame(const struct device *dev, k_timeout_t timeout)
{
	struct w1_gfx_data *data = dev->data;

	k_sem_reset(&data->frame_done);
	wr(dev, START, 1);
	return k_sem_take(&data->frame_done, timeout) ? -EAGAIN : 0;
}

int w1_gfx_wait(const struct device *dev, k_timeout_t timeout)
{
	struct w1_gfx_data *data = dev->data;

	k_sem_reset(&data->frame_done);
	return k_sem_take(&data->frame_done, timeout) ? -EAGAIN : 0;
}

uint16_t w1_gfx_frame_count(const struct device *dev)
{
	return rd(dev, FRAME) & 0xFFFF;
}

static int w1_gfx_init(const struct device *dev)
{
	const struct w1_gfx_config *cfg = dev->config;
	struct w1_gfx_data *data = dev->data;

	k_sem_init(&data->frame_done, 0, 1);
	k_sem_init(&data->dma_done, 0, 1);
	k_mutex_init(&data->lock);
	wr(dev, CTRL, CTRL_IRQ_EN);
	wr(dev, STATUS, ST_DONE | ST_DMA_DONE | ST_DMA_ERR);
	wr(dev, DCLK, cfg->sclk_div & 0xFF);
	wr(dev, PANEL_OFS, cfg->panel_ofs);
	cfg->irq_config();
	return 0;
}

#define W1_GFX_INIT(n)                                                                    \
	static void w1_gfx_irq_config_##n(void)                                           \
	{                                                                                 \
		IRQ_CONNECT(DT_INST_IRQN(n), DT_INST_IRQ(n, priority), w1_gfx_isr,         \
			    DEVICE_DT_INST_GET(n), 0);                                    \
		irq_enable(DT_INST_IRQN(n));                                              \
	}                                                                                 \
	static const struct w1_gfx_config w1_gfx_config_##n = {                          \
		.regs = DT_INST_REG_ADDR_BY_IDX(n, 0),                                    \
		.vram = DT_INST_REG_ADDR_BY_IDX(n, 1),                                    \
		.vram_words = DT_INST_REG_SIZE_BY_IDX(n, 1) / 4,                          \
		.sclk_div = DT_INST_PROP(n, sclk_div),                                    \
		.panel_ofs = DT_INST_PROP_BY_IDX(n, panel_offset, 0) |                    \
			     (DT_INST_PROP_BY_IDX(n, panel_offset, 1) << 16),             \
		.irq_config = w1_gfx_irq_config_##n,                                      \
	};                                                                                \
	static struct w1_gfx_data w1_gfx_data_##n;                                        \
	DEVICE_DT_INST_DEFINE(n, w1_gfx_init, NULL, &w1_gfx_data_##n, &w1_gfx_config_##n, \
			      POST_KERNEL, CONFIG_KERNEL_INIT_PRIORITY_DEVICE, NULL);     \

DT_INST_FOREACH_STATUS_OKAY(W1_GFX_INIT)
