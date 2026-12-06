/*
 * w1_link.c — the FPGA's end of the ESP32 link (SYSTEM_CONTRACT.md §10) on
 * UART1, with the protocol engine shared with the ESP32 (common/w1link).
 *
 * Received bytes go from the UART interrupt into a ring buffer; one thread
 * feeds them to the engine, runs its retransmissions, and sends HEARTBEAT
 * every second. Frames go out with uart_poll_out (a 20-byte frame takes
 * 0.2 ms at 937 500 baud). Every call into the engine holds `lock`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/init.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/util.h>
#include <string.h>
#include <watch1/link.h>
#include "w1link.h"

#define SYSCTL_VERSION 0x10005004u
#define N_HANDLERS 16

static const struct device *const uart = DEVICE_DT_GET(DT_CHOSEN(watch1_link));

RING_BUF_DECLARE(rx_ring, 512);
static K_SEM_DEFINE(rx_sem, 0, 1);
static K_MUTEX_DEFINE(lock);
static K_SEM_DEFINE(time_sem, 0, 1);

static struct w1link link;
static struct {
	uint8_t type;
	w1_link_handler_t h;
	void *user;
} handlers[N_HANDLERS];
static int n_handlers;

static bool time_set;
static uint64_t time_unix;      /* wall clock at time_up */
static int64_t time_up;         /* k_uptime_get() */
static int16_t time_tz;
static struct w1_link_info info;

static uint32_t now_ms(void)
{
	return k_uptime_get_32();
}

static void set_time(uint64_t unix_ms)
{
	time_unix = unix_ms;
	time_up = k_uptime_get();
	time_set = true;
	k_sem_give(&time_sem);
}

/* ---- the engine's callbacks (lock held) ---- */

static void link_write(void *ctx, const uint8_t *b, size_t n)
{
	ARG_UNUSED(ctx);
	while (n--) {
		uart_poll_out(uart, *b++);
	}
}

static uint8_t link_deliver(void *ctx, uint8_t type, const uint8_t *p, uint16_t len)
{
	ARG_UNUSED(ctx);
	switch (type) {
	case W1_HELLO_RSP:
		if (len < W1_HELLO_RSP_LEN) {
			return W1_ACK_UNKNOWN;
		}
		info.boot_slot = p[0];
		info.esp_fw_version = w1_get32(p + 1);
		info.wake_reason = p[13];
		if (w1_get64(p + 5) != 0) {
			set_time(w1_get64(p + 5));
		}
		break;
	case W1_TIME_SYNC:
		if (len < W1_TIME_SYNC_LEN) {
			return W1_ACK_UNKNOWN;
		}
		time_tz = (int16_t)w1_get16(p + 8);
		set_time(w1_get64(p));
		break;
	default:
		break;
	}
	for (int i = 0; i < n_handlers; i++) {
		if (handlers[i].type == type) {
			return handlers[i].h(type, p, len, handlers[i].user);
		}
	}
	if (type == W1_PWR_DOWN_REQ) {
		/* nothing registered to flush: safe to cut the power now */
		w1link_send(&link, W1_PWR_DOWN_ACK, NULL, 0, now_ms());
		return W1_ACK_OK;
	}
	return type == W1_HELLO_RSP || type == W1_TIME_SYNC ? W1_ACK_OK : W1_ACK_UNKNOWN;
}

static const struct w1link_ops ops = {
	.write = link_write, .deliver = link_deliver, .done = NULL,
};

/* ---- UART interrupt: bytes into the ring ---- */

static void uart_isr(const struct device *dev, void *user)
{
	ARG_UNUSED(user);
	while (uart_irq_update(dev) && uart_irq_is_pending(dev)) {
		if (uart_irq_rx_ready(dev)) {
			uint8_t b[16];
			int n = uart_fifo_read(dev, b, sizeof(b));

			if (n > 0) {
				ring_buf_put(&rx_ring, b, n);
				k_sem_give(&rx_sem);
			}
		}
	}
}

/* ---- the link thread ---- */

static void hello(uint8_t stage)
{
	uint8_t p[W1_HELLO_LEN] = {stage};
	const char *id = CONFIG_W1_LINK_IMAGE_ID;

	w1_put32(p + 1, sys_read32(SYSCTL_VERSION));
	for (int i = 0; i < 4; i++) {
		p[5 + i] = (uint8_t)(i < (int)strlen(id) ? id[i] : 0);
	}
	p[9] = W1_PROTO_VERSION;
	w1link_send(&link, W1_HELLO, p, sizeof(p), now_ms());
}

static void link_thread(void *a, void *b, void *c)
{
	uint32_t next_hb = now_ms() + 1000;

	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		uint8_t buf[64];
		uint32_t n;

		k_sem_take(&rx_sem, K_MSEC(5));
		k_mutex_lock(&lock, K_FOREVER);
		while ((n = ring_buf_get(&rx_ring, buf, sizeof(buf))) > 0) {
			w1link_input(&link, buf, n, now_ms());
		}
		w1link_poll(&link, now_ms());
		if ((int32_t)(now_ms() - next_hb) >= 0) {
			uint8_t p[W1_HEARTBEAT_LEN];

			next_hb += 1000;
			w1_put32(p, (uint32_t)(k_uptime_get() / 1000));
			p[4] = 0;       /* load: not measured yet */
			if (w1link_space(&link) > 1) {
				w1link_send(&link, W1_HEARTBEAT, p, sizeof(p), now_ms());
			}
		}
		k_mutex_unlock(&lock);
	}
}

K_THREAD_STACK_DEFINE(link_stack, 2048);
static struct k_thread link_tid;

/* ---- API ---- */

int w1_link_register(uint8_t type, w1_link_handler_t h, void *user)
{
	int i, ret = 0;

	k_mutex_lock(&lock, K_FOREVER);
	for (i = 0; i < n_handlers && handlers[i].type != type; i++) {
	}
	if (i == N_HANDLERS) {
		ret = -ENOMEM;
	} else {
		handlers[i].type = type;
		handlers[i].h = h;
		handlers[i].user = user;
		n_handlers = MAX(n_handlers, i + 1);
	}
	k_mutex_unlock(&lock);
	return ret;
}

int w1_link_send(uint8_t type, const void *p, uint16_t len, k_timeout_t timeout)
{
	k_timepoint_t end = sys_timepoint_calc(timeout);

	if (len > W1LINK_MAX_PAYLOAD) {
		return -EINVAL;
	}
	for (;;) {
		int ret;

		k_mutex_lock(&lock, K_FOREVER);
		ret = w1link_send(&link, type, p, len, now_ms());
		k_mutex_unlock(&lock);
		if (ret == 0) {
			return 0;
		}
		if (sys_timepoint_expired(end)) {
			return -EAGAIN;
		}
		k_msleep(1);
	}
}

int w1_link_ready(void)
{
	k_mutex_lock(&lock, K_FOREVER);
	hello(W1_STAGE_APP);
	k_mutex_unlock(&lock);
	return 0;
}

bool w1_link_time(uint64_t *unix_ms, int16_t *tz_offset_min)
{
	bool ok;

	k_mutex_lock(&lock, K_FOREVER);
	ok = time_set;
	if (ok) {
		*unix_ms = time_unix + (uint64_t)(k_uptime_get() - time_up);
		*tz_offset_min = time_tz;
	}
	k_mutex_unlock(&lock);
	return ok;
}

bool w1_link_wait_time(k_timeout_t timeout)
{
	uint64_t t;
	int16_t tz;

	return w1_link_time(&t, &tz) || k_sem_take(&time_sem, timeout) == 0;
}

int w1_link_log(const char *s)
{
	return w1_link_send(W1_LOG, s, (uint16_t)MIN(strlen(s), W1LINK_MAX_PAYLOAD), K_MSEC(100));
}

void w1_link_info(struct w1_link_info *i)
{
	k_mutex_lock(&lock, K_FOREVER);
	*i = info;
	i->rx_frames = link.st.rx_frames;
	i->rx_bad = link.st.rx_bad;
	i->retries = link.st.retries;
	i->lost = link.st.lost;
	k_mutex_unlock(&lock);
}

static int w1_link_init(void)
{
	if (!device_is_ready(uart)) {
		return -ENODEV;
	}
	w1link_init(&link, &ops, NULL);
	uart_irq_callback_user_data_set(uart, uart_isr, NULL);
	uart_irq_rx_enable(uart);
	hello(W1_STAGE_KERNEL);
	k_thread_create(&link_tid, link_stack, K_THREAD_STACK_SIZEOF(link_stack), link_thread,
			NULL, NULL, NULL, CONFIG_W1_LINK_THREAD_PRIORITY, 0, K_NO_WAIT);
	k_thread_name_set(&link_tid, "w1_link");
	return 0;
}

SYS_INIT(w1_link_init, APPLICATION, CONFIG_W1_LINK_INIT_PRIORITY);
