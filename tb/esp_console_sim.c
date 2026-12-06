/*
 * esp_console_sim.c — the ESP32's side of console mode (contract §13.2) for
 * the GBC console bench (tb/gbc_console_tb.sv, through tb/esp_console_dpi.sv):
 * the real link engine (common/w1link), and a script around it.
 *   1. the shell's HELLO (stage 2, image GBC1): HELLO_RSP (console slot),
 *      CONSOLE_START {asset at +asset_at, +asset_len bytes, the save's size},
 *      then the save from +save_in in SAVE_CHUNKs
 *   2. +press_ms=T: BUTTONS with A pressed at T ms, released 200 ms later
 *   3. at +down_ms=T: PWR_DOWN_REQ (exit console); the SAVE_CHUNKs that come
 *      back go to +save_out; PWR_DOWN_ACK ends the run
 * Time is the bench's clock count (75 MHz).
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "w1link.h"
#include "w1proto.h"

static struct {
	struct w1link l;
	uint8_t txq[8192];
	unsigned tx_h, tx_t;
	uint32_t ms;
	uint32_t asset_at, asset_len, down_ms, press_ms;
	uint8_t save_in[0x20000 + 64];
	uint32_t save_in_len, save_sent;
	uint8_t save_out[0x20000 + 64];
	uint32_t save_out_len;
	char save_out_f[256];
	bool hello, started, down_sent, acked, pressed, released;
	int errors, heartbeats;
} S;

static void w(void *c, const uint8_t *b, size_t n)
{
	(void)c;
	while (n--) { S.txq[S.tx_t] = *b++; S.tx_t = (S.tx_t + 1) % sizeof S.txq; }
}

static uint8_t deliver(void *c, uint8_t type, const uint8_t *p, uint16_t len)
{
	(void)c;
	switch (type) {
	case W1_HELLO:
		if (len < W1_HELLO_LEN || p[0] != W1_STAGE_APP || w1_get32(p + 5) != W1_ID('G', 'B', 'C', '1')) {
			printf("#ESPC bad HELLO\n"); S.errors++;
		} else if (!S.hello) {
			printf("#ESPC HELLO from GBC1 at %u ms\n", S.ms);
		}
		S.hello = true;
		return W1_ACK_OK;
	case W1_HEARTBEAT:
		S.heartbeats++;
		return W1_ACK_OK;
	case W1_SAVE_CHUNK: {
		uint32_t off = w1_get32(p);
		if (off + len - 5 <= sizeof S.save_out) {
			memcpy(S.save_out + off, p + 5, len - 5);
			if (off + len - 5 > S.save_out_len) S.save_out_len = off + len - 5;
		}
		return W1_ACK_OK;
	}
	case W1_PWR_DOWN_ACK:
		printf("#ESPC PWR_DOWN_ACK at %u ms, save %u bytes\n", S.ms, S.save_out_len);
		if (S.save_out_f[0]) {
			FILE *f = fopen(S.save_out_f, "wb");
			if (f) { fwrite(S.save_out, 1, S.save_out_len, f); fclose(f); }
		}
		S.acked = true;
		return W1_ACK_OK;
	case W1_ERROR:
		printf("#ESPC ERROR %u from the shell\n", len ? p[0] : 0); S.errors++;
		return W1_ACK_OK;
	default:
		return W1_ACK_UNKNOWN;
	}
}

static const struct w1link_ops ops = {w, deliver, NULL};

void esp_con_init(const char *save_in, const char *save_out, int asset_at, int asset_len,
		  int down_ms, int press_ms)
{
	memset(&S, 0, sizeof S);
	w1link_init(&S.l, &ops, NULL);
	S.asset_at = (uint32_t)asset_at; S.asset_len = (uint32_t)asset_len;
	S.down_ms = (uint32_t)down_ms; S.press_ms = (uint32_t)press_ms;
	if (save_in && save_in[0]) {
		FILE *f = fopen(save_in, "rb");
		if (f) { S.save_in_len = (uint32_t)fread(S.save_in, 1, sizeof S.save_in, f); fclose(f); }
	}
	if (save_out) snprintf(S.save_out_f, sizeof S.save_out_f, "%s", save_out);
}

void esp_con_tick(long long cyc)
{
	S.ms = (uint32_t)(cyc / 75000);
	w1link_poll(&S.l, S.ms);
	if (S.hello && !S.started) {
		uint8_t r[W1_HELLO_RSP_LEN] = {0}, c[12];
		r[0] = W1_SLOT_CONSOLE; w1_put32(r + 1, 0x00010000u);
		w1_put64(r + 5, 1794580025000ull); r[13] = 0; r[14] = W1_PROTO_VERSION;
		w1_put32(c, S.asset_at); w1_put32(c + 4, S.asset_len); w1_put32(c + 8, S.save_in_len);
		if (w1link_send(&S.l, W1_HELLO_RSP, r, sizeof r, S.ms) == 0 &&
		    w1link_send(&S.l, W1_CONSOLE_START, c, sizeof c, S.ms) == 0) {
			S.started = true;
			printf("#ESPC CONSOLE_START at %u ms (asset %u bytes, save %u bytes)\n", S.ms, S.asset_len, S.save_in_len);
		}
	}
	while (S.started && S.save_sent < S.save_in_len) {
		uint8_t ch[5 + 248];
		uint32_t n = S.save_in_len - S.save_sent > 248 ? 248 : S.save_in_len - S.save_sent;
		w1_put32(ch, S.save_sent); ch[4] = S.save_sent + n == S.save_in_len;
		memcpy(ch + 5, S.save_in + S.save_sent, n);
		if (w1link_send(&S.l, W1_SAVE_CHUNK, ch, (uint16_t)(5 + n), S.ms) != 0) break;
		S.save_sent += n;
	}
	if (S.started && S.press_ms && !S.pressed && S.ms >= S.press_ms) {
		uint8_t b[3] = {0x10, 0, 1};                    /* A, from the touch overlay */
		if (w1link_send(&S.l, W1_BUTTONS, b, 3, S.ms) == 0) S.pressed = true;
	}
	if (S.pressed && !S.released && S.ms >= S.press_ms + 200) {
		uint8_t b[3] = {0, 0, 1};
		if (w1link_send(&S.l, W1_BUTTONS, b, 3, S.ms) == 0) S.released = true;
	}
	if (S.started && S.down_ms && !S.down_sent && S.ms >= S.down_ms) {
		uint8_t d[W1_PWR_DOWN_REQ_LEN] = {W1_PWR_EXIT_CONSOLE, 0xD0, 0x07};
		if (w1link_send(&S.l, W1_PWR_DOWN_REQ, d, sizeof d, S.ms) == 0) {
			S.down_sent = true;
			printf("#ESPC PWR_DOWN_REQ at %u ms\n", S.ms);
		}
	}
}

void esp_con_rx(char b, long long cyc)
{
	uint8_t c = (uint8_t)b;
	S.ms = (uint32_t)(cyc / 75000);
	w1link_input(&S.l, &c, 1, S.ms);
}

int esp_con_tx(void)
{
	int b;
	if (S.tx_h == S.tx_t) return -1;
	b = S.txq[S.tx_h]; S.tx_h = (S.tx_h + 1) % sizeof S.txq;
	return b;
}

int esp_con_errors(void) { return S.errors + (int)S.l.st.lost; }
int esp_con_state(void) { return (S.hello ? 1 : 0) | (S.started ? 2 : 0) | (S.acked ? 4 : 0); }
int esp_con_heartbeats(void) { return S.heartbeats; }
