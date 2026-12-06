/*
 * w1link.c — the link protocol v1 engine shared by the ESP32 and the FPGA's
 * Zephyr (w1link.h has the rules).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1link.h"
#include "w1proto.h"

#include <string.h>

uint16_t w1link_crc16(uint16_t c, const uint8_t *b, size_t n)
{
	while (n--) {
		c ^= (uint16_t)(*b++ << 8);
		for (int k = 0; k < 8; k++) {
			c = (c & 0x8000) ? (uint16_t)(c << 1 ^ 0x1021) : (uint16_t)(c << 1);
		}
	}
	return c;
}

size_t w1link_encode(uint8_t type, uint8_t seq, const void *p, uint16_t len, uint8_t *out)
{
	uint8_t raw[W1LINK_RAW_MAX];
	size_t n = 0, o = 1, code_at = 0;
	uint8_t code = 1;
	uint16_t c;

	raw[n++] = type;
	raw[n++] = seq;
	raw[n++] = (uint8_t)len;
	raw[n++] = (uint8_t)(len >> 8);
	if (len) {
		memcpy(raw + n, p, len);
	}
	n += len;
	c = w1link_crc16(0xFFFF, raw, n);
	raw[n++] = (uint8_t)c;
	raw[n++] = (uint8_t)(c >> 8);

	for (size_t i = 0; i < n; i++) {
		if (raw[i] == 0) {
			out[code_at] = code;
			code_at = o++;
			code = 1;
		} else {
			out[o++] = raw[i];
			if (++code == 0xFF) {
				out[code_at] = code;
				code_at = o++;
				code = 1;
			}
		}
	}
	out[code_at] = code;
	out[o++] = 0;
	return o;
}

int w1link_cobs_decode(uint8_t *b, size_t n)
{
	size_t i = 0, o = 0;

	while (i < n) {
		uint8_t code = b[i++];

		if (code == 0 || i + code - 1 > n) {
			return -1;
		}
		for (int k = 1; k < code; k++) {
			b[o++] = b[i++];
		}
		if (code != 0xFF && i < n) {
			b[o++] = 0;
		}
	}
	return (int)o;
}

static void send_raw(struct w1link *l, uint8_t type, uint8_t seq, const uint8_t *p, uint16_t len)
{
	uint8_t enc[W1LINK_ENC_MAX];

	l->ops->write(l->ctx, enc, w1link_encode(type, seq, p, len, enc));
}

static void send_ack(struct w1link *l, uint8_t seq, uint8_t status)
{
	uint8_t a[2] = {seq, status};

	send_raw(l, W1_ACK, 0, a, 2);
}

static bool is_hello(uint8_t type)
{
	return type == W1_HELLO || type == W1_HELLO_RSP;
}

/* put q[q_head] on the wire */
static void start(struct w1link *l, uint32_t now_ms)
{
	struct w1link_tx *t;

	if (l->busy || l->q_n == 0) {
		return;
	}
	t = &l->q[l->q_head];
	if (is_hello(t->type)) {
		l->seq = 0;
		l->next_seq = 1;
	} else {
		l->seq = l->next_seq++;
	}
	l->busy = true;
	l->tries = 0;
	l->sent_ms = now_ms;
	l->st.tx_frames++;
	send_raw(l, t->type, l->seq, t->p, t->len);
}

static void finish(struct w1link *l, int status, uint32_t now_ms)
{
	uint8_t type = l->q[l->q_head].type;

	l->busy = false;
	l->q_head = (uint8_t)((l->q_head + 1) % W1LINK_TXQ);
	l->q_n--;
	if (l->ops->done) {
		l->ops->done(l->ctx, type, status);
	}
	start(l, now_ms);
}

static void frame(struct w1link *l, uint8_t *f, int n, uint32_t now_ms)
{
	uint16_t len;
	uint8_t type, seq, status;

	if (n < 6) {
		l->st.rx_bad++;
		return;
	}
	len = (uint16_t)(f[2] | f[3] << 8);
	if (len > W1LINK_MAX_PAYLOAD || n != 6 + len ||
	    w1link_crc16(0xFFFF, f, 4u + len) != (uint16_t)(f[4 + len] | f[5 + len] << 8)) {
		l->st.rx_bad++;
		return;
	}
	type = f[0];
	seq = f[1];
	l->st.rx_frames++;

	if (type == W1_ACK) {
		if (len >= 2 && l->busy && f[4] == l->seq) {
			finish(l, f[5], now_ms);
		}
		return;
	}
	if (!is_hello(type) && l->rx_last_seq == seq) {
		l->st.rx_dup++;
		send_ack(l, seq, l->rx_last_status);
		return;
	}
	if (type == W1_HELLO) {
		/* the FPGA side (re)started: what is queued here was for the
		 * session before */
		l->busy = false;
		l->q_n = 0;
	}
	status = l->ops->deliver(l->ctx, type, f + 4, len);
	l->rx_last_seq = seq;
	l->rx_last_status = status;
	send_ack(l, seq, status);
	start(l, now_ms);
}

void w1link_init(struct w1link *l, const struct w1link_ops *ops, void *ctx)
{
	memset(l, 0, sizeof(*l));
	l->ops = ops;
	l->ctx = ctx;
	l->rx_last_seq = -1;
}

void w1link_input(struct w1link *l, const uint8_t *b, size_t n, uint32_t now_ms)
{
	for (size_t i = 0; i < n; i++) {
		if (b[i] != 0) {
			if (l->rx_n < sizeof(l->rx)) {
				l->rx[l->rx_n++] = b[i];
			} else {
				l->rx_over = true;
			}
			continue;
		}
		if (l->rx_over) {
			l->st.rx_bad++;
		} else if (l->rx_n) {
			int m = w1link_cobs_decode(l->rx, l->rx_n);

			if (m < 0) {
				l->st.rx_bad++;
			} else {
				frame(l, l->rx, m, now_ms);
			}
		}
		l->rx_n = 0;
		l->rx_over = false;
	}
}

int w1link_send(struct w1link *l, uint8_t type, const void *p, uint16_t len, uint32_t now_ms)
{
	struct w1link_tx *t;

	if (len > W1LINK_MAX_PAYLOAD) {
		return -1;
	}
	if (is_hello(type)) {
		/* a new session: whatever is queued belonged to the old one */
		l->busy = false;
		l->q_n = 0;
	}
	if (l->q_n == W1LINK_TXQ) {
		return -1;
	}
	t = &l->q[(l->q_head + l->q_n) % W1LINK_TXQ];
	t->type = type;
	t->len = len;
	if (len) {
		memcpy(t->p, p, len);
	}
	l->q_n++;
	start(l, now_ms);
	return 0;
}

void w1link_poll(struct w1link *l, uint32_t now_ms)
{
	struct w1link_tx *t = &l->q[l->q_head];

	if (!l->busy || now_ms - l->sent_ms < W1LINK_ACK_MS) {
		return;
	}
	if (l->tries == W1LINK_RETRIES) {
		l->st.lost++;
		finish(l, W1LINK_LOST, now_ms);
		return;
	}
	l->tries++;
	l->st.retries++;
	l->sent_ms = now_ms;
	send_raw(l, t->type, l->seq, t->p, t->len);
}

bool w1link_idle(const struct w1link *l)
{
	return l->q_n == 0;
}

int w1link_space(const struct w1link *l)
{
	return W1LINK_TXQ - l->q_n;
}
