/*
 * main.c — the Watch 1 ESP32-S3 firmware (Zephyr), first part: bring the
 * FPGA up and look after it (w1esp/: contract §8-§11), pass touch to it
 * (CST820, §7.4), and bring it the phone: time, notifications, music.
 *
 * Builds (make esp32_build) but has not run on an ESP32 yet.
 *
 * One thread owns struct w1_esp (it is not thread-safe): it reads UART1,
 * polls the link and the deadlines, and reads the touch controller while
 * TOUCH_INT is active or a finger is down. While a game runs on a console
 * image, touch is its buttons (w1esp/w1_console.c) and holding the band over
 * the game leaves it. A game starts from the shell ("play <asset_id>") or
 * from HOME's launcher (BOOT_SELECT); its save lives in csave. Lite mode (the ESP32 drawing
 * the face itself while the FPGA is off), BLE (Gadgetbridge: time,
 * weather, notifications), the IMU, the charger and sleep come later.
 *
 * Until BLE exists the clock is set from the shell:
 *   time <unix seconds> <zone offset in minutes>
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdlib.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/multi_heap/shared_multi_heap.h>

#include "hal.h"
#include "phone.h"
#include "lite.h"
#include "haptics.h"
#include "w1_esp.h"
#include "w1_touch.h"
#include "w1_haptic.h"
#include "w1_console.h"
#ifdef CONFIG_W1_DEVKIT_GAME
#include "devkit_game.h"
#endif

LOG_MODULE_REGISTER(w1_main, LOG_LEVEL_INF);

#define FPGA DT_NODELABEL(w1_fpga)
#define ESP_FW_VERSION 0x00010000u      /* 0.1.0 */

static const struct i2c_dt_spec touch_i2c = I2C_DT_SPEC_GET(DT_PHANDLE(FPGA, touch));
/* no touch-int-gpios: the board leaves the chip's INT unconnected (the Waveshare
 * board), so it is polled */
static const struct gpio_dt_spec touch_int = GPIO_DT_SPEC_GET_OR(FPGA, touch_int_gpios, {0});
#if defined(CONFIG_W1_LITE) && !defined(CONFIG_W1_FPGA)
static const struct device *const btn_gpio0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
static bool btn_prev;
static int64_t btn_t0;
#endif

static struct w1_esp esp;
static struct w1_touch touch;
static struct w1_console_touch pad;
static atomic_t time_changed, play_req;
static atomic_t play_asset;

/* after a game: HOME's image again, or off (HOME is the ESP32's) */
#define BACK_HOME IS_ENABLED(CONFIG_W1_HOME_FPGA)

/* the largest cartridge RAM (128 KB) and an MBC3 clock's 14 bytes */
#define SAVE_CAP (0x20000 + 64)

/* ---- touch: CST820 on the always-on I2C bus ---- */

static void touch_poll(void)
{
	uint8_t reg = 0x00, r[W1_TOUCH_REPORT_LEN], fingers = 0;
	uint16_t x = 0, y = 0;
	struct w1_touch_event ev[2];
	int n;

	/* TOUCH_INT is active while the chip has a report; keep reading while
	 * a finger is down so the release is seen */
	if (touch_int.port && gpio_pin_get_dt(&touch_int) != 1 && !touch.down) {
		return;
	}
	if (i2c_write_read_dt(&touch_i2c, &reg, 1, r, sizeof(r)) != 0 ||
	    !w1_touch_parse(r, &fingers, &x, &y)) {
		return;
	}
#ifdef CONFIG_W1_DEVKIT_GAME
	if (devkit_game_running()) {            /* the sandbox's game: its buttons */
		touch.down = fingers > 0;
		devkit_game_touch(fingers > 0, x, y);
		return;
	}
#endif
	if (w1_esp_in_game(&esp)) {
		/* a game's buttons; holding the band over the game leaves it */
		uint16_t b;
		bool exit;

		touch.down = fingers > 0;
		if (w1_console_touch(&pad, fingers > 0, x, y, k_uptime_get_32(), &b, &exit)) {
			uint8_t p[3] = {(uint8_t)b, (uint8_t)(b >> 8), 1};   /* source: touch */

			w1_esp_send(&esp, W1_BUTTONS, p, sizeof(p));
		}
		if (exit) {
			haptics_play(W1_FX_STRONG_CLICK, 0);
			w1_esp_exit_game(&esp);
		}
		return;
	}
	n = w1_touch_sample(&touch, fingers > 0, x, y, k_uptime_get_32(), ev);
	for (int i = 0; i < n; i++) {
		uint8_t p[W1_TOUCH_EVENT_LEN];

		if (esp.st != W1_RUN) {
			lite_touch(&ev[i]);     /* the ESP32's face has the display */
			continue;
		}
		w1_touch_payload(&ev[i], p);
		w1_esp_send(&esp, W1_TOUCH_EVENT, p, sizeof(p));
	}
}

/* ---- shell: "time S MIN" ---- */

static int cmd_time(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	hal_set_time((uint64_t)strtoll(argv[1], NULL, 10) * 1000,
		     (int16_t)strtol(argv[2], NULL, 10));
	atomic_set(&time_changed, 1);
	shell_print(sh, "time set");
	return 0;
}

SHELL_CMD_ARG_REGISTER(time, NULL, "time <unix seconds> <zone offset minutes>", cmd_time, 3, 0);

/* ---- shell: "play ID", "games" ---- */

static int cmd_play(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	atomic_set(&play_asset, (atomic_val_t)strtoul(argv[1], NULL, 0));
	atomic_set(&play_req, 1);
	shell_print(sh, "starting game %s", argv[1]);
	return 0;
}

/* a tap in HOME's game list (the face's thread) */
static void play_from_face(uint32_t asset_id)
{
	atomic_set(&play_asset, (atomic_val_t)asset_id);
	atomic_set(&play_req, 1);
}

SHELL_CMD_ARG_REGISTER(play, NULL, "play <asset_id>: a game from the assets index", cmd_play, 2, 0);

static int cmd_games(const struct shell *sh, size_t argc, char **argv)
{
	int shown = 0;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	for (int i = 0; i < esp.n_assets; i++) {
		shell_print(sh, "%u  %s", esp.assets[i].id, esp.assets[i].name);
		shown++;
	}
#ifdef CONFIG_W1_DEVKIT_GAME
	for (int i = 0; i < devkit_game_count(); i++) {
		uint32_t id;
		const char *title;
		bool is_gb, has_save;

		if (devkit_game_info(i, &id, &title, &is_gb, &has_save)) {
			shell_print(sh, "0x%08x  %-20s  [%s%s]", id, title,
				    is_gb ? "GBC" : "BAL", has_save ? " + SAVE" : "");
			shown++;
		}
	}
#endif
	if (shown == 0) {
		shell_print(sh, "no assets index read yet (it is read at boot and each FPGA power-up)");
	}
	return 0;
}

SHELL_CMD_REGISTER(games, NULL, "the games in the assets index", cmd_games);

/* ---- shell: one more command ---- */

static atomic_t art_req;

static int cmd_hi(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	shell_print(sh, "        .-''''''''-.");
	shell_print(sh, "      .'  @      @  '.");
	shell_print(sh, "     /   .   __   .   \\");
	shell_print(sh, "    |   ' ' (__) ' '   |");
	shell_print(sh, "     \\       \\/       /");
	shell_print(sh, "   __/'-.__________.-'\\__");
	shell_print(sh, "  (___/              \\___)");
	shell_print(sh, "          5EA1 5EA1");
	atomic_set(&art_req, 1);        /* and on the face, if the FPGA runs */
	return 0;
}

SHELL_CMD_REGISTER(hi, NULL, NULL, cmd_hi);

/* the face's art comes up on a long press in its middle (zephyr/apps/w1_clock) */
static void art_on_face(void)
{
	struct w1_touch_event ev = {W1_TOUCH_DOWN, 116, 116, k_uptime_get_32()};
	uint8_t p[W1_TOUCH_EVENT_LEN];

	if (esp.st != W1_RUN) {
		return;
	}
	for (uint8_t e = W1_TOUCH_DOWN; e; e = e == W1_TOUCH_DOWN ? W1_TOUCH_LONG
						: e == W1_TOUCH_LONG ? W1_TOUCH_UP : 0) {
		ev.event = e;
		w1_touch_payload(&ev, p);
		w1_esp_send(&esp, W1_TOUCH_EVENT, p, sizeof(p));
	}
	haptics_play(W1_FX_DOUBLE_CLICK, 0);
}

/* ---- the FPGA thread (main) ---- */

int main(void)
{
	struct w1_slot_state slots = {0};

	if (hal_init() != 0) {
		LOG_ERR("FPGA pins not ready");
		return 0;
	}
	if (touch_int.port) {
		gpio_pin_configure_dt(&touch_int, GPIO_INPUT);
	}
#if defined(CONFIG_W1_LITE) && !defined(CONFIG_W1_FPGA)
	if (device_is_ready(btn_gpio0)) {
		gpio_pin_configure(btn_gpio0, 0, GPIO_INPUT | GPIO_PULL_UP);
	}
#endif
	hal_load_slots(&slots);
	w1_esp_init(&esp, &hal, &slots, ESP_FW_VERSION);
	{
		uint8_t *sb = shared_multi_heap_alloc(SMH_REG_ATTR_EXTERNAL, SAVE_CAP);

		if (sb) {
			w1_esp_set_save_buffer(&esp, sb, SAVE_CAP);
		} else {
			LOG_ERR("no PSRAM for console saves: games start without them");
		}
	}
	LOG_INF("slots: active %u, attempts %u/%u, bad %u/%u", slots.active, slots.attempts[0],
		slots.attempts[1], slots.bad[0], slots.bad[1]);

	haptics_init();
	lite_start(play_from_face);
	if (phone_init(&esp) != 0) {
		LOG_ERR("no Bluetooth: the phone cannot reach the watch");
	}
	if (!IS_ENABLED(CONFIG_W1_FPGA)) {
#ifdef CONFIG_W1_DEVKIT_GAME
		static struct w1_asset dk[DEVKIT_SLOTS];

		/* the sandbox: the Dock's FPGA over JTAG, games kept in this chip's flash */
		lite_games(dk, devkit_game_init(dk, DEVKIT_SLOTS));
#endif
		LOG_INF("no FPGA on this board: phone, touch and haptics only");
	} else if (!BACK_HOME) {
		/* HOME is the ESP32's: the games are listed, the FPGA stays off */
		int n = w1_esp_scan_games(&esp);

		lite_games(esp.assets, n);
		LOG_INF("HOME on the ESP32: %d assets, the FPGA off until a game", n);
	} else if (!w1_esp_power_on(&esp, W1_PWR_USER)) {
		LOG_ERR("no image would configure; the FPGA stays off");
	}
	for (;;) {
		uint8_t b[128];
		int n = hal_uart_read(b, sizeof(b), 2);

		if (n > 0) {
			w1_esp_rx(&esp, b, (size_t)n);
		}
		w1_esp_poll(&esp);
		phone_poll();
		haptics_poll();
		if (atomic_cas(&art_req, 1, 0)) {
			art_on_face();
		}
		if (atomic_cas(&time_changed, 1, 0)) {
			w1_esp_time_changed(&esp);
		}
#ifdef CONFIG_W1_DEVKIT_GAME
		if (atomic_get(&play_req) &&
		    (uint32_t)atomic_get(&play_asset) - DEVKIT_GAME_ID < DEVKIT_SLOTS) {
			atomic_set(&play_req, 0);
			devkit_game_start((uint32_t)atomic_get(&play_asset));
		}
#endif
		if (atomic_cas(&play_req, 1, 0) &&
		    w1_esp_play(&esp, (uint32_t)atomic_get(&play_asset), BACK_HOME) != 0) {
			LOG_WRN("a game is already starting or running");
		}
		/* touch: the FPGA's while it runs, the ESP32's face while it is off */
		if ((esp.st == W1_RUN || (esp.st == W1_OFF && IS_ENABLED(CONFIG_W1_LITE))) &&
		    device_is_ready(touch_i2c.bus)) {
			touch_poll();
		}
#if defined(CONFIG_W1_LITE) && !defined(CONFIG_W1_FPGA)
		if (device_is_ready(btn_gpio0)
#ifdef CONFIG_W1_DEVKIT_GAME
		    && !devkit_game_running()
#endif
		    ) {
			bool down = gpio_pin_get(btn_gpio0, 0) == 0;
			int64_t now = k_uptime_get();

			if (down && !btn_prev && now - btn_t0 > 200) {
				btn_t0 = now;
				lite_wake_button();
			}
			btn_prev = down;
		}
#endif
	}
	return 0;
}
