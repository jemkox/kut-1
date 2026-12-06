/*
 * phone.h — the phone over Bluetooth LE (phone.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PHONE_H
#define PHONE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "w1_esp.h"

/* Bluetooth on, advertising for Gadgetbridge */
int phone_init(struct w1_esp *esp);
/* in the FPGA thread: what the phone sent, and anything queued for the FPGA */
void phone_poll(void);
/* an FPGA message for the phone (NOTIFY_ACTION, MUSIC, FIND_PHONE, LOG);
 * the ACK status */
uint8_t phone_from_fpga(uint8_t type, const uint8_t *p, uint16_t len);
/* a line (with its \n) for the phone, waiting while the radio's buffers
 * are full; false if it did not all go (or no phone is connected) */
bool phone_send(const char *s, size_t n);
bool phone_connected(void);

/* watch-to-phone Gadgetbridge controls from Lite-mode UI */
bool phone_music_cmd(uint8_t cmd);
bool phone_notify_action(uint32_t id, uint8_t act, uint8_t reply_idx);
bool phone_find_phone(bool on);

#endif
