/*
 * amoled_disp.c — the QSPI AMOLED as a Zephyr display (for LVGL in Lite
 * mode), over esp32/w1esp/w1_amoled.c. Every transaction is quad data on
 * SPI3 in half-duplex; CS is held across the pieces of one transaction
 * and let go with spi_release().
 * SPDX-License-Identifier: Apache-2.0
 */
#define DT_DRV_COMPAT watch1_qspi_amoled

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/logging/log.h>

#include "w1_amoled.h"
#include "amoled_probe.h"

LOG_MODULE_REGISTER(w1_amoled, LOG_LEVEL_INF);

/* no SPI_LOCK_ON: split mode changes the configuration inside one
 * transaction (the mutex keeps the bus ours); CS stays low across the pieces
 * (SPI_HOLD_ON_CS) until spi_release() */
#define OP (SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_OP_MODE_MASTER | SPI_LINES_QUAD | \
	    SPI_HOLD_ON_CS)

struct amoled_cfg {
	struct spi_dt_spec spi;
	struct gpio_dt_spec reset, power;
	enum w1_amoled_chip chip;
	uint16_t col0, rotation;
	bool probe, single, split;
};

struct amoled_data {
	struct w1_amoled a;
	/* cfg->spi's, single-line when single-line; two copies, so switching
	 * makes the SPI driver configure (and take back its pins) again */
	struct spi_config spi_cfg[2];
	struct spi_config spi_cfg1;   /* single-line, for split mode */
	int cur;
	bool asleep;
	int64_t changed_ms;           /* the last sleep in or out */
	struct k_mutex lock;
	const struct device *dev;
};

static int a_write(void *ctx, const uint8_t *b, size_t n, bool last)
{
	const struct amoled_cfg *cfg = ((const struct device *)ctx)->config;
	struct amoled_data *d = ((const struct device *)ctx)->data;
	struct spi_buf buf = {.buf = (void *)b, .len = n};
	struct spi_buf_set set = {&buf, 1};
	int r = n ? spi_write(cfg->spi.bus, &d->spi_cfg[d->cur], &set) : 0;

	if (last) {
		spi_release(cfg->spi.bus, &d->spi_cfg[d->cur]);
	}
	return r;
}

static int a_write1(void *ctx, const uint8_t *b, size_t n, bool last)
{
	const struct amoled_cfg *cfg = ((const struct device *)ctx)->config;
	struct amoled_data *d = ((const struct device *)ctx)->data;
	struct spi_buf buf = {.buf = (void *)b, .len = n};
	struct spi_buf_set set = {&buf, 1};
	int r = n ? spi_write(cfg->spi.bus, &d->spi_cfg1, &set) : 0;

	if (last) {
		spi_release(cfg->spi.bus, &d->spi_cfg1);
	}
	return r;
}

static void a_sleep(void *ctx, uint32_t ms)
{
	ARG_UNUSED(ctx);
	k_msleep(ms);
}

static void a_power(void *ctx, bool on)
{
	const struct amoled_cfg *cfg = ((const struct device *)ctx)->config;

	if (cfg->power.port) {
		gpio_pin_set_dt(&cfg->power, on);
	}
}

static void a_reset(void *ctx, bool active)
{
	const struct amoled_cfg *cfg = ((const struct device *)ctx)->config;

	if (cfg->reset.port) {
		gpio_pin_set_dt(&cfg->reset, active);
	}
}

enum lcd_mode { M_QUAD, M_SINGLE, M_SPLIT };

static void set_mode(struct amoled_data *d, const struct amoled_cfg *cfg, enum lcd_mode m,
		     uint32_t hz)
{
	for (int i = 0; i < 2; i++) {
		d->spi_cfg[i] = cfg->spi.config;
		if (m == M_SINGLE) {
			d->spi_cfg[i].operation =
				(d->spi_cfg[i].operation & ~SPI_LINES_MASK) | SPI_LINES_SINGLE;
		}
		if (hz) {
			d->spi_cfg[i].frequency = hz;
		}
	}
	d->spi_cfg1 = d->spi_cfg[0];
	d->spi_cfg1.operation = (d->spi_cfg1.operation & ~SPI_LINES_MASK) | SPI_LINES_SINGLE;
	d->cur ^= 1;
	w1_amoled_set_single(&d->a, m == M_SINGLE);
	w1_amoled_set_split(&d->a, m == M_SPLIT);
	LOG_INF("%s mode, %u Hz", m == M_SINGLE ? "single-line" : m == M_SPLIT ? "split" : "quad",
		d->spi_cfg[0].frequency);
}

static int amoled_write(const struct device *dev, const uint16_t x, const uint16_t y,
			const struct display_buffer_descriptor *desc, const void *buf)
{
	struct amoled_data *d = dev->data;
	int r;

	k_mutex_lock(&d->lock, K_FOREVER);
	r = w1_amoled_write(&d->a, x, y, desc->width, desc->height, buf, desc->pitch);
	k_mutex_unlock(&d->lock);
	if (r) {
		LOG_ERR("write %ux%u at %u,%u: %d", desc->width, desc->height, x, y, r);
	}
	return r;
}

/* the CO5300 wants 120 ms between sleep in and sleep out, either way round */
#define SLEEP_CHANGE_MS 120

static void sleep_change(struct amoled_data *d, bool sleep)
{
	int64_t left = d->changed_ms + SLEEP_CHANGE_MS - k_uptime_get();

	if (left > 0) {
		k_msleep((int32_t)left);
	}
	if (w1_amoled_sleep(&d->a, sleep) == 0) {
		d->asleep = sleep;
	}
	d->changed_ms = k_uptime_get();
}

static int amoled_blank(const struct device *dev, bool on)
{
	struct amoled_data *d = dev->data;
	int r;

	k_mutex_lock(&d->lock, K_FOREVER);
	if (!on && d->asleep) {
		sleep_change(d, false);
	}
	r = w1_amoled_on(&d->a, !on);
	if (on && r == 0 && !d->asleep) {
		sleep_change(d, true);
	}
	k_mutex_unlock(&d->lock);
	return r;
}

static int amoled_blanking_on(const struct device *dev) { return amoled_blank(dev, true); }
static int amoled_blanking_off(const struct device *dev) { return amoled_blank(dev, false); }

static int amoled_brightness(const struct device *dev, const uint8_t level)
{
	struct amoled_data *d = dev->data;
	int r;

	k_mutex_lock(&d->lock, K_FOREVER);
	r = w1_amoled_brightness(&d->a, level);
	k_mutex_unlock(&d->lock);
	return r;
}

static void amoled_caps(const struct device *dev, struct display_capabilities *c)
{
	ARG_UNUSED(dev);
	memset(c, 0, sizeof(*c));
	c->x_resolution = W1_AMOLED_WIDTH;
	c->y_resolution = W1_AMOLED_HEIGHT;
	/* LVGL's native RGB565 (Zephyr calls it BGR_565); the driver sends it
	 * high byte first, as the panel wants */
	c->supported_pixel_formats = PIXEL_FORMAT_BGR_565;
	c->current_pixel_format = PIXEL_FORMAT_BGR_565;
	c->current_orientation = DISPLAY_ORIENTATION_NORMAL;
}

static int amoled_set_format(const struct device *dev, const enum display_pixel_format pf)
{
	ARG_UNUSED(dev);
	return pf == PIXEL_FORMAT_BGR_565 ? 0 : -ENOTSUP;
}

static DEVICE_API(display, amoled_api) = {
	.blanking_on = amoled_blanking_on,
	.blanking_off = amoled_blanking_off,
	.write = amoled_write,
	.set_brightness = amoled_brightness,
	.get_capabilities = amoled_caps,
	.set_pixel_format = amoled_set_format,
};

static int amoled_init(const struct device *dev)
{
	const struct amoled_cfg *cfg = dev->config;
	struct amoled_data *d = dev->data;
	static struct w1_amoled_ops ops;
	int r;

	if (!spi_is_ready_dt(&cfg->spi)) {
		return -ENODEV;
	}
	if (cfg->power.port) {
		gpio_pin_configure_dt(&cfg->power, GPIO_OUTPUT_INACTIVE);
	}
	if (cfg->reset.port) {
		gpio_pin_configure_dt(&cfg->reset, GPIO_OUTPUT_ACTIVE);
	}
	k_mutex_init(&d->lock);
	set_mode(d, cfg, cfg->single ? M_SINGLE : cfg->split ? M_SPLIT : M_QUAD, 0);
	enum w1_amoled_chip chip = cfg->chip;
	uint16_t col0 = cfg->col0;

	if (cfg->probe) {
		/* Waveshare's demo: 0x86 is the SH8601 (no column offset) */
		int id = w1_amoled_probe_id();

		chip = id == 0x86 ? W1_AMOLED_SH8601 : W1_AMOLED_CO5300_WS;
		col0 = chip == W1_AMOLED_SH8601 ? 0 : cfg->col0;
		LOG_INF("panel ID 0x%02x: %s, column offset %u", id & 0xff,
			chip == W1_AMOLED_SH8601 ? "SH8601" : "CO5300", col0);
	}
	ops = (struct w1_amoled_ops){(void *)dev, a_write, a_sleep, a_power, a_reset, a_write1};
	(void)w1_amoled_set_rotation(&d->a, cfg->rotation);
	r = w1_amoled_init(&d->a, &ops, chip, col0, 0);
	if (r) {
		LOG_ERR("panel init failed (%d)", r);
	}
	return r;
}

#define AMOLED_INIT(n)                                                                    \
	static const struct amoled_cfg amoled_cfg_##n = {                                 \
		.spi = SPI_DT_SPEC_INST_GET(n, OP, 0),                                    \
		.reset = GPIO_DT_SPEC_INST_GET_OR(n, reset_gpios, {0}),                   \
		.power = GPIO_DT_SPEC_INST_GET_OR(n, power_gpios, {0}),                   \
		.chip = DT_INST_PROP(n, sh8601) ? W1_AMOLED_SH8601 : W1_AMOLED_CO5300,     \
		.col0 = DT_INST_PROP(n, column_offset),                                   \
		.rotation = DT_INST_PROP(n, rotation),                                    \
		.probe = DT_INST_PROP(n, probe_id),                                       \
		.single = DT_INST_PROP(n, single_line),                                   \
		.split = DT_INST_PROP(n, split),                                          \
	};                                                                                \
	static struct amoled_data amoled_data_##n;                                        \
	DEVICE_DT_INST_DEFINE(n, amoled_init, NULL, &amoled_data_##n, &amoled_cfg_##n,    \
			      POST_KERNEL, CONFIG_DISPLAY_INIT_PRIORITY, &amoled_api);

DT_INST_FOREACH_STATUS_OKAY(AMOLED_INIT)

#if DT_HAS_COMPAT_STATUS_OKAY(watch1_qspi_amoled)
/* ---- shell: "lcd ..." (bring-up) ---- */
#include <zephyr/shell/shell.h>
#include <stdlib.h>

static const struct device *const lcd_dev = DEVICE_DT_INST_GET(0);

static int cmd_lcd_reg(const struct shell *sh, size_t argc, char **argv)
{
	struct amoled_data *d = lcd_dev->data;
	uint8_t reg = (uint8_t)strtoul(argv[1], NULL, 16);
	int n = argc > 2 ? atoi(argv[2]) : 1;
	uint8_t v[2][8];

	n = CLAMP(n, 1, 8);
	k_mutex_lock(&d->lock, K_FOREVER);
	for (int line = 0; line < 2; line++) {
		if (w1_amoled_bb_read(reg, line, v[line], n)) {
			k_mutex_unlock(&d->lock);
			shell_error(sh, "no bit-banged reads on this board");
			return -ENOTSUP;
		}
	}
	d->cur ^= 1;
	k_mutex_unlock(&d->lock);
	for (int line = 0; line < 2; line++) {
		shell_fprintf(sh, SHELL_NORMAL, "reg %02x on D%d:", reg, line);
		for (int i = 0; i < n; i++) {
			shell_fprintf(sh, SHELL_NORMAL, " %02x", v[line][i]);
		}
		shell_fprintf(sh, SHELL_NORMAL, "\n");
	}
	return 0;
}

static int cmd_lcd_cmd(const struct shell *sh, size_t argc, char **argv)
{
	struct amoled_data *d = lcd_dev->data;
	uint8_t p[8];
	int n = (int)argc - 2, r;

	if (n > 8) {
		return -EINVAL;
	}
	for (int i = 0; i < n; i++) {
		p[i] = (uint8_t)strtoul(argv[2 + i], NULL, 16);
	}
	k_mutex_lock(&d->lock, K_FOREVER);
	r = w1_amoled_cmd(&d->a, (uint8_t)strtoul(argv[1], NULL, 16), p, n);
	k_mutex_unlock(&d->lock);
	shell_print(sh, "%d", r);
	return r;
}

static int cmd_lcd_mode(const struct shell *sh, size_t argc, char **argv)
{
	struct amoled_data *d = lcd_dev->data;
	enum lcd_mode m = !strcmp(argv[1], "quad") ? M_QUAD
			  : !strcmp(argv[1], "split") ? M_SPLIT : M_SINGLE;

	k_mutex_lock(&d->lock, K_FOREVER);
	set_mode(d, lcd_dev->config, m, argc > 2 ? strtoul(argv[2], NULL, 10) : 0);
	k_mutex_unlock(&d->lock);
	shell_print(sh, "ok");
	return 0;
}

static int cmd_lcd_init(const struct shell *sh, size_t argc, char **argv)
{
	struct amoled_data *d = lcd_dev->data;
	const struct amoled_cfg *cfg = lcd_dev->config;
	int id = w1_amoled_probe_id();
	int r;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	k_mutex_lock(&d->lock, K_FOREVER);
	r = w1_amoled_init(&d->a, d->a.ops, id == 0x86 ? W1_AMOLED_SH8601
			   : cfg->probe ? W1_AMOLED_CO5300_WS : cfg->chip, d->a.col0, 0);
	if (r == 0) {
		r = w1_amoled_on(&d->a, true);
	}
	k_mutex_unlock(&d->lock);
	shell_print(sh, "%d", r);
	return r;
}

static int cmd_lcd_fill(const struct shell *sh, size_t argc, char **argv)
{
	struct amoled_data *d = lcd_dev->data;
	static uint16_t row[W1_AMOLED_WIDTH * 8];
	uint16_t c = (uint16_t)strtoul(argv[1], NULL, 16);
	uint16_t rows = argc > 2 ? (uint16_t)CLAMP(atoi(argv[2]), 2, 8) & ~1 : 2;
	int r = 0;

	for (int i = 0; i < ARRAY_SIZE(row); i++) {
		row[i] = c;
	}
	k_mutex_lock(&d->lock, K_FOREVER);
	for (uint16_t y = 0; y < W1_AMOLED_HEIGHT && !r; y += rows) {
		r = w1_amoled_write(&d->a, 0, y, W1_AMOLED_WIDTH, MIN(rows, W1_AMOLED_HEIGHT - y),
				    row, W1_AMOLED_WIDTH);
	}
	k_mutex_unlock(&d->lock);
	shell_print(sh, "%d", r);
	return r;
}

SHELL_STATIC_SUBCMD_SET_CREATE(lcd_cmds,
	SHELL_CMD_ARG(reg, NULL, "reg <hex> [n]: read a register on D0 and D1", cmd_lcd_reg, 2, 1),
	SHELL_CMD_ARG(cmd, NULL, "cmd <hex> [params...]: send a command", cmd_lcd_cmd, 2, 8),
	SHELL_CMD_ARG(mode, NULL, "mode single|quad|split [hz]", cmd_lcd_mode, 2, 1),
	SHELL_CMD_ARG(init, NULL, "init: reset, the start-up sequence, display on", cmd_lcd_init, 1, 0),
	SHELL_CMD_ARG(fill, NULL, "fill <rgb565 hex> [rows]: the whole panel, rows (2-8) at a time",
		      cmd_lcd_fill, 2, 1),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(lcd, &lcd_cmds, "the AMOLED (bring-up)", NULL);
#endif
