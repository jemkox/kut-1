/*
 * <watch1/link.h> — the FPGA's end of the ESP32 link (SYSTEM_CONTRACT.md
 * §10) on UART1, for Zephyr applications. The driver (drivers/link) sends
 * HELLO(stage 1) when the kernel is up, keeps the wall clock from
 * HELLO_RSP and TIME_SYNC, sends HEARTBEAT every second and passes every
 * other message to the handler registered for its type.
 *
 * Devicetree: chosen { watch1,link = &uart1; } with UART1 at the link rate.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef WATCH1_LINK_H_
#define WATCH1_LINK_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
#include "w1proto.h"

/* a received message; runs in the link thread, returns the ACK status */
typedef uint8_t (*w1_link_handler_t)(uint8_t type, const uint8_t *p, uint16_t len, void *user);

/* handle one message type (a later call for the same type replaces it) */
int w1_link_register(uint8_t type, w1_link_handler_t h, void *user);
/* queue a message; waits up to timeout for room. 0, -EAGAIN or -EINVAL */
int w1_link_send(uint8_t type, const void *p, uint16_t len, k_timeout_t timeout);
/* HELLO(stage 2): the application is up, the ESP32 can count the boot as
 * good (§9.3) */
int w1_link_ready(void);
/* the wall clock: false until HELLO_RSP or TIME_SYNC has set it */
bool w1_link_time(uint64_t *unix_ms, int16_t *tz_offset_min);
/* waits until the wall clock is set; false on timeout */
bool w1_link_wait_time(k_timeout_t timeout);
/* LOG (the only console on the portless watch) */
int w1_link_log(const char *s);

struct w1_link_info {
	uint8_t boot_slot, wake_reason;
	uint32_t esp_fw_version;
	uint32_t rx_frames, rx_bad, retries, lost;
};
void w1_link_info(struct w1_link_info *i);

#endif
