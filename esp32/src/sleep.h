/*
 * Light sleep (src/sleep.c): the ESP32-S3 sleeps between the BLE
 * connection's events while nothing holds it awake. CONFIG_W1_LIGHT_SLEEP.
 */
#ifndef W1_SLEEP_H
#define W1_SLEEP_H

#include <stdbool.h>

/* what keeps the chip out of light sleep */
enum w1_awake {
	W1_AWAKE_SCREEN,        /* the face is on (src/lite.c) */
	W1_AWAKE_FPGA,          /* the FPGA is powered, or the sandbox's game runs */
	W1_AWAKE_IMAGE,         /* an image is being written into the NAND (img) */
};

#ifdef CONFIG_W1_LIGHT_SLEEP
void w1_sleep_hold(enum w1_awake why, bool on);
/* true while nothing holds the chip awake: poll slowly */
bool w1_sleep_idle(void);
/* light sleep ends when this GPIO reaches its active level (active_high=false -> LOW, true -> HIGH) */
void w1_sleep_wake_pin_level(int gpio_num, bool active_high);
static inline void w1_sleep_wake_pin(int gpio_num)
{
	w1_sleep_wake_pin_level(gpio_num, false);
}
#else
static inline void w1_sleep_hold(enum w1_awake why, bool on)
{
	(void)why;
	(void)on;
}
static inline bool w1_sleep_idle(void)
{
	return false;
}
static inline void w1_sleep_wake_pin_level(int gpio_num, bool active_high)
{
	(void)gpio_num;
	(void)active_high;
}
static inline void w1_sleep_wake_pin(int gpio_num)
{
	(void)gpio_num;
}
#endif

#endif
