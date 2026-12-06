/*
 * w1_voice.c — speech from the watch to the brothers on the PC (w1_voice.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <string.h>
#include "w1_voice.h"

size_t w1_voice_mono(const int32_t *frames, size_t n, int16_t *out)
{
	for (size_t i = 0; i < n; i++) {
		int32_t s = (frames[2 * i] >> 17) + (frames[2 * i + 1] >> 17);

		out[i] = (int16_t)s;              /* each >> 17 is half of the top 16 bits */
	}
	return n;
}

/* G.711 mu-law */
uint8_t w1_ulaw(int16_t s)
{
	int sign = s < 0 ? 0x80 : 0, exp = 7;
	int32_t m = s < 0 ? -(int32_t)s : s;

	if (m > 32635) {
		m = 32635;
	}
	m += 0x84;
	while (exp > 0 && !(m & (0x4000 >> (7 - exp)))) {
		exp--;
	}
	return (uint8_t)~(sign | (exp << 4) | ((m >> (exp + 3)) & 0x0F));
}

int16_t w1_ulaw_decode(uint8_t u)
{
	int t;

	u = (uint8_t)~u;
	t = (((u & 0x0F) << 3) + 0x84) << ((u >> 4) & 7);
	return (int16_t)(u & 0x80 ? 0x84 - t : t - 0x84);
}

static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

size_t w1_voice_req_size(size_t n)
{
	return (n + 2) / 3 * 4 + 512;
}

static bool plain(const char *s)
{
	return s && !strpbrk(s, "\"\\");
}

size_t w1_voice_request(char *out, size_t cap, const char *url, const char *token, const char *id,
			const int16_t *pcm, size_t n, const char *text)
{
	int k;
	size_t o;

	if (!plain(url) || !plain(token) || !plain(id) || (!pcm && !plain(text))) {
		return 0;
	}
	/* the body is a JSON string inside the request's JSON: its quotes escaped */
	k = snprintf(out, cap,
		     "{\"t\":\"http\",\"id\":\"%s\",\"url\":\"%s/chat\",\"method\":\"POST\","
		     "\"headers\":{\"Authorization\":\"Bearer %s\",\"Content-Type\":\"application/json\"},"
		     "\"body\":\"{\\\"who\\\":\\\"watch\\\",",
		     id, url, token);
	if (k < 0 || (size_t)k >= cap) {
		return 0;
	}
	o = (size_t)k;
	if (!pcm) {
		k = snprintf(out + o, cap - o, "\\\"text\\\":\\\"%s\\\"}\"}\n", text);
		return k < 0 || (size_t)k >= cap - o ? 0 : o + (size_t)k;
	}
	k = snprintf(out + o, cap - o, "\\\"rate\\\":%d,\\\"ulaw\\\":\\\"", W1_VOICE_RATE);
	if (k < 0 || (size_t)k >= cap - o || cap - o - (size_t)k < (n + 2) / 3 * 4 + 8) {
		return 0;
	}
	o += (size_t)k;
	for (size_t i = 0; i < n; i += 3) {
		uint32_t v = (uint32_t)w1_ulaw(pcm[i]) << 16;

		v |= i + 1 < n ? (uint32_t)w1_ulaw(pcm[i + 1]) << 8 : 0;
		v |= i + 2 < n ? (uint32_t)w1_ulaw(pcm[i + 2]) : 0;
		out[o++] = B64[(v >> 18) & 63];
		out[o++] = B64[(v >> 12) & 63];
		out[o++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
		out[o++] = i + 2 < n ? B64[v & 63] : '=';
	}
	memcpy(out + o, "\\\"}\"}\n", 7);
	return o + 6;
}

size_t w1_voice_call(char *out, size_t cap, const char *url, const char *token, const char *id,
		     const char *path, const char *body)
{
	int k;

	if (!plain(url) || !plain(token) || !plain(id) || !plain(path)) {
		return 0;
	}
	if (body) {
		/* a body of plain JSON, its quotes escaped for the outer string */
		char esc[256];
		size_t e = 0;

		for (const char *p = body; *p && e < sizeof(esc) - 2; p++) {
			if (*p == '"' || *p == '\\') {
				esc[e++] = '\\';
			}
			esc[e++] = *p;
		}
		esc[e] = 0;
		k = snprintf(out, cap,
			     "{\"t\":\"http\",\"id\":\"%s\",\"url\":\"%s%s\",\"method\":\"POST\","
			     "\"headers\":{\"Authorization\":\"Bearer %s\",\"Content-Type\":\"application/json\"},"
			     "\"body\":\"%s\"}\n", id, url, path, token, esc);
	} else {
		k = snprintf(out, cap,
			     "{\"t\":\"http\",\"id\":\"%s\",\"url\":\"%s%s\","
			     "\"headers\":{\"Authorization\":\"Bearer %s\"}}\n", id, url, path, token);
	}
	return k < 0 || (size_t)k >= cap ? 0 : (size_t)k;
}

/* a string field's value, JSON escapes undone (\uXXXX as UTF-8); false if absent */
static bool jstr(const char *j, const char *key, char *o, size_t cap)
{
	char pat[32];
	const char *p;
	size_t n = 0;

	snprintf(pat, sizeof(pat), "\"%s\"", key);
	p = strstr(j, pat);
	if (!p) {
		return false;
	}
	p += strlen(pat);
	while (*p == ' ' || *p == ':') {
		p++;
	}
	if (*p != '"') {
		return false;
	}
	for (p++; *p && *p != '"'; p++) {
		unsigned c = (unsigned char)*p;

		if (c == '\\' && p[1]) {
			p++;
			c = (unsigned char)*p;
			if (c == 'n') {
				c = '\n';
			} else if (c == 't') {
				c = ' ';
			} else if (c == 'u' && p[1] && p[2] && p[3] && p[4]) {
				unsigned v = 0;

				for (int i = 1; i <= 4; i++) {
					char h = p[i];

					v = v * 16 + (unsigned)(h <= '9' ? h - '0' : (h | 0x20) - 'a' + 10);
				}
				p += 4;
				if (v >= 0x800 && n + 3 < cap) {
					o[n++] = (char)(0xE0 | (v >> 12));
					o[n++] = (char)(0x80 | ((v >> 6) & 0x3F));
					c = 0x80 | (v & 0x3F);
				} else if (v >= 0x80 && n + 2 < cap) {
					o[n++] = (char)(0xC0 | (v >> 6));
					c = 0x80 | (v & 0x3F);
				} else {
					c = v;
				}
			}
		}
		if (n + 1 < cap) {
			o[n++] = (char)c;
		}
	}
	o[n] = 0;
	return true;
}

bool w1_voice_parse(const char *resp, struct w1_voice_reply *r)
{
	const char *p;

	memset(r, 0, sizeof(*r));
	jstr(resp, "heard", r->heard, sizeof(r->heard));
	jstr(resp, "state", r->state, sizeof(r->state));
	p = strstr(resp, "\"job\"");
	if (p) {
		p += 5;
		while (*p == ' ' || *p == ':') {
			p++;
		}
		while (*p >= '0' && *p <= '9') {
			r->job = r->job * 10 + (*p++ - '0');
		}
	}
	p = strstr(resp, "\"id\"");                 /* /task/N answers carry the job as "id" */
	if (!r->job && p && r->state[0]) {
		for (p += 4; *p == ' ' || *p == ':'; p++) {
		}
		while (*p >= '0' && *p <= '9') {
			r->job = r->job * 10 + (*p++ - '0');
		}
	}
	return jstr(resp, "reply", r->reply, sizeof(r->reply)) || r->state[0];
}
