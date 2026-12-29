/*
 * hal.h — the ESP32-S3's struct w1_esp_hal under Zephyr (hal.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef HAL_H
#define HAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "w1_esp.h"
#include "w1_magcal.h"

extern const struct w1_esp_hal hal;

/* FPGA_PWR_EN low, every switched-domain pin high-Z (§7.3) */
int hal_init(void);
/* Pulse EXP_RST_N (GPIO48 on P128/P129) to recover a wedged TCA6416A expander */
void hal_exp_reset(void);
/* UART1 bytes, waiting up to wait_ms for the first (0 while it is down) */
int hal_uart_read(uint8_t *b, size_t n, uint32_t wait_ms);
/* end a hal_uart_read() wait now (a GPIO interrupt: touch, the expander) */
void hal_wake(void);
bool hal_load_slots(struct w1_slot_state *s);
/* the wall clock (until BLE sets it: the shell's "time" command; persisted
 * to the onboard PCF85063 RTC when present and timezone to NVS) */
void hal_set_time(uint64_t unix_ms, int16_t tz_min);

/* persistent UI preferences stored in NVS (w1/ui) */
struct w1_ui_prefs {
	uint8_t bright_idx;     /* 0..3 -> 25%, 50%, 75%, 100% */
	uint8_t auto_dim;       /* 1 = dim after idle on watch face */
	uint8_t face_style;     /* 0 = HUD arc, 1 = minimal stealth */
	uint8_t crown_hold;     /* holding the crown opens: 0 tools, 1 music, 2 games, 3 inbox */
};
void hal_get_ui_prefs(struct w1_ui_prefs *p);
void hal_set_ui_prefs(const struct w1_ui_prefs *p);

/* the compass's calibration against the crown's magnet, in NVS (w1/mag) */
void hal_get_magcal(struct w1_magcal *m);
void hal_set_magcal(const struct w1_magcal *m);

/* the crown magnet's learned field, in NVS (w1/crown); all zero = none */
struct w1_crown_cal;
void hal_get_crowncal(struct w1_crown_cal *k);
void hal_set_crowncal(const struct w1_crown_cal *k);

#endif
