/*
 * amoled_probe.c — which controller the Waveshare board's AMOLED has. The
 * ESP32-S3-Touch-AMOLED-1.43 ships with an SH8601 or a CO5300; Waveshare's
 * demo (read_lcd_id_bsp.c) tells them apart by reading register 0xDA
 * bit-banged on the QSPI pins: 0x86 is the SH8601, anything else the
 * CO5300. This does the same before the SPI driver takes the pins
 * (PRE_KERNEL_1; SPI3's pinctrl is applied after it), and amoled_disp.c
 * picks the init sequence and column offset from the answer.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/init.h>
#include <zephyr/devicetree.h>
#include <esp_rom_gpio.h>
#include <esp_rom_sys.h>
#include <soc/gpio_sig_map.h>
#include <hal/gpio_ll.h>

#include "amoled_probe.h"

static int probe_id = -1;

#if DT_PROP(DT_NODELABEL(w1_amoled), probe_id)

enum { P_CS = 9, P_CLK = 10, P_D0 = 11, P_D1 = 12, P_D2 = 13, P_D3 = 14, P_RST = 21 };

static void out(uint32_t pin, uint32_t level)
{
	gpio_ll_set_level(&GPIO, pin, level);
}

static void send8(uint8_t v)
{
	for (int i = 0; i < 8; i++, v <<= 1) {
		out(P_D0, (v & 0x80) != 0);
		out(P_CLK, 0);
		esp_rom_delay_us(1);
		out(P_CLK, 1);
		esp_rom_delay_us(1);
	}
}

static uint8_t read8(void)
{
	uint8_t v = 0;

	gpio_ll_output_disable(&GPIO, P_D0);
	for (int i = 0; i < 8; i++) {
		out(P_CLK, 0);
		esp_rom_delay_us(1);
		v = (uint8_t)((v << 1) | gpio_ll_get_level(&GPIO, P_D0));
		out(P_CLK, 1);
		esp_rom_delay_us(1);
	}
	gpio_ll_output_enable(&GPIO, P_D0);
	return v;
}

static uint8_t read_reg(uint8_t reg)
{
	uint8_t v;

	out(P_CS, 0);
	send8(0x03);
	send8(0x00);
	send8(reg);
	send8(0x00);
	v = read8();
	out(P_CS, 1);
	esp_rom_delay_us(10);
	return v;
}

static void reset_panel(void)
{
	out(P_RST, 0);
	esp_rom_delay_us(120000);
	out(P_RST, 1);
	esp_rom_delay_us(120000);
}

static int amoled_probe(void)
{
	static const uint8_t pins[] = {P_CS, P_CLK, P_D0, P_D1, P_D2, P_D3, P_RST};

	for (size_t i = 0; i < sizeof(pins); i++) {
		gpio_ll_func_sel(&GPIO, pins[i], PIN_FUNC_GPIO);
		esp_rom_gpio_connect_out_signal(pins[i], SIG_GPIO_OUT_IDX, false, false);
		gpio_ll_input_enable(&GPIO, pins[i]);
		gpio_ll_pullup_en(&GPIO, pins[i]);
		out(pins[i], pins[i] == P_CS || pins[i] == P_RST || pins[i] == P_CLK);
		gpio_ll_output_enable(&GPIO, pins[i]);
	}
	esp_rom_delay_us(120000);
	reset_panel();
	probe_id = read_reg(0xDA);
	return 0;
}

SYS_INIT(amoled_probe, PRE_KERNEL_1, 0);

int w1_amoled_bb_read(uint8_t reg, int line, uint8_t *v, int n)
{
	static const uint8_t pins[] = {P_CS, P_CLK, P_D0, P_D1, P_D2, P_D3};
	const uint32_t in = line ? P_D1 : P_D0;

	for (size_t i = 0; i < sizeof(pins); i++) {
		gpio_ll_func_sel(&GPIO, pins[i], PIN_FUNC_GPIO);
		esp_rom_gpio_connect_out_signal(pins[i], SIG_GPIO_OUT_IDX, false, false);
		gpio_ll_input_enable(&GPIO, pins[i]);
		out(pins[i], pins[i] == P_CS || pins[i] == P_CLK);
		gpio_ll_output_enable(&GPIO, pins[i]);
	}
	out(P_CS, 0);
	send8(0x03);
	send8(0x00);
	send8(reg);
	send8(0x00);
	gpio_ll_output_disable(&GPIO, in);
	for (int k = 0; k < n; k++) {
		uint8_t b = 0;

		for (int i = 0; i < 8; i++) {
			out(P_CLK, 0);
			esp_rom_delay_us(1);
			b = (uint8_t)((b << 1) | gpio_ll_get_level(&GPIO, in));
			out(P_CLK, 1);
			esp_rom_delay_us(1);
		}
		v[k] = b;
	}
	gpio_ll_output_enable(&GPIO, in);
	out(P_CS, 1);
	return 0;
}
#else
int w1_amoled_bb_read(uint8_t reg, int line, uint8_t *v, int n)
{
	ARG_UNUSED(reg);
	ARG_UNUSED(line);
	ARG_UNUSED(v);
	ARG_UNUSED(n);
	return -ENOTSUP;
}
#endif

int w1_amoled_probe_id(void)
{
	return probe_id;
}
