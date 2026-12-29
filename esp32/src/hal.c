/*
 * hal.c — struct w1_esp_hal on the ESP32-S3 under Zephyr: the FPGA's power
 * and configuration pins, the shared SPI2 bus (the NAND and the FPGA's SSPI
 * port, contract §7.2), UART1 for the link, settings (NVS) for the slot
 * state. Pins and devices come from the w1-fpga devicetree node
 * (boards/ overlay).
 *
 * Builds (make esp32_build) but has not run on an ESP32 yet. The logic it
 * serves (w1esp/) is tested on the PC and against the simulated SoC.
 *
 * §7.3: SPI2 and UART1 start uninitialised (zephyr,deferred-init). Power on:
 * FPGA_PWR_EN, then the SPI2 pins. Power off: every switched-domain pin
 * back to a plain input, then FPGA_PWR_EN low.
 *
 * The bitstream goes to PSRAM first and over SSPI in one burst at
 * sspi_end: the Gowin write-SRAM command keeps SSPI's CS low for the whole
 * bitstream, and the NAND shares SCK and MOSI, so the two cannot be
 * interleaved page by page.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/drivers/pinctrl.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/logging/log.h>
#include <zephyr/multi_heap/shared_multi_heap.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/ring_buffer.h>
#include <hal/gpio_ll.h>

#include "hal.h"
#include "w1_crown.h"
#include "phone.h"
#include "haptics.h"
#include "lite.h"

LOG_MODULE_REGISTER(w1, LOG_LEVEL_INF);

#define FPGA DT_NODELABEL(w1_fpga)
#define SPI_OP (SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_OP_MODE_MASTER)

static const struct gpio_dt_spec pwr_en = GPIO_DT_SPEC_GET(FPGA, pwr_en_gpios);
static const struct gpio_dt_spec reconfig = GPIO_DT_SPEC_GET(FPGA, reconfig_gpios);
static const struct gpio_dt_spec done = GPIO_DT_SPEC_GET(FPGA, done_gpios);
static const struct gpio_dt_spec exp_rst = GPIO_DT_SPEC_GET_OR(FPGA, exp_rst_gpios, {0});
#define SWITCHED(node, prop, i) GPIO_DT_SPEC_GET_BY_IDX(node, prop, i),
static const struct gpio_dt_spec switched[] = {
	DT_FOREACH_PROP_ELEM(FPGA, switched_gpios, SWITCHED)
};
static const struct spi_dt_spec nand = SPI_DT_SPEC_GET(DT_PHANDLE(FPGA, nand), SPI_OP, 0);
static const struct spi_dt_spec sspi = SPI_DT_SPEC_GET(DT_PHANDLE(FPGA, sspi), SPI_OP, 0);
static const struct device *const link_uart = DEVICE_DT_GET(DT_PHANDLE(FPGA, link_uart));
/* ---- PCF85063ATL onboard RTC (0x51 on the touch I2C bus, Waveshare 1.43) ----
 * Skip on KUT-1 (where w1_skin / MAX30208 shares address 0x51 due to R609 pulling
 * GPIO0/TEMP_INT_N high, and no PCF85063 is fitted). */
#if !DT_NODE_EXISTS(DT_NODELABEL(w1_skin))
static const struct i2c_dt_spec rtc_bus = I2C_DT_SPEC_GET(DT_PHANDLE(FPGA, touch));
#define PCF85063_ADDR 0x51u
#endif

#define SPI2 DT_BUS(DT_PHANDLE(FPGA, nand))
PINCTRL_DT_DEV_CONFIG_DECLARE(SPI2);

/* KUT-1: the panel's pins, which the bus switch gives to the FPGA while it is
 * powered (panel-gpios: CS first). Two outputs on one line otherwise. */
#if DT_NODE_HAS_PROP(FPGA, panel_gpios)
static const struct gpio_dt_spec panel[] = {
	DT_FOREACH_PROP_ELEM(FPGA, panel_gpios, SWITCHED)
};
#define PANEL_SPI DT_BUS(DT_CHOSEN(zephyr_display))
PINCTRL_DT_DEV_CONFIG_DECLARE(PANEL_SPI);

static void panel_release(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(panel); i++) {
		gpio_pin_configure_dt(&panel[i], GPIO_INPUT);
	}
}

/* Softer edges on the panel's lines (CAP_1, about 10 mA): the board has no
 * series resistors there, and at the default drive the simulated line plus
 * display flex rings to about 4.3 V and -1 V (hw/watch1/sim/sig.py).
 * Zephyr's GPIO driver sets full drive on every output, so call this last. */
static void panel_soft_drive(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(panel); i++) {
		int pin = panel[i].pin + (panel[i].port == DEVICE_DT_GET(DT_NODELABEL(gpio1)) ? 32 : 0);

		gpio_ll_set_drive_capability(&GPIO, pin, GPIO_DRIVE_CAP_1);
	}
}

static void panel_take(void)
{
	pinctrl_apply_state(PINCTRL_DT_DEV_CONFIG_GET(PANEL_SPI), PINCTRL_STATE_DEFAULT);
	gpio_pin_configure_dt(&panel[0], GPIO_OUTPUT_INACTIVE);
	panel_soft_drive();
}
#else
static void panel_release(void) {}
static void panel_take(void) {}
static void panel_soft_drive(void) {}
#endif
PINCTRL_DT_DEV_CONFIG_DECLARE(DT_PHANDLE(FPGA, link_uart));

static bool spi_inited, uart_inited, uart_up;
RING_BUF_DECLARE(rx_ring, 1024);
static K_SEM_DEFINE(rx_sem, 0, 1);

static uint8_t *bit_buf;
static uint32_t bit_len;
#define BIT_CAP (4u * 1024 * 1024)

static uint64_t time_base_unix;      /* 0: not set */
static int64_t time_base_up;
int16_t hal_tz_min;
static struct w1_magcal magcal;
static struct w1_crown_cal crowncal;
static struct w1_ui_prefs ui_prefs = {.bright_idx = 3, .auto_dim = 1, .face_style = 0};
static bool nvs_ready;

#if !DT_NODE_EXISTS(DT_NODELABEL(w1_skin))
/* days since 1970-01-01 (Howard Hinnant's civil-from-days inverse) */
static int64_t days_from_civil(int y, unsigned m, unsigned d)
{
	y -= m <= 2;
	int era = (y >= 0 ? y : y - 399) / 400;
	unsigned yoe = (unsigned)(y - era * 400);
	unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
	unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;

	return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

static void rtc_load(void)
{
	uint8_t reg = 0x04, b[7];

	if (!device_is_ready(rtc_bus.bus) ||
	    i2c_write_read(rtc_bus.bus, PCF85063_ADDR, &reg, 1, b, sizeof(b)) != 0) {
		return;
	}
	if (b[0] & 0x80) {
		LOG_INF("PCF85063 RTC oscillator was stopped; waiting for time sync");
		return;
	}
	uint8_t sec = bcd2bin(b[0] & 0x7F);
	uint8_t min = bcd2bin(b[1] & 0x7F);
	uint8_t hr  = bcd2bin(b[2] & 0x3F);
	uint8_t day = bcd2bin(b[3] & 0x3F);
	uint8_t mon = bcd2bin(b[5] & 0x1F);
	int year    = 2000 + bcd2bin(b[6]);

	if (year < 2025 || year > 2099 || mon < 1 || mon > 12 || day < 1 || day > 31 ||
	    hr > 23 || min > 59 || sec > 59) {
		return;
	}
	int64_t days = days_from_civil(year, mon, day);
	uint64_t secs = (uint64_t)days * 86400ull + (uint64_t)hr * 3600ull +
			(uint64_t)min * 60ull + sec;

	time_base_unix = secs * 1000ull;
	time_base_up = k_uptime_get();
	LOG_INF("PCF85063 RTC time restored: %04d-%02u-%02u %02u:%02u:%02u UTC (tz %d)",
		year, mon, day, hr, min, sec, hal_tz_min);
}

static void rtc_save(uint64_t unix_ms)
{
	if (!device_is_ready(rtc_bus.bus) || unix_ms == 0) {
		return;
	}
	uint64_t secs = unix_ms / 1000ull;
	struct w1_date d = w1_date_from_days((int32_t)(secs / 86400ull));

	if (d.year < 2000 || d.year > 2099) {
		return;
	}
	/* clear STOP and 12_24 bits in Control_1 (0x00) */
	uint8_t c1[2] = {0x00, 0x00};
	uint8_t pkt[8] = {
		0x04,
		bin2bcd((uint8_t)(secs % 60)),              /* OS bit = 0 */
		bin2bcd((uint8_t)((secs / 60) % 60)),
		bin2bcd((uint8_t)((secs / 3600) % 24)),
		bin2bcd((uint8_t)d.day),
		(uint8_t)d.wday,
		bin2bcd((uint8_t)d.month),
		bin2bcd((uint8_t)(d.year - 2000)),
	};

	if (i2c_write(rtc_bus.bus, c1, sizeof(c1), PCF85063_ADDR) == 0 &&
	    i2c_write(rtc_bus.bus, pkt, sizeof(pkt), PCF85063_ADDR) == 0) {
		LOG_DBG("PCF85063 RTC updated");
	}
}
#else
static void rtc_load(void) {}
static void rtc_save(uint64_t unix_ms) { ARG_UNUSED(unix_ms); }
#endif

/* ---- pins ---- */

static void switched_hiz(void)
{
	for (size_t i = 0; i < ARRAY_SIZE(switched); i++) {
		gpio_pin_configure_dt(&switched[i], GPIO_INPUT);
	}
}

int hal_init(void)
{
	if (!gpio_is_ready_dt(&pwr_en)) {
		return -ENODEV;
	}
	gpio_pin_configure_dt(&pwr_en, GPIO_OUTPUT_INACTIVE);
	if (exp_rst.port && gpio_is_ready_dt(&exp_rst)) {
		gpio_pin_configure_dt(&exp_rst, GPIO_OUTPUT_INACTIVE);
	}
	switched_hiz();
	panel_soft_drive();
	return 0;
}

void hal_exp_reset(void)
{
	if (exp_rst.port && gpio_is_ready_dt(&exp_rst)) {
		gpio_pin_set_dt(&exp_rst, 1);
		k_busy_wait(10);                /* TCA6416A t_W >= 4 ns */
		gpio_pin_set_dt(&exp_rst, 0);
		k_busy_wait(10);
	}
}

/* ---- time ---- */

static uint32_t now_ms(void *c)
{
	ARG_UNUSED(c);
	return k_uptime_get_32();
}

static void sleep_ms(void *c, uint32_t ms)
{
	ARG_UNUSED(c);
	k_msleep(ms);
}

void hal_set_time(uint64_t unix_ms, int16_t tz_min)
{
	bool tz_changed = (tz_min != hal_tz_min);

	time_base_unix = unix_ms;
	time_base_up = k_uptime_get();
	hal_tz_min = tz_min;
	rtc_save(unix_ms);
	if (nvs_ready && tz_changed) {
		settings_save_one("w1/tz", &hal_tz_min, sizeof(hal_tz_min));
	}
}

static uint64_t unix_ms(void *c)
{
	ARG_UNUSED(c);
	return time_base_unix ? time_base_unix + (uint64_t)(k_uptime_get() - time_base_up) : 0;
}

static int16_t tz_offset_min(void *c)
{
	ARG_UNUSED(c);
	return hal_tz_min;
}

/* ---- power and configuration pins ---- */

static void fpga_power(void *c, bool on)
{
	ARG_UNUSED(c);
	if (on) {
		panel_release();                /* before the bus switch closes */
		gpio_pin_set_dt(&pwr_en, 1);
		/* TPS22916C t_ON (~2 ms at 3.3 V) + W25N04KV t_VSL (1-5 ms) before driving SPI2/CS */
		k_msleep(10);
		/* only now may switched-domain pins be driven */
		gpio_pin_configure_dt(&done, GPIO_INPUT);
		/* RECONFIG_N held low: the FPGA stays in reset (I/Os high-Z) while
		 * the NAND alone is read (scan_games); configure() releases it with
		 * fpga_reconfig() before the SSPI load */
		gpio_pin_configure_dt(&reconfig, GPIO_OUTPUT_ACTIVE);
		if (!spi_inited) {
			device_init(nand.bus);
			spi_inited = true;
		} else {
			pinctrl_apply_state(PINCTRL_DT_DEV_CONFIG_GET(SPI2), PINCTRL_STATE_DEFAULT);
		}
		gpio_pin_configure_dt(&nand.config.cs.gpio, GPIO_OUTPUT_INACTIVE);
		gpio_pin_configure_dt(&sspi.config.cs.gpio, GPIO_OUTPUT_INACTIVE);
		return;
	}
	if (uart_up) {
		uart_irq_rx_disable(link_uart);
		uart_up = false;
	}
	switched_hiz();
	gpio_pin_set_dt(&pwr_en, 0);
	k_msleep(20);                           /* the switched rails empty (TPS22916C: 150 ohm) */
	panel_take();
}

static void fpga_reconfig(void *c)
{
	ARG_UNUSED(c);
	gpio_pin_set_dt(&reconfig, 1);          /* RECONFIG_N low */
	k_busy_wait(1500);                      /* >= 1 ms (TBC per datasheet) */
	gpio_pin_set_dt(&reconfig, 0);
}

static bool fpga_done(void *c)
{
	ARG_UNUSED(c);
	return gpio_pin_get_dt(&done) == 1;
}

/* ---- NAND (W25N04KV on one line) ----
 * The chip has 2048 + 128-byte pages and 128 KB blocks; the watch's
 * formats use 4096 + 256-byte pages and 256 KB blocks (SYSTEM_CONTRACT.md
 * §9.1). Logical block L is the chip's blocks 2L and 2L + 1: logical page p
 * is page p of each, the first 2048 bytes (and spare 0..127) in block 2L.
 * The FPGA's NAND_CTRL pairs them the same way. */

#define NAND_HALF 2048u

/* half h (0, 1) of logical page lp, as the chip's page address */
static uint32_t nand_row(uint32_t lp, uint32_t h)
{
	return ((lp >> 6) * 2u + h) * 64u + (lp & 63u);
}

/* hdr out, then n bytes in after it (full duplex: the bytes clocked in
 * during hdr are dropped) */
static int nand_xfer(const uint8_t *hdr, size_t hn, uint8_t *in, size_t n)
{
	struct spi_buf tx = {.buf = (void *)hdr, .len = hn};
	struct spi_buf rx[2] = {{.buf = NULL, .len = hn}, {.buf = in, .len = n}};
	struct spi_buf_set txs = {&tx, 1}, rxs = {rx, n ? 2 : 1};

	return spi_transceive_dt(&nand, &txs, &rxs);
}

/* page into the NAND's cache; the status byte (feature C0h) after OIP */
static int nand_load(uint32_t page)
{
	const uint8_t rd[4] = {0x13, (uint8_t)(page >> 16), (uint8_t)(page >> 8), (uint8_t)page};
	const uint8_t gf[2] = {0x0F, 0xC0};
	uint8_t st = 1;
	int64_t t0 = k_uptime_get();

	nand_xfer(rd, 4, NULL, 0);
	do {
		nand_xfer(gf, 2, &st, 1);
		if (k_uptime_get() - t0 > 2) {
			return -1;
		}
	} while (st & 1);
	return st;
}

static int nand_read_page(void *c, uint32_t page, uint8_t *buf)
{
	static const uint8_t rd[4] = {0x03, 0x00, 0x00, 0x00};   /* column 0, dummy */

	ARG_UNUSED(c);
	for (uint32_t h = 0; h < 2; h++) {
		int st = nand_load(nand_row(page, h));

		if (st < 0 || ((st >> 4) & 3) == 2) {   /* timeout, or ECC uncorrectable */
			return -1;
		}
		if (nand_xfer(rd, 4, buf + h * NAND_HALF, NAND_HALF) != 0) {
			return -1;
		}
	}
	return 0;
}

/* bad if either of the chip's blocks carries the factory mark (spare byte 0
 * of its page 0) */
static bool nand_block_bad(void *c, uint32_t block)
{
	static const uint8_t rd[4] = {0x03, 0x08, 0x00, 0x00};   /* column 2048 */

	ARG_UNUSED(c);
	for (uint32_t h = 0; h < 2; h++) {
		uint8_t m = 0;

		if (nand_load(nand_row(block * 64, h)) < 0) {
			return true;
		}
		nand_xfer(rd, 4, &m, 1);
		if (m != 0xFF) {
			return true;
		}
	}
	return false;
}

/* ---- NAND writes: console saves, only while the FPGA is off ---- */

/* hdr then n bytes out */
static int nand_out(const uint8_t *hdr, size_t hn, const uint8_t *out, size_t n)
{
	struct spi_buf tx[2] = {{.buf = (void *)hdr, .len = hn}, {.buf = (void *)out, .len = n}};
	struct spi_buf_set txs = {tx, n ? 2 : 1};

	return spi_write_dt(&nand, &txs);
}

/* the status byte once OIP clears (20 ms at most: an erase is <= 10 ms), or -1 */
static int nand_wait(void)
{
	const uint8_t gf[2] = {0x0F, 0xC0};
	uint8_t st = 1;
	int64_t t0 = k_uptime_get();

	do {
		nand_xfer(gf, 2, &st, 1);
		if (k_uptime_get() - t0 > 20) {
			return -1;
		}
	} while (st & 1);
	return st;
}

/* the block protection (status register A0h) is all set at power-up:
 * clear it, write enable */
static void nand_we(void)
{
	static const uint8_t unlock[3] = {0x1F, 0xA0, 0x00}, we[1] = {0x06};

	nand_out(unlock, 3, NULL, 0);
	nand_out(we, 1, NULL, 0);
}

static int nand_program(uint32_t page, uint16_t col, const uint8_t *buf, size_t n)
{
	const uint8_t load[3] = {0x02, (uint8_t)(col >> 8), (uint8_t)col};
	const uint8_t exec[4] = {0x10, (uint8_t)(page >> 16), (uint8_t)(page >> 8), (uint8_t)page};
	int st;

	nand_we();
	if (nand_out(load, 3, buf, n) != 0 || nand_out(exec, 4, NULL, 0) != 0) {
		return -1;
	}
	st = nand_wait();
	return st < 0 || (st & 0x08) ? -1 : 0;          /* P_FAIL */
}

static int nand_program_page(void *c, uint32_t page, const uint8_t *buf)
{
	ARG_UNUSED(c);
	for (uint32_t h = 0; h < 2; h++) {
		if (nand_program(nand_row(page, h), 0, buf + h * NAND_HALF, NAND_HALF) != 0) {
			return -1;
		}
	}
	return 0;
}

static int nand_erase_block(void *c, uint32_t block)
{
	ARG_UNUSED(c);
	for (uint32_t h = 0; h < 2; h++) {
		const uint32_t page = nand_row(block * 64, h);
		const uint8_t er[4] = {0xD8, (uint8_t)(page >> 16), (uint8_t)(page >> 8),
				       (uint8_t)page};
		int st;

		nand_we();
		if (nand_out(er, 4, NULL, 0) != 0) {
			return -1;
		}
		st = nand_wait();
		if (st < 0 || (st & 0x04)) {             /* E_FAIL */
			return -1;
		}
	}
	return 0;
}

/* the factory mark: spare byte 0 of page 0 to 00h, in both of the chip's
 * blocks */
static void nand_mark_bad(void *c, uint32_t block)
{
	static const uint8_t zero = 0x00;

	ARG_UNUSED(c);
	for (uint32_t h = 0; h < 2; h++) {
		nand_program(nand_row(block * 64, h), NAND_HALF, &zero, 1);
	}
}

/* ---- Gowin SSPI (w1esp/w1_gowin.c: UG704's sequence) ----
 * The bitstream sits in PSRAM until sspi_end(), then goes out in one
 * Write Data with CS held low. Clocks with CS high go out with a copy of
 * the device's SPI configuration that has no chip select. */
#include "w1_gowin.h"

static struct spi_config sspi_nocs;

static int g_xfer(void *c, const uint8_t *out, uint8_t *in, size_t n, bool hold)
{
	struct spi_config cfg = sspi.config;
	struct spi_buf tb = {.buf = (void *)out, .len = n}, rb = {.buf = in, .len = n};
	struct spi_buf_set ts = {&tb, 1}, rs = {&rb, 1};
	int r = 0;

	cfg.operation |= SPI_HOLD_ON_CS | SPI_LOCK_ON;
	if (n) {
		r = spi_transceive(sspi.bus, &cfg, out ? &ts : NULL, in ? &rs : NULL);
	}
	if (!hold) {
		spi_release(sspi.bus, &cfg);
	}
	return r;
}

static int g_idle(void *c, unsigned n)
{
	static const uint8_t ones[4] = {0xFF, 0xFF, 0xFF, 0xFF};
	struct spi_buf tb = {.buf = (void *)ones, .len = MIN((n + 7) / 8, sizeof(ones))};
	struct spi_buf_set ts = {&tb, 1};

	ARG_UNUSED(c);
	sspi_nocs = sspi.config;
	memset(&sspi_nocs.cs, 0, sizeof(sspi_nocs.cs));
	return spi_write(sspi.bus, &sspi_nocs, &ts);
}

static void g_sleep(void *c, uint32_t ms)
{
	ARG_UNUSED(c);
	k_msleep(ms);
}

static const struct w1_gowin_ops gowin_ops = {NULL, g_xfer, g_idle, g_sleep};

static int sspi_begin(void *c)
{
	ARG_UNUSED(c);
	bit_len = 0;
	if (!bit_buf) {
		bit_buf = shared_multi_heap_alloc(SMH_REG_ATTR_EXTERNAL, BIT_CAP);
	}
	return bit_buf ? 0 : -1;
}

static int sspi_write(void *c, const uint8_t *b, uint32_t n)
{
	ARG_UNUSED(c);
	if (bit_len + n > BIT_CAP) {
		return -1;
	}
	memcpy(bit_buf + bit_len, b, n);
	bit_len += n;
	return 0;
}

static int sspi_end(void *c, bool ok)
{
	struct w1_gowin g;
	int e;

	ARG_UNUSED(c);
	if (!ok) {
		return 0;               /* a bad image: nothing was sent */
	}
	e = w1_gowin_begin(&g, &gowin_ops);
	LOG_INF("FPGA id %08x, status %08x", g.id, g.status);
	if (e == 0) {
		for (uint32_t off = 0; e == 0 && off < bit_len; off += 4096) {
			e = w1_gowin_data(&g, bit_buf + off, MIN(bit_len - off, 4096u));
		}
		/* Always release CS and SPI_LOCK_ON once begin() succeeded */
		int end_e = w1_gowin_end(&g, e == 0);

		if (e == 0) {
			e = end_e;
		}
	}
	LOG_INF("bitstream: %u bytes over SSPI (%d)", bit_len, e);
	return e == 0 ? 0 : -1;
}

/* ---- UART1 ---- */

static void uart_isr(const struct device *dev, void *user)
{
	ARG_UNUSED(user);
	while (uart_irq_update(dev) && uart_irq_is_pending(dev)) {
		if (uart_irq_rx_ready(dev)) {
			uint8_t b[32];
			int n = uart_fifo_read(dev, b, sizeof(b));

			if (n > 0) {
				ring_buf_put(&rx_ring, b, n);
				k_sem_give(&rx_sem);
			}
		}
	}
}

/* §8 step 6: the ESP lets go of the bus, UART1 comes up */
static void bus_release(void *c)
{
	ARG_UNUSED(c);
	for (size_t i = 0; i < 5; i++) {        /* SCLK, MOSI, MISO, both CS */
		gpio_pin_configure_dt(&switched[i], GPIO_INPUT);
	}
	if (!uart_inited) {
		device_init(link_uart);
		uart_inited = true;
	} else {
		pinctrl_apply_state(PINCTRL_DT_DEV_CONFIG_GET(DT_PHANDLE(FPGA, link_uart)),
				    PINCTRL_STATE_DEFAULT);
	}
	ring_buf_reset(&rx_ring);
	uart_irq_callback_user_data_set(link_uart, uart_isr, NULL);
	uart_irq_rx_enable(link_uart);
	uart_up = true;
}

static void uart_write(void *c, const uint8_t *b, size_t n)
{
	ARG_UNUSED(c);
	if (!uart_up) {
		return;
	}
	while (n--) {
		uart_poll_out(link_uart, *b++);
	}
}

int hal_uart_read(uint8_t *b, size_t n, uint32_t wait_ms)
{
	uint32_t got = ring_buf_get(&rx_ring, b, n);

	if (got == 0) {
		k_sem_take(&rx_sem, K_MSEC(wait_ms));
		got = ring_buf_get(&rx_ring, b, n);
	}
	return (int)got;
}

void hal_wake(void)
{
	k_sem_give(&rx_sem);
}

/* ---- settings, messages, logging ---- */

static struct w1_slot_state *load_to;

static int slots_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	if (strcmp(name, "slots") == 0 && len == sizeof(*load_to) && load_to) {
		return read_cb(cb_arg, load_to, len) == len ? 0 : -EINVAL;
	}
	if (strcmp(name, "tz") == 0 && len == sizeof(hal_tz_min)) {
		return read_cb(cb_arg, &hal_tz_min, len) == len ? 0 : -EINVAL;
	}
	if (strcmp(name, "ui") == 0 && len == sizeof(ui_prefs)) {
		return read_cb(cb_arg, &ui_prefs, len) == len ? 0 : -EINVAL;
	}
	if (strcmp(name, "mag") == 0 && len == sizeof(magcal)) {
		return read_cb(cb_arg, &magcal, len) == len ? 0 : -EINVAL;
	}
	if (strcmp(name, "crown") == 0 && len == sizeof(crowncal)) {
		return read_cb(cb_arg, &crowncal, len) == len ? 0 : -EINVAL;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(w1, "w1", NULL, slots_set, NULL, NULL);

bool hal_load_slots(struct w1_slot_state *s)
{
	bool ok;

	load_to = s;
	ok = settings_subsys_init() == 0 && settings_load_subtree("w1") == 0;
	nvs_ready = ok;
	if (ui_prefs.bright_idx > 3) {
		ui_prefs.bright_idx = 3;
	}
	if (ui_prefs.face_style > 1) {
		ui_prefs.face_style = 0;
	}
	if (ui_prefs.crown_hold > 3) {
		ui_prefs.crown_hold = 0;
	}
	rtc_load();
	return ok;
}

void hal_get_ui_prefs(struct w1_ui_prefs *p)
{
	*p = ui_prefs;
}

void hal_set_ui_prefs(const struct w1_ui_prefs *p)
{
	ui_prefs = *p;
	if (nvs_ready) {
		settings_save_one("w1/ui", &ui_prefs, sizeof(ui_prefs));
	}
}

void hal_get_magcal(struct w1_magcal *m)
{
	*m = magcal;
}

void hal_set_magcal(const struct w1_magcal *m)
{
	magcal = *m;
	if (nvs_ready) {
		settings_save_one("w1/mag", &magcal, sizeof(magcal));
	}
}

void hal_get_crowncal(struct w1_crown_cal *k)
{
	*k = crowncal;
}

void hal_set_crowncal(const struct w1_crown_cal *k)
{
	crowncal = *k;
	if (nvs_ready) {
		settings_save_one("w1/crown", &crowncal, sizeof(crowncal));
	}
}

static void save_slots(void *c, const struct w1_slot_state *s)
{
	ARG_UNUSED(c);
	settings_save_one("w1/slots", s, sizeof(*s));
}

static uint8_t message(void *c, uint8_t type, const uint8_t *p, uint16_t len)
{
	ARG_UNUSED(c);
	switch (type) {
	case W1_LOG:
		LOG_INF("fpga: %.*s", (int)len, (const char *)p);
		phone_from_fpga(type, p, len);          /* the portable watch's console */
		return W1_ACK_OK;
	case W1_NOTIFY_ACTION:
	case W1_MUSIC:
	case W1_FIND_PHONE:
		return phone_from_fpga(type, p, len);
	case W1_HAPTIC:
		if (len < 2 || p[0] < 1 || p[0] > 123) {
			return W1_ACK_UNKNOWN;
		}
		if (p[1] == W1_HAPTIC_STOP_REPEAT) {
			haptics_stop();
		} else {
			haptics_play(p[0], p[1]);
		}
		return W1_ACK_OK;
	case W1_BACKLIGHT:
		/* the panel's brightness register: out of the ESP32's reach
		 * while the FPGA drives the panel; logged until Lite mode */
		LOG_INF("BACKLIGHT %u", len ? p[0] : 0);
		return W1_ACK_OK;
	default:
		return W1_ACK_UNKNOWN;
	}
}

static void state(void *c, enum w1_state s, const char *why)
{
	ARG_UNUSED(c);
	LOG_INF("FPGA %s (%s)", w1_esp_state_name(s), why);
	/* the display is the ESP32's only while the FPGA is off (§11) */
	lite_set_active(s == W1_OFF);
}

static void log_(void *c, const char *m)
{
	ARG_UNUSED(c);
	LOG_WRN("%s", m);
}

const struct w1_esp_hal hal = {
	.now_ms = now_ms, .sleep_ms = sleep_ms, .unix_ms = unix_ms, .tz_offset_min = tz_offset_min,
	.fpga_power = fpga_power, .fpga_reconfig = fpga_reconfig, .fpga_done = fpga_done,
	.nand_read_page = nand_read_page, .nand_block_bad = nand_block_bad,
	.nand_program_page = nand_program_page, .nand_erase_block = nand_erase_block,
	.nand_mark_bad = nand_mark_bad,
	.sspi_begin = sspi_begin, .sspi_write = sspi_write, .sspi_end = sspi_end,
	.bus_release = bus_release, .uart_write = uart_write, .save_slots = save_slots,
	.message = message, .state = state, .log = log_,
};
