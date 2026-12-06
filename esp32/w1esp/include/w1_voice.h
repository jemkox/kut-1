/*
 * w1_voice.h — speech from the watch to the brothers on the PC
 * (docs/watch1/AGENT.md), plain C, tested on the PC (tests/esp32).
 *
 * The watch records while the button is held; the samples go to the PC's
 * gateway as one Gadgetbridge web request (its Bangle.js protocol: the watch
 * sends {"t":"http",...}, the phone makes the request and sends back
 * GB({"t":"http","id":...,"resp":"..."})). The gateway's answer is JSON:
 * {"reply": text, "job": n or null, "heard": what was said}.
 *
 * Speech travels as 8-bit G.711 mu-law at 16 kHz, mono (16 KB a second, 21
 * after base64): half of 16-bit PCM over BLE, and enough for speech.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_VOICE_H
#define W1_VOICE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define W1_VOICE_RATE 16000

/* stereo I2S frames from the two ICS-43434 microphones (left, right; 24-bit
 * samples in the top of each 32-bit slot) to 16-bit mono, the pair
 * averaged; returns n */
size_t w1_voice_mono(const int32_t *frames, size_t n, int16_t *out);

uint8_t w1_ulaw(int16_t s);
int16_t w1_ulaw_decode(uint8_t u);

/* bytes needed for the request line of n samples (with its \n and NUL) */
size_t w1_voice_req_size(size_t n);

/* the Gadgetbridge request line: POST URL/chat with the speech as mu-law,
 * or (pcm NULL) with text instead; id names the request in the answer.
 * Returns the length (without the NUL), or 0 if cap is too small or a
 * string has a quote or backslash in it. */
size_t w1_voice_request(char *out, size_t cap, const char *url, const char *token, const char *id,
			const int16_t *pcm, size_t n, const char *text);

/* a GET or POST of the gateway's other endpoints (/task/N, /summary) */
size_t w1_voice_call(char *out, size_t cap, const char *url, const char *token, const char *id,
		     const char *path, const char *body);

struct w1_voice_reply {
	char reply[400], heard[200], state[12];
	int32_t job;                       /* 0: none */
};

/* the gateway's JSON answer (the "resp" of the phone's message); false if
 * it is not one */
bool w1_voice_parse(const char *resp, struct w1_voice_reply *r);

#endif
