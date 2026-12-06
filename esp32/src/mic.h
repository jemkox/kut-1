/*
 * mic.h — the watch's microphones (mic.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef MIC_H
#define MIC_H

#include <stddef.h>
#include <stdint.h>

/* record 16 kHz 16-bit mono into out until max samples or mic_stop();
 * blocking. 0, or a negative error (-ENODEV: no microphones) */
int mic_record(int16_t *out, size_t max, size_t *n);
/* from another thread: end the recording (the button let go) */
void mic_stop(void);

#endif
