/*
 * voice.h — the watch's voice: offline commands and the two brothers on
 * the PC (voice.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef VOICE_H
#define VOICE_H

#include "w1_gb.h"

/* the phone's answer to one of the watch's web requests */
void voice_http(const struct w1_gb_msg *m);

#endif
