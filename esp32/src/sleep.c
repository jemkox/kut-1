/*
 * Light sleep while the screen and the FPGA are off (CONFIG_W1_LIGHT_SLEEP).
 *
 * A thread at the lowest application priority runs only when every other
 * thread waits, as the idle thread would. While nothing holds the chip
 * awake, it sleeps until the kernel's next timeout or the next esp_timer
 * alarm, whichever is first. The BT controller, in modem sleep (the hal
 * patch, esp32/patches/), sets such an alarm ahead of each connection event
 * and says through esp_bt_controller_light_sleep_ok() when it is asleep.
 *
 * Not from the idle thread: esp_light_sleep_start() called there, through
 * Zephyr's PM_STATE_STANDBY with interrupts locked, never came back
 * (2026-12-08), while the same call from a thread works. CONFIG_PM stays on
 * for the hal patches, with a policy that never picks a state: Zephyr's own
 * ESP32-S3 standby sleeps with no wake-up source.
 *
 * Light sleep stops the system timer. esp_light_sleep_start() puts the
 * esp_timer counter right from the RTC; the kernel's counter (the OS tick)
 * is put right here by the same amount, then its alarm is set again.
 */
#include <zephyr/kernel.h>
#include <zephyr/pm/pm.h>
#include <zephyr/pm/policy.h>
#include <zephyr/drivers/timer/system_timer.h>
#include <zephyr/shell/shell.h>
#include <esp_sleep.h>
#include <esp_timer.h>
#include <esp_bt.h>
#include <hal/systimer_hal.h>
#include <hal/systimer_ll.h>
#include <hal/gpio_ll.h>
#include <esp_private/systimer.h>

#include "hal.h"
#include "sleep.h"

/* shorter sleeps cost more than they save (entry and exit ≈0.3 ms each) */
#define MIN_SLEEP_US    3000
/* wake this much before the deadline: the exit, the flash, the PLL */
#define WAKE_EARLY_US   1000
/* while the radio is awake, look again after this long */
#define RETRY_US        2000

/* the kernel's next timeout, in ticks (kernel/timeout.c) */
extern int32_t z_get_next_timeout_expiry(void);

static atomic_t awake = ATOMIC_INIT(BIT(W1_AWAKE_SCREEN));
static K_SEM_DEFINE(idle_sem, 0, 1);
static systimer_hal_context_t systimer = {
	.dev = &SYSTIMER,
	.ticks_to_us = systimer_ticks_to_us,
	.us_to_ticks = systimer_us_to_ticks,
};
static uint32_t sleeps, refused;
static uint64_t slept_us;

void w1_sleep_hold(enum w1_awake why, bool on)
{
	if (on) {
		atomic_or(&awake, BIT(why));
	} else if (atomic_and(&awake, ~BIT(why)) == BIT(why)) {
		k_sem_give(&idle_sem);  /* the last hold let go */
	}
}

bool w1_sleep_idle(void)
{
	return atomic_get(&awake) == 0;
}

/* Record GPIO light-sleep wake sources without mutating their active Zephyr
 * edge-triggered CPU interrupt mode. Level-triggered wake is armed ONLY inside
 * try_sleep() with CPU IRQs locked around esp_light_sleep_start() and restored
 * immediately on exit, preventing level-triggered ISR storms while awake. */
#define MAX_WAKE_PINS 8
static struct {
	int pin;
	bool active_high;
} wake_pins[MAX_WAKE_PINS];
static int n_wake_pins;

void w1_sleep_wake_pin_level(int gpio_num, bool active_high)
{
	for (int i = 0; i < n_wake_pins; i++) {
		if (wake_pins[i].pin == gpio_num) {
			wake_pins[i].active_high = active_high;
			return;
		}
	}
	if (n_wake_pins < MAX_WAKE_PINS) {
		wake_pins[n_wake_pins].pin = gpio_num;
		wake_pins[n_wake_pins].active_high = active_high;
		n_wake_pins++;
	}
}

const struct pm_state_info *pm_policy_next_state(uint8_t cpu, int32_t ticks)
{
	ARG_UNUSED(cpu);
	ARG_UNUSED(ticks);
	return NULL;                    /* the idle thread's WAITI only */
}

/* one light sleep (0), or how long to wait before trying again (µs) */
static int64_t try_sleep(void)
{
	int64_t now = esp_timer_get_time();
	int32_t ticks = z_get_next_timeout_expiry();
	int64_t us = ticks == K_TICKS_FOREVER ? INT32_MAX : (int64_t)k_ticks_to_us_floor64(ticks);
	int64_t alarm = esp_timer_get_next_alarm_for_wake_up();
	uint64_t os0, os1;
	int64_t t0, lost;

	if (alarm - now < us) {
		us = alarm - now;
	}
	us -= WAKE_EARLY_US;
	if (us < MIN_SLEEP_US || !esp_bt_controller_light_sleep_ok()) {
		refused++;
		return RETRY_US;
	}
	if (atomic_get(&awake)) {
		return 0;               /* wake hold taken during yield/math */
	}
	uint32_t saved_type[MAX_WAKE_PINS];
	unsigned int key = irq_lock();

	for (int i = 0; i < n_wake_pins; i++) {
		int p = wake_pins[i].pin;

		if (gpio_ll_get_level(&GPIO, p) == (int)wake_pins[i].active_high) {
			irq_unlock(key);
			hal_wake();
			refused++;
			return RETRY_US;
		}
	}
	if (n_wake_pins > 0) {
		for (int i = 0; i < n_wake_pins; i++) {
			int p = wake_pins[i].pin;

			saved_type[i] = GPIO.pin[p].int_type;
			gpio_ll_set_intr_type(&GPIO, p,
					      wake_pins[i].active_high ? GPIO_INTR_HIGH_LEVEL
								       : GPIO_INTR_LOW_LEVEL);
			gpio_ll_wakeup_enable(&GPIO, p);
		}
		esp_sleep_enable_gpio_wakeup();
	}
	esp_sleep_enable_timer_wakeup((uint64_t)us);
	os0 = systimer_hal_get_counter_value(&systimer, SYSTIMER_COUNTER_OS_TICK);
	t0 = esp_timer_get_time();
	esp_err_t sr = esp_light_sleep_start();
	for (int i = 0; i < n_wake_pins; i++) {
		int p = wake_pins[i].pin;

		gpio_ll_wakeup_disable(&GPIO, p);
		gpio_ll_set_intr_type(&GPIO, p, saved_type[i]);
	}
	irq_unlock(key);
	if (sr != ESP_OK) {
		refused++;
		return RETRY_US;
	}
	if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_GPIO) {
		hal_wake();
	}
	os1 = systimer_hal_get_counter_value(&systimer, SYSTIMER_COUNTER_OS_TICK);
	lost = esp_timer_get_time() - t0 - (int64_t)systimer_ticks_to_us(os1 - os0);
	if (lost > 0) {
		systimer_hal_counter_value_advance(&systimer, SYSTIMER_COUNTER_OS_TICK, lost);
		slept_us += (uint64_t)lost;
		sys_clock_set_timeout(0, false);        /* the kernel's alarm, from the new count */
	}
	sleeps++;
	return 0;
}

static void sleeper(void *a, void *b, void *c)
{
	ARG_UNUSED(a);
	ARG_UNUSED(b);
	ARG_UNUSED(c);
	for (;;) {
		if (atomic_get(&awake)) {
			k_sem_take(&idle_sem, K_FOREVER);
			continue;
		}
		/* the shell's and the log's threads share this priority: let
		 * them finish first */
		k_yield();
		if (try_sleep() > 0) {
			/* the radio is up, or the next timeout is close: the idle
			 * thread waits for it */
			k_usleep(RETRY_US);
		}
	}
}
K_THREAD_DEFINE(w1_sleeper, 2048, sleeper, NULL, NULL, NULL, K_LOWEST_APPLICATION_THREAD_PRIO, 0, 0);

static int cmd_sleep(const struct shell *sh, size_t argc, char **argv)
{
	int64_t up = k_uptime_get();

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "light sleep: %u times, %llu ms (%u%% of %lld ms up), %u refused; held by %lx",
		    sleeps, slept_us / 1000, up ? (unsigned)(slept_us / 10 / (uint64_t)up) : 0, up,
		    refused, (unsigned long)atomic_get(&awake));
	return 0;
}
SHELL_CMD_REGISTER(sleep, NULL, "light sleep statistics", cmd_sleep);
