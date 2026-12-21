/*
 * audio.c — Speaker playback driver for MAX98357A + Soberton SP-1308.
 * Streams 16 kHz mono PCM through w1esp/w1_audio.c (380 Hz Butterworth HPF +
 * soft-knee peak limiter) onto I2S0 TX (IO46), gating AMP_EN (TCA6416A P1_1)
 * on only while audio plays so idle power is <1 uA.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <errno.h>
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>

#include "audio.h"
#include "w1_audio.h"

LOG_MODULE_REGISTER(w1_audio_drv, LOG_LEVEL_INF);

#define AUDIO_RATE 16000u
static struct w1_audio_dsp dsp;

#if DT_NODE_HAS_STATUS(DT_NODELABEL(i2s0), okay) && defined(CONFIG_I2S)
#include <zephyr/drivers/i2s.h>

#define FRAMES 320                               /* 20 ms per I2S block */
#define BLOCK  (FRAMES * 2 * sizeof(int16_t))    /* 16-bit stereo I2S frame */
K_MEM_SLAB_DEFINE_STATIC(tx_slab, BLOCK, 4, 4);

static void amp_enable(bool on)
{
#if DT_NODE_HAS_STATUS_OKAY(DT_NODELABEL(w1_exp))
	const struct device *exp = DEVICE_DT_GET(DT_NODELABEL(w1_exp));

	if (device_is_ready(exp)) {
		/* P1_1 = pin 9 on TCA6416A (AMP_EN) */
		gpio_pin_configure(exp, 9, on ? GPIO_OUTPUT_ACTIVE : GPIO_OUTPUT_INACTIVE);
	}
#else
	ARG_UNUSED(on);
#endif
}

int audio_play_tone(uint16_t freq_hz, uint16_t duration_ms)
{
	const struct device *dev = DEVICE_DT_GET(DT_NODELABEL(i2s0));
	struct i2s_config cfg = {
		.word_size = 16,
		.channels = 2,
		.format = I2S_FMT_DATA_FORMAT_I2S,
		.options = I2S_OPT_BIT_CLK_MASTER | I2S_OPT_FRAME_CLK_MASTER,
		.frame_clk_freq = AUDIO_RATE,
		.mem_slab = &tx_slab,
		.block_size = BLOCK,
		.timeout = 200,
	};
	int16_t mono[FRAMES];
	size_t total = ((size_t)duration_ms * AUDIO_RATE) / 1000u;
	int r;

	if (!device_is_ready(dev) || total == 0) {
		return -ENODEV;
	}
	r = i2s_configure(dev, I2S_DIR_TX, &cfg);
	if (r != 0) {
		LOG_ERR("I2S TX configure failed (%d)", r);
		return r;
	}
	w1_audio_reset(&dsp);
	amp_enable(true);

	bool started = false;

	for (size_t done = 0; done < total; done += FRAMES) {
		void *blk = NULL;
		size_t n = (total - done) < FRAMES ? (total - done) : FRAMES;

		if (k_mem_slab_alloc(&tx_slab, &blk, K_MSEC(100)) != 0) {
			r = -ENOMEM;
			break;
		}
		w1_audio_gen_tone(&dsp, mono, n, (float)freq_hz, 0.85f);
		w1_audio_process(&dsp, mono, n);

		int16_t *st = blk;

		for (size_t i = 0; i < FRAMES; i++) {
			int16_t s = i < n ? mono[i] : 0;

			st[2 * i] = s;
			st[2 * i + 1] = s;
		}
		r = i2s_write(dev, blk, BLOCK);
		if (r != 0) {
			k_mem_slab_free(&tx_slab, blk);
			break;
		}
		if (!started) {
			r = i2s_trigger(dev, I2S_DIR_TX, I2S_TRIGGER_START);
			if (r != 0) {
				break;
			}
			started = true;
		}
	}
	if (started) {
		(void)i2s_trigger(dev, I2S_DIR_TX, I2S_TRIGGER_DRAIN);
		/* I2S_TRIGGER_DRAIN is non-blocking in Zephyr: wait for queued DMA blocks to finish before disabling amp */
		k_msleep(duration_ms + 30);
	}
	amp_enable(false);
	return r;
}
#else
int audio_play_tone(uint16_t freq_hz, uint16_t duration_ms)
{
	ARG_UNUSED(freq_hz);
	ARG_UNUSED(duration_ms);
	return -ENODEV;
}
#endif

void audio_init(void)
{
	(void)w1_audio_init(&dsp, AUDIO_RATE, W1_AUDIO_DEFAULT_HPF_HZ);
	w1_audio_set_volume(&dsp, 0.75f);
}

void audio_set_volume(float vol)
{
	w1_audio_set_volume(&dsp, vol);
}

void audio_chime(enum w1_chime kind)
{
	switch (kind) {
	case W1_CHIME_NOTIFY:
		(void)audio_play_tone(1318, 60); /* E6 */
		(void)audio_play_tone(1760, 80); /* A6 */
		break;
	case W1_CHIME_CALL:
		(void)audio_play_tone(1568, 90); /* G6 */
		(void)audio_play_tone(2093, 120); /* C7 */
		break;
	case W1_CHIME_FIND:
		(void)audio_play_tone(2400, 180);
		break;
	}
}

static int cmd_audio_tone(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	uint16_t hz = (uint16_t)strtoul(argv[1], NULL, 10);
	uint16_t ms = (uint16_t)strtoul(argv[2], NULL, 10);
	int r = audio_play_tone(hz, ms);

	if (r != 0) {
		shell_error(sh, "tone failed (%d)", r);
		return r;
	}
	shell_print(sh, "played %u Hz for %u ms", hz, ms);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(audio_cmds,
	SHELL_CMD_ARG(tone, NULL, "tone <hz> <ms>: play HPF+limited test tone", cmd_audio_tone, 3, 0),
	SHELL_SUBCMD_SET_END
);
SHELL_CMD_REGISTER(audio, &audio_cmds, "KUT-1 speaker audio", NULL);
