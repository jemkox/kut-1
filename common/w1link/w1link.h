/*
 * w1link.h — the ESP32 <-> FPGA link, protocol v1 (SYSTEM_CONTRACT.md §10):
 * COBS frames ending in 0x00, CRC-16/CCITT-FALSE, stop-and-wait in each
 * direction (ACK within 20 ms, up to 3 retransmissions).
 *
 * The same code runs at both ends: the ESP32 firmware (esp32/) and the
 * FPGA's Zephyr (zephyr/drivers/link). It allocates nothing and knows no
 * OS: give it the received bytes and the time in ms, and it calls back to
 * write bytes, deliver frames and report sent frames as done. One caller at
 * a time (or a lock around every call).
 *
 * Sequence numbers: each new frame takes the next seq; HELLO and HELLO_RSP
 * take seq 0 and start a new session (contract §10.3). Sending one drops
 * whatever is still queued, and so does receiving a HELLO (the FPGA side
 * has restarted). A frame whose seq repeats the last one is ACKed again but
 * not delivered twice; HELLO and HELLO_RSP are always delivered, since a
 * restarted sender sends them with seq 0 again.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1LINK_H
#define W1LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define W1LINK_MAX_PAYLOAD 256
#define W1LINK_RAW_MAX     (4 + W1LINK_MAX_PAYLOAD + 2)
/* COBS adds one byte per 254 and one at the start; plus the delimiter */
#define W1LINK_ENC_MAX     (W1LINK_RAW_MAX + W1LINK_RAW_MAX / 254 + 2)
#define W1LINK_TXQ         4      /* frames waiting to be sent, in-flight one included */
#define W1LINK_ACK_MS      20
#define W1LINK_RETRIES     3
#define W1LINK_LOST        (-1)   /* done() status: no ACK after the retries */

struct w1link_ops {
	/* write bytes to the UART (may be called from w1link_input/send/poll) */
	void (*write)(void *ctx, const uint8_t *b, size_t n);
	/* a new frame other than ACK; returns the ACK status (W1_ACK_*) */
	uint8_t (*deliver)(void *ctx, uint8_t type, const uint8_t *p, uint16_t len);
	/* a frame from w1link_send was ACKed (its status) or lost (W1LINK_LOST);
	 * may be NULL */
	void (*done)(void *ctx, uint8_t type, int status);
};

struct w1link_tx {
	uint8_t type;
	uint16_t len;
	uint8_t p[W1LINK_MAX_PAYLOAD];
};

struct w1link_stats {
	uint32_t rx_frames, rx_bad, rx_dup, tx_frames, retries, lost;
};

struct w1link {
	const struct w1link_ops *ops;
	void *ctx;
	/* receive: one COBS frame until its 0x00 */
	uint8_t rx[W1LINK_ENC_MAX];
	uint16_t rx_n;
	bool rx_over;
	int16_t rx_last_seq;          /* -1: none yet */
	uint8_t rx_last_status;
	/* send: a ring of frames, q[q_head] in flight while busy */
	struct w1link_tx q[W1LINK_TXQ];
	uint8_t q_head, q_n;
	bool busy;
	uint8_t seq, next_seq, tries;
	uint32_t sent_ms;
	struct w1link_stats st;
};

void w1link_init(struct w1link *l, const struct w1link_ops *ops, void *ctx);
/* received bytes */
void w1link_input(struct w1link *l, const uint8_t *b, size_t n, uint32_t now_ms);
/* queue a frame; 0, or -1 if the queue is full or len > 256 */
int w1link_send(struct w1link *l, uint8_t type, const void *p, uint16_t len, uint32_t now_ms);
/* retransmissions; call at least every few ms */
void w1link_poll(struct w1link *l, uint32_t now_ms);
/* nothing queued or in flight */
bool w1link_idle(const struct w1link *l);
/* free queue places */
int w1link_space(const struct w1link *l);

/* the pieces, for tests and for the boot ROM's own copy */
uint16_t w1link_crc16(uint16_t c, const uint8_t *b, size_t n);
/* a whole encoded frame, delimiter included; returns its length */
size_t w1link_encode(uint8_t type, uint8_t seq, const void *p, uint16_t len, uint8_t *out);
/* COBS-decode in place (without the delimiter); returns the length or -1 */
int w1link_cobs_decode(uint8_t *b, size_t n);

#endif
