/*
 * audio.h — Speaker playback driver (MAX98357A on I2S0 TX IO46 + AMP_EN on
 * TCA6416A P1_1) driving the Soberton SP-1308 micro-speaker through
 * w1esp/w1_audio.c (380 Hz Butterworth HPF + soft-knee peak limiter).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef AUDIO_H
#define AUDIO_H

#include <stdint.h>

enum w1_chime {
	W1_CHIME_NOTIFY, /* brief two-tone notification ping */
	W1_CHIME_CALL,   /* higher-attention double chime */
	W1_CHIME_FIND,   /* loud 2.4 kHz find-watch beep */
};

void audio_init(void);
void audio_set_volume(float vol);
void audio_chime(enum w1_chime kind);
int audio_play_tone(uint16_t freq_hz, uint16_t duration_ms);

#endif
