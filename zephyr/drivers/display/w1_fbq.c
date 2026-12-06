/*
 * Watch 1 DISP_QSPI framebuffer streamer driver (contract §5.6): the HOME
 * image's display. A Zephyr display driver: display_write() points the
 * streamer at the caller's buffer in RAM, which it reads while it sends the
 * window to the panel; the call returns when the frame is done (PLIC
 * source 6), so the buffer is free again.
 *
 * Pixels are native 16-bit RGB565 (Zephyr's PIXEL_FORMAT_BGR_565; its
 * RGB_565 is the byte-swapped form). The CO5300 needs windows with even
 * start columns and rows and even sizes; other writes return -EINVAL. The
 * buffer must be word aligned and in RAM (not in a TCM): the streamer reads
 * it over the bus. The D-cache writes through, so a fence (which drains the
 * core's write queue) is all it takes before a frame.
 * SPDX-License-Identifier: Apache-2.0
 */
#define DT_DRV_COMPAT watch1_w1_fbq

#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/irq.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/sys_io.h>
#include <errno.h>
#include <string.h>

LOG_MODULE_REGISTER(w1_fbq, CONFIG_DISPLAY_LOG_LEVEL);

#define CTRL       0x000
#define START      0x004
#define STATUS     0x008
#define WIN_X      0x00C
#define WIN_Y      0x010
#define FB_ADDR    0x018
#define FB_STRIDE  0x01C
#define PANEL_OFS  0x02C
#define FRAME      0x034
#define DCLK       0x038
#define CMD        0x050
#define CMD_P      0x054

#define CTRL_EN      BIT(0)
#define CTRL_TE_SYNC BIT(1)
#define CTRL_IRQ_EN  BIT(3)
#define ST_BUSY      BIT(0)
#define ST_DONE      BIT(1)
#define ST_BUS_ERR   BIT(4)

/* the RAM window (contract §4): FB_ADDR keeps bits [26:2] of it */
#define RAM_BASE   0x80000000u
#define RAM_END    0x88000000u

struct w1_fbq_config {
	uintptr_t regs;
	uint16_t width, height;
	uint32_t sclk_div;
	uint32_t panel_ofs;
	bool te_sync;
	void (*irq_config)(void);
};

struct w1_fbq_data {
	struct k_sem frame_done;
	struct k_mutex lock;
	volatile uint32_t status;
	bool mid_frame;                 /* the last write had frame_incomplete set */
};

static inline void wr(const struct device *dev, uint32_t off, uint32_t v)
{
	const struct w1_fbq_config *cfg = dev->config;

	sys_write32(v, cfg->regs + off);
}

static inline uint32_t rd(const struct device *dev, uint32_t off)
{
	const struct w1_fbq_config *cfg = dev->config;

	return sys_read32(cfg->regs + off);
}

static void w1_fbq_isr(const struct device *dev)
{
	struct w1_fbq_data *data = dev->data;
	uint32_t st = rd(dev, STATUS);

	if (st & ST_DONE) {
		wr(dev, STATUS, st & (ST_DONE | ST_BUS_ERR));
		data->status = st;
		k_sem_give(&data->frame_done);
	}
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

/* a panel command with 0..4 parameter bytes; the caller holds the lock */
static int panel_cmd(const struct device *dev, uint8_t cmd, const uint8_t *param, size_t n)
{
	uint32_t p = 0;
	int ret;

	for (size_t i = 0; i < n; i++) {
		p |= (uint32_t)param[i] << (8 * i);
	}
	ret = wait_idle(dev);
	if (ret == 0) {
		wr(dev, CMD_P, p);
		wr(dev, CMD, cmd | ((uint32_t)n << 8));
		ret = wait_idle(dev);
	}
	return ret;
}

static int locked_cmd(const struct device *dev, uint8_t cmd, const uint8_t *param, size_t n)
{
	struct w1_fbq_data *data = dev->data;
	int ret;

	k_mutex_lock(&data->lock, K_FOREVER);
	ret = panel_cmd(dev, cmd, param, n);
	k_mutex_unlock(&data->lock);
	return ret;
}

static int w1_fbq_write(const struct device *dev, const uint16_t x, const uint16_t y,
			const struct display_buffer_descriptor *desc, const void *buf)
{
	const struct w1_fbq_config *cfg = dev->config;
	struct w1_fbq_data *data = dev->data;
	uintptr_t a = (uintptr_t)buf;
	int ret;

	if (desc->width == 0 || desc->height == 0) {
		return 0;
	}
	if (((x | y | desc->width | desc->height | desc->pitch) & 1) ||
	    x + desc->width > cfg->width || y + desc->height > cfg->height ||
	    desc->pitch < desc->width) {
		LOG_ERR("window %u,%u %ux%u (pitch %u): needs even starts and sizes on the panel",
			x, y, desc->width, desc->height, desc->pitch);
		return -EINVAL;
	}
	if ((a & 3) || a < RAM_BASE ||
	    a + 2u * ((desc->height - 1u) * desc->pitch + desc->width) > RAM_END) {
		LOG_ERR("buffer %p: must be word aligned and in RAM", buf);
		return -EINVAL;
	}

	k_mutex_lock(&data->lock, K_FOREVER);
	ret = wait_idle(dev);
	if (ret == 0) {
		wr(dev, WIN_X, x | ((uint32_t)(x + desc->width - 1) << 16));
		wr(dev, WIN_Y, y | ((uint32_t)(y + desc->height - 1) << 16));
		wr(dev, FB_ADDR, a);
		wr(dev, FB_STRIDE, 2u * desc->pitch);
		/* with te-sync, only a frame's first area waits for the panel's
		 * V-blank; the rest of the frame (frame_incomplete, as LVGL sends
		 * its changed areas) follows at once */
		wr(dev, CTRL, CTRL_EN | CTRL_IRQ_EN |
			      (cfg->te_sync && !data->mid_frame ? CTRL_TE_SYNC : 0));
		data->mid_frame = desc->frame_incomplete;
		k_sem_reset(&data->frame_done);
		__asm__ volatile("fence" ::: "memory");   /* the pixels are in RAM */
		wr(dev, START, 1);
		/* a full screen takes about 23 ms at SCLK 37.5 MHz, plus up to a
		 * TE period (16.7 ms) with te-sync; the timeout only catches a
		 * fault (and leaves room for the simulation's 8 cycles per us) */
		if (k_sem_take(&data->frame_done, K_MSEC(1000)) != 0) {
			ret = -EAGAIN;
		} else if (data->status & ST_BUS_ERR) {
			ret = -EIO;
		}
	}
	k_mutex_unlock(&data->lock);
	return ret;
}

static int w1_fbq_blanking_on(const struct device *dev)
{
	return locked_cmd(dev, 0x28, NULL, 0);           /* display off */
}

static int w1_fbq_blanking_off(const struct device *dev)
{
	return locked_cmd(dev, 0x29, NULL, 0);           /* display on */
}

static int w1_fbq_set_brightness(const struct device *dev, const uint8_t brightness)
{
	return locked_cmd(dev, 0x51, &brightness, 1);
}

static void w1_fbq_get_capabilities(const struct device *dev,
				    struct display_capabilities *cap)
{
	const struct w1_fbq_config *cfg = dev->config;

	memset(cap, 0, sizeof(*cap));
	cap->x_resolution = cfg->width;
	cap->y_resolution = cfg->height;
	cap->supported_pixel_formats = PIXEL_FORMAT_BGR_565;
	cap->current_pixel_format = PIXEL_FORMAT_BGR_565;
	cap->current_orientation = DISPLAY_ORIENTATION_NORMAL;
}

static int w1_fbq_set_pixel_format(const struct device *dev,
				   const enum display_pixel_format pf)
{
	return pf == PIXEL_FORMAT_BGR_565 ? 0 : -ENOTSUP;
}

static int w1_fbq_set_orientation(const struct device *dev,
				  const enum display_orientation orientation)
{
	return orientation == DISPLAY_ORIENTATION_NORMAL ? 0 : -ENOTSUP;
}

static DEVICE_API(display, w1_fbq_api) = {
	.blanking_on = w1_fbq_blanking_on,
	.blanking_off = w1_fbq_blanking_off,
	.write = w1_fbq_write,
	.set_brightness = w1_fbq_set_brightness,
	.get_capabilities = w1_fbq_get_capabilities,
	.set_pixel_format = w1_fbq_set_pixel_format,
	.set_orientation = w1_fbq_set_orientation,
};

static int w1_fbq_init(const struct device *dev)
{
	const struct w1_fbq_config *cfg = dev->config;
	struct w1_fbq_data *data = dev->data;
	/* the module maker's QSPI init (Tailor Pixels, TOH143XRT-01CG2,
	 * 2025-03-08), as the GFX driver sends it: manufacturer page 20h
	 * settings, QSPI mode, RGB565, TE on (V-blank), brightness control on,
	 * full brightness, then sleep out. The display stays blanked until
	 * display_blanking_off() (at least 120 ms after sleep out, datasheet
	 * 9.2: waited here) */
	static const struct {
		uint8_t cmd, n, p;
	} seq[] = {
		{0xFE, 1, 0x20}, {0x19, 1, 0x10}, {0x1C, 1, 0xA0}, {0xFE, 1, 0x00},
		{0xC4, 1, 0x80}, {0x3A, 1, 0x55}, {0x35, 1, 0x00}, {0x53, 1, 0x20},
		{0x51, 1, 0xFF}, {0x63, 1, 0xFF}, {0x11, 0, 0},
	};
	int ret = 0;

	k_sem_init(&data->frame_done, 0, 1);
	k_mutex_init(&data->lock);
	wr(dev, CTRL, CTRL_IRQ_EN);
	wr(dev, STATUS, ST_DONE | ST_BUS_ERR);
	wr(dev, DCLK, cfg->sclk_div & 0xFF);
	wr(dev, PANEL_OFS, cfg->panel_ofs);
	cfg->irq_config();
	for (size_t i = 0; i < ARRAY_SIZE(seq) && ret == 0; i++) {
		ret = panel_cmd(dev, seq[i].cmd, &seq[i].p, seq[i].n);
	}
	if (ret) {
		LOG_ERR("panel init: %d", ret);
		return ret;
	}
	k_msleep(120);
	wr(dev, CTRL, CTRL_EN | CTRL_IRQ_EN | (cfg->te_sync ? CTRL_TE_SYNC : 0));
	return 0;
}

#define W1_FBQ_INIT(n)                                                                    \
	static void w1_fbq_irq_config_##n(void)                                           \
	{                                                                                 \
		IRQ_CONNECT(DT_INST_IRQN(n), DT_INST_IRQ(n, priority), w1_fbq_isr,         \
			    DEVICE_DT_INST_GET(n), 0);                                    \
		irq_enable(DT_INST_IRQN(n));                                              \
	}                                                                                 \
	static const struct w1_fbq_config w1_fbq_config_##n = {                          \
		.regs = DT_INST_REG_ADDR(n),                                              \
		.width = DT_INST_PROP(n, width),                                          \
		.height = DT_INST_PROP(n, height),                                        \
		.sclk_div = DT_INST_PROP(n, sclk_div),                                    \
		.panel_ofs = DT_INST_PROP_BY_IDX(n, panel_offset, 0) |                    \
			     (DT_INST_PROP_BY_IDX(n, panel_offset, 1) << 16),             \
		.te_sync = DT_INST_PROP(n, te_sync),                                      \
		.irq_config = w1_fbq_irq_config_##n,                                      \
	};                                                                                \
	static struct w1_fbq_data w1_fbq_data_##n;                                        \
	DEVICE_DT_INST_DEFINE(n, w1_fbq_init, NULL, &w1_fbq_data_##n, &w1_fbq_config_##n, \
			      POST_KERNEL, CONFIG_DISPLAY_INIT_PRIORITY, &w1_fbq_api);    \

DT_INST_FOREACH_STATUS_OKAY(W1_FBQ_INIT)
