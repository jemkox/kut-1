/*
 * mic.c — the two ICS-43434 microphones on the ESP32-S3's I2S0 (contract
 * §7.5): the ESP32 drives the bit clock and word select, both microphones
 * share I2S_DIN as the left and right slots. 16 kHz, 32-bit slots, the pair
 * averaged to 16-bit mono (w1_voice_mono). The microphones power down when
 * the clocks stop, so they cost nothing between recordings.
 *
 * Not tried on hardware: no board with the microphones exists yet.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/logging/log.h>
#include "i2s_bus.h"
#include "mic.h"
#include "w1_voice.h"

LOG_MODULE_REGISTER(w1_mic, LOG_LEVEL_INF);

#if DT_NODE_HAS_STATUS(DT_NODELABEL(i2s0), okay) && defined(CONFIG_I2S)
#include <zephyr/drivers/i2s.h>

#define FRAMES  320                              /* 20 ms a block */
#define BLOCK   (FRAMES * 2 * sizeof(int32_t))
K_MEM_SLAB_DEFINE_STATIC(rx_slab, BLOCK, 4, 4);

static atomic_t stop;

int mic_record(int16_t *out, size_t max, size_t *n)
{
	const struct device *dev = DEVICE_DT_GET(DT_NODELABEL(i2s0));
	struct i2s_config cfg = {
		.word_size = 32,
		.channels = 2,
		.format = I2S_FMT_DATA_FORMAT_I2S,
		.options = I2S_OPT_BIT_CLK_MASTER | I2S_OPT_FRAME_CLK_MASTER,
		.frame_clk_freq = W1_VOICE_RATE,
		.mem_slab = &rx_slab,
		.block_size = BLOCK,
		.timeout = 200,
	};
	int r;

	*n = 0;
	if (!device_is_ready(dev)) {
		return -ENODEV;
	}
	w1_i2s_bus_acquire(false);
	r = i2s_configure(dev, I2S_DIR_RX, &cfg);
	if (r == 0) {
		r = i2s_trigger(dev, I2S_DIR_RX, I2S_TRIGGER_START);
	}
	if (r != 0) {
		LOG_ERR("I2S would not start (%d)", r);
		w1_i2s_bus_release();
		return r;
	}
	atomic_set(&stop, 0);
	while (*n + FRAMES <= max && !atomic_get(&stop)) {
		void *blk;
		size_t sz;

		r = i2s_read(dev, &blk, &sz);
		if (r != 0) {
			LOG_ERR("I2S read failed (%d)", r);
			break;
		}
		*n += w1_voice_mono(blk, sz / (2 * sizeof(int32_t)), out + *n);
		k_mem_slab_free(&rx_slab, blk);
	}
	i2s_trigger(dev, I2S_DIR_RX, I2S_TRIGGER_DROP);   /* clocks off: the microphones sleep */
	w1_i2s_bus_release();
	return r;
}

void mic_stop(void)
{
	atomic_set(&stop, 1);
}

#else

int mic_record(int16_t *out, size_t max, size_t *n)
{
	ARG_UNUSED(out);
	ARG_UNUSED(max);
	*n = 0;
	return -ENODEV;                                   /* a board without the microphones */
}

void mic_stop(void)
{
}

#endif
