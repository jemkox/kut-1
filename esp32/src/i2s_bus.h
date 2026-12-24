/*
 * i2s_bus.h — Shared I2S0 arbitration & ESP32-S3 clock pinmux switching
 * between audio.c (MAX98357A speaker TX) and mic.c (ICS-43434 microphones RX).
 *
 * On ESP32-S3, I2S0 TX (I2S0O_BCK/WS) and RX (I2S0I_BCK/WS) are independent
 * clock generators sharing physical pins GPIO17 (I2S_BCLK) and GPIO18 (I2S_WS).
 * Route the active direction's clock signals onto GPIO17/18 under a mutex so
 * neither TX nor RX ever starves the other of bit/word clocks.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_I2S_BUS_H
#define W1_I2S_BUS_H

#include <stdbool.h>
#include <zephyr/kernel.h>

#ifdef CONFIG_SOC_SERIES_ESP32S3
#include <esp_rom_gpio.h>
#include <soc/gpio_sig_map.h>
#endif

/* one lock for both files (audio.c defines it): a static in this header would
 * give audio.c and mic.c a lock each, which locks nothing */
extern struct k_mutex w1_i2s_bus_lock;

static inline void w1_i2s_bus_acquire(bool tx)
{
	k_mutex_lock(&w1_i2s_bus_lock, K_FOREVER);
#ifdef CONFIG_SOC_SERIES_ESP32S3
	esp_rom_gpio_connect_out_signal(17, tx ? I2S0O_BCK_OUT_IDX : I2S0I_BCK_OUT_IDX,
					false, false);
	esp_rom_gpio_connect_out_signal(18, tx ? I2S0O_WS_OUT_IDX : I2S0I_WS_OUT_IDX,
					false, false);
#else
	ARG_UNUSED(tx);
#endif
}

static inline void w1_i2s_bus_release(void)
{
	k_mutex_unlock(&w1_i2s_bus_lock);
}

#endif
