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
#ifdef CONFIG_W1_WATCHDOG
#include <zephyr/drivers/watchdog.h>
#endif
#include <zephyr/logging/log.h>
#include <zephyr/shell/shell.h>
#include <zephyr/sys/base64.h>
#ifdef CONFIG_BOOTLOADER_MCUBOOT
#include <zephyr/dfu/mcuboot.h>
#endif
#include <zephyr/multi_heap/shared_multi_heap.h>

#include "hal.h"
#include "phone.h"
#include "lite.h"
#include "haptics.h"
#include "charger.h"
#include "heat.h"
#include "crown.h"
#include "sensors.h"
#include "audio.h"
#include "sleep.h"
#include "w1_esp.h"
#include "w1_touch.h"
#include "w1_haptic.h"
#include "w1_console.h"
#include "w1_imgw.h"
#include "w1_assets.h"
#ifdef CONFIG_W1_DEVKIT_GAME
#include "devkit_game.h"
#endif

LOG_MODULE_REGISTER(w1_main, LOG_LEVEL_INF);

#define FPGA DT_NODELABEL(w1_fpga)
#define ESP_FW_VERSION 0x00010000u      /* 0.1.0 */

static struct i2c_dt_spec touch_i2c = I2C_DT_SPEC_GET(DT_PHANDLE(FPGA, touch));
/* no touch-int-gpios: the board leaves the chip's INT unconnected (the Waveshare
 * board), so it is polled */
static const struct gpio_dt_spec touch_int = GPIO_DT_SPEC_GET_OR(FPGA, touch_int_gpios, {0});
/* the side button: the board's button-gpios (KUT-1: the case's button on the
 * expander), else GPIO0 on a board without the FPGA (the Waveshare's boot
 * button) */
#if defined(CONFIG_W1_LITE) && \
	(DT_NODE_HAS_PROP(FPGA, button_gpios) || !defined(CONFIG_W1_FPGA))
#define W1_SIDE_BUTTON 1
#if DT_NODE_HAS_PROP(FPGA, button_gpios)
static const struct gpio_dt_spec side_btn = GPIO_DT_SPEC_GET(FPGA, button_gpios);
#else
static const struct gpio_dt_spec side_btn = {
	.port = DEVICE_DT_GET(DT_NODELABEL(gpio0)), .pin = 0,
	.dt_flags = GPIO_ACTIVE_LOW | GPIO_PULL_UP,
};
#endif
static bool btn_prev;
static int64_t btn_t0;
#endif

/* GPIO interrupts end the idle wait (hal_wake()): touch INT on its own pin,
 * the side button on the expander, whose INT is EXP_INT_N (IO5) */
static struct gpio_callback touch_cb, btn_cb;
static bool irq_wake;
static atomic_t touch_edge;     /* TOUCH_INT pulsed since the last read */

static void touch_isr(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	atomic_set(&touch_edge, 1);
	hal_wake();
}

static void irq_isr(const struct device *port, struct gpio_callback *cb, uint32_t pins)
{
	ARG_UNUSED(port);
	ARG_UNUSED(cb);
	ARG_UNUSED(pins);
	hal_wake();
}

static void irq_setup(void)
{
	if (touch_int.port && gpio_is_ready_dt(&touch_int) &&
	    gpio_pin_interrupt_configure_dt(&touch_int, GPIO_INT_EDGE_TO_ACTIVE) == 0) {
		gpio_init_callback(&touch_cb, touch_isr, BIT(touch_int.pin));
		gpio_add_callback(touch_int.port, &touch_cb);
		irq_wake = true;
		w1_sleep_wake_pin(touch_int.pin);
	}
#ifdef W1_SIDE_BUTTON
	if (DT_NODE_HAS_PROP(FPGA, button_gpios) && gpio_is_ready_dt(&side_btn) &&
	    gpio_pin_interrupt_configure_dt(&side_btn, GPIO_INT_EDGE_BOTH) == 0) {
		gpio_init_callback(&btn_cb, irq_isr, BIT(side_btn.pin));
		gpio_add_callback(side_btn.port, &btn_cb);
#if DT_NODE_EXISTS(DT_NODELABEL(w1_exp)) && DT_NODE_HAS_PROP(DT_NODELABEL(w1_exp), interrupt_gpios)
		w1_sleep_wake_pin(DT_GPIO_PIN(DT_NODELABEL(w1_exp), interrupt_gpios));
		irq_wake = true;
#endif
	}
#endif
}

static struct w1_esp esp;
static struct w1_touch touch;
static struct w1_console_touch pad;
static atomic_t time_changed, play_req;
static atomic_t play_asset;

/* after a game: HOME's image again, or off (HOME is the ESP32's) */
#define BACK_HOME IS_ENABLED(CONFIG_W1_HOME_FPGA)

/* the largest cartridge RAM (128 KB) and an MBC3 clock's 14 bytes */
#define SAVE_CAP (0x20000 + 64)

/* ---- touch: CST820 (0x15 on KUT-1, 0x38 on the Waveshare board) on always-on
 * I2C; a module with a CHSC6540 (0x2E) works too ---- */
#define TOUCH_ADDR_CST  0x15u
#define TOUCH_ADDR_CHSC 0x2Eu
#define TOUCH_TRIES     5       /* unanswered reads in a row before the other address */

/* how far the panel's picture is turned (the display's "rotation"): the touch
 * chip reports in the panel's own frame */
#if DT_HAS_CHOSEN(zephyr_display) && DT_NODE_HAS_PROP(DT_CHOSEN(zephyr_display), rotation)
#define TOUCH_ROT DT_PROP(DT_CHOSEN(zephyr_display), rotation)
#else
#define TOUCH_ROT 0
#endif

static int touch_read(uint8_t *fingers, uint16_t *x, uint16_t *y)
{
	static uint8_t silent;
	uint8_t r[W1_TOUCH_REPORT_LEN];
	bool chsc = touch_i2c.addr == TOUCH_ADDR_CHSC;
	uint8_t reg = chsc ? 0x02 : 0x00;

	if (i2c_write_read_dt(&touch_i2c, &reg, 1, r, chsc ? W1_TOUCH_CHSC_LEN : sizeof(r)) != 0) {
		/* no answer although its INT asked for a read: the other chip? */
		if (touch_int.port && ++silent >= TOUCH_TRIES &&
		    (chsc || touch_i2c.addr == TOUCH_ADDR_CST)) {
			silent = 0;
			touch_i2c.addr = chsc ? TOUCH_ADDR_CST : TOUCH_ADDR_CHSC;
			LOG_WRN("touch chip silent, trying 0x%02x", touch_i2c.addr);
		}
		return -EIO;
	}
	silent = 0;
	if (!(chsc ? w1_touch_parse_chsc6540(r, fingers, x, y) : w1_touch_parse(r, fingers, x, y))) {
		return -EINVAL;
	}
	w1_touch_turn(TOUCH_ROT, x, y);
	return 0;
}

static void touch_poll(void)
{
	uint8_t fingers = 0;
	uint16_t x = 0, y = 0;
	struct w1_touch_event ev[2];
	int n;

	/* TOUCH_INT says there is a report: a level, or a pulse shorter than one
	 * turn of this loop (the CST820), which its interrupt has kept. Keep
	 * reading while a finger is down so the release is seen */
	if (touch_int.port && !atomic_cas(&touch_edge, 1, 0) &&
	    gpio_pin_get_dt(&touch_int) != 1 && !touch.down) {
		return;
	}
	if (touch_read(&fingers, &x, &y) != 0) {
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

/* ---- shell: write an image into the NAND (STATUS B17) ----
 * A new board's NAND is blank. tools/w1_flash.py, over the bring-up pads:
 *   img begin <part> <size> <crc32>   part: golden bit_a bit_b fw_a fw_b assets,
 *                                     or a block-aligned byte offset (4 MB)
 *   img data <base64>                 up to 512 bytes a line
 *   img end                           the last page, read back, CRC check
 *   img abort
 * Each answers "img ok ..." or "img err <why>". Only while the FPGA is off;
 * the NAND's rail is up from begin to end. Written 2026-12-17: the writer
 * (w1esp/w1_imgw.c) is tested on the PC, this shell part is not built yet. */
static struct w1_imgw imgw;
static atomic_t img_busy;

static const struct {
	const char *name;
	uint32_t off, size;
} img_parts[] = {
	{"golden", W1_PART_BIT_GOLDEN, W1_PART_SIZE}, {"bit_a", W1_PART_BIT_A, W1_PART_SIZE},
	{"bit_b", W1_PART_BIT_B, W1_PART_SIZE},       {"fw_a", W1_PART_FW_A, W1_PART_SIZE},
	{"fw_b", W1_PART_FW_B, W1_PART_SIZE},
	{"assets", W1_PART_ASSETS, 0x20000000u - W1_PART_ASSETS}, /* 512 MB W25N04KV */
};

static void img_stop(void)
{
	if (atomic_cas(&img_busy, 1, 0)) {
		hal.fpga_power(hal.ctx, false);
		w1_sleep_hold(W1_AWAKE_IMAGE, false);
	}
}

static int img_result(const struct shell *sh, int r)
{
	if (r != 0) {
		shell_print(sh, "img err %s", imgw.err ? imgw.err : "?");
		img_stop();
		return 0;
	}
	shell_print(sh, "img ok %u", imgw.got);
	return 0;
}

static int cmd_img_begin(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t off = 0, size = W1_PART_SIZE;
	bool found = false;

	ARG_UNUSED(argc);
	for (size_t i = 0; i < ARRAY_SIZE(img_parts); i++) {
		if (strcmp(argv[1], img_parts[i].name) == 0) {
			off = img_parts[i].off;
			size = img_parts[i].size;
			found = true;
		}
	}
	if (!found) {
		char *end;

		off = strtoul(argv[1], &end, 0);
		if (*end || off < W1_PART_BIT_GOLDEN) {
			shell_print(sh, "img err unknown partition %s", argv[1]);
			return 0;
		}
	}
	if (esp.st != W1_OFF || w1_esp_in_game(&esp) || atomic_get(&play_req)) {
		shell_print(sh, "img err the FPGA is on: turn it off first");
		return 0;
	}
	img_stop();
	atomic_set(&img_busy, 1);
	w1_sleep_hold(W1_AWAKE_IMAGE, true);
	hal.fpga_power(hal.ctx, true);          /* the NAND's rail; the FPGA stays unconfigured */
	k_msleep(esp.t.rails_ms);
	return img_result(sh, w1_imgw_begin(&imgw, &hal, off, size, strtoul(argv[2], NULL, 0),
					    strtoul(argv[3], NULL, 16)));
}

static int cmd_img_data(const struct shell *sh, size_t argc, char **argv)
{
	static uint8_t buf[640];
	size_t n;

	ARG_UNUSED(argc);
	if (!atomic_get(&img_busy)) {
		shell_print(sh, "img err no image begun");
		return 0;
	}
	if (base64_decode(buf, sizeof(buf), &n, (const uint8_t *)argv[1], strlen(argv[1])) != 0) {
		shell_print(sh, "img err bad base64");
		img_stop();
		return 0;
	}
	return img_result(sh, w1_imgw_write(&imgw, buf, (uint32_t)n));
}

static int cmd_img_end(const struct shell *sh, size_t argc, char **argv)
{
	int r;

	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	if (!atomic_get(&img_busy)) {
		shell_print(sh, "img err no image begun");
		return 0;
	}
	r = w1_imgw_end(&imgw);
	if (r == 0) {
		shell_print(sh, "img ok %u bytes, crc %08x, read back", imgw.size, imgw.crc);
		img_stop();
		return 0;
	}
	return img_result(sh, r);
}

static int cmd_img_abort(const struct shell *sh, size_t argc, char **argv)
{
	ARG_UNUSED(argc);
	ARG_UNUSED(argv);
	img_stop();
	shell_print(sh, "img ok aborted");
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(img_cmds,
	SHELL_CMD_ARG(begin, NULL, "<part> <size> <crc32 hex>", cmd_img_begin, 4, 0),
	SHELL_CMD_ARG(data, NULL, "<base64, up to 512 bytes>", cmd_img_data, 2, 0),
	SHELL_CMD_ARG(end, NULL, "finish, read back, check", cmd_img_end, 1, 0),
	SHELL_CMD_ARG(abort, NULL, "stop, rail off", cmd_img_abort, 1, 0),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(img, &img_cmds, "write an image into the NAND (tools/w1_flash.py)", NULL);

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

#ifdef CONFIG_W1_WATCHDOG
/* B18: a hung image must reset so MCUboot can swap the old one back */
static const struct device *const wdt = DEVICE_DT_GET(DT_ALIAS(watchdog0));
static int wdt_chan = -1;

static void wdt_start(void)
{
	struct wdt_timeout_cfg cfg = {
		.window.max = CONFIG_W1_WATCHDOG_MS,
		.flags = WDT_FLAG_RESET_SOC,
	};

	if (!device_is_ready(wdt)) {
		LOG_ERR("watchdog not ready");
		return;
	}
	wdt_chan = wdt_install_timeout(wdt, &cfg);
	if (wdt_chan < 0 || wdt_setup(wdt, WDT_OPT_PAUSE_HALTED_BY_DBG) != 0) {
		LOG_ERR("watchdog setup failed (%d)", wdt_chan);
		wdt_chan = -1;
	}
}

static inline void wdt_kick(void)
{
	if (wdt_chan >= 0) {
		wdt_feed(wdt, wdt_chan);
	}
}
#else
static inline void wdt_start(void) {}
static inline void wdt_kick(void) {}
#endif

/* ---- the battery is nearly empty (contract section 11) ----
 * At 3.4 V under load a game is left the normal way, which saves it, and the
 * FPGA stays off until the cell is back over 3.55 V. The charger only cuts the
 * power at 3.0 V: by then the panel is out of its range and a save is lost. */
#define BATT_LOW_MV 3400
#define BATT_OK_MV  3550
/* Under 3.3 V the panel is out of its range (its datasheet: VBAT 3.3 to 4.5 V),
 * and at 3.0 V the charger chip cuts the power without a word, lets go again
 * once the resting cell is back over 3.15 V, and the watch would start and die
 * over and over. So it switches itself off first; the charger starts it again. */
#define BATT_OFF_MV      3300
#define BATT_OFF_WAIT_MS 8000   /* to read the message; a game was saved at 3.4 V */
static bool batt_low;
static uint8_t batt_empty;      /* readings in a row under BATT_OFF_MV */
static int64_t batt_off_ms;

/* the FPGA off, from the main loop: a game is saved first */
static void fpga_stop(void)
{
	if (w1_esp_in_game(&esp)) {
		w1_esp_exit_game(&esp);         /* the save comes back first */
	} else {
		w1_esp_shutdown(&esp, W1_PWR_BATTERY);
	}
}

static void battery_guard(void)
{
	static uint8_t fuel_seen;
	struct sensors_state s;

	sensors_snapshot(&s);
	if (!s.have_gauge || s.vcell_mv == 0) {
		return;
	}
	if (batt_low) {
		batt_low = s.vcell_mv < BATT_OK_MV;
	} else if (s.vcell_mv < BATT_LOW_MV) {
		batt_low = true;
		LOG_WRN("battery at %u mV: the FPGA stays off", s.vcell_mv);
		lite_notify("Battery", "Nearly empty", "Games are off until it is charged.");
	}
	if (batt_low && esp.st == W1_RUN) {
		fpga_stop();
	}
	if (s.fuel_n != fuel_seen) {            /* a new reading (15 s, idle 60 s) */
		fuel_seen = s.fuel_n;
		batt_empty = s.vcell_mv < BATT_OFF_MV && !charger_present()
				     ? MIN(batt_empty + 1, 3) : 0;
		if (batt_empty == 2) {          /* not one sag under a radio burst */
			LOG_WRN("battery at %u mV: switching off", s.vcell_mv);
			lite_notify("Battery", "Empty", "Switching off. The charger starts it again.");
			batt_off_ms = k_uptime_get() + BATT_OFF_WAIT_MS;
		}
	}
	if (batt_empty < 2 || charger_present()) {
		batt_off_ms = 0;
	} else if (batt_off_ms && k_uptime_get() >= batt_off_ms) {
		batt_off_ms = k_uptime_get() + 60000;   /* again if the chip did not answer */
		charger_request_power_off();
	}
}

/* ---- the watch is too hot (src/heat.c, w1esp/w1_heat.h) ----
 * The FPGA stops the same way as on an empty battery and stays off until the
 * watch has cooled. If the ESP32 still gets hotter, the charger chip cuts the
 * power; on the charger it cannot, and then this asks again every minute. */
#define HEAT_OFF_WAIT_MS  15000     /* for the game to save, and to read the message */
#define HEAT_OFF_AGAIN_MS 60000
static bool too_hot;
static int64_t heat_off_ms;

static void heat_guard(void)
{
	enum w1_heat_state s = heat_poll(w1_sleep_idle());
	int64_t now = k_uptime_get();

	too_hot = s != W1_HEAT_OK;
	if (too_hot && esp.st == W1_RUN) {
		lite_notify("Temperature", "Too hot", "Games are off until it has cooled.");
		fpga_stop();
	}
	if (s != W1_HEAT_CRIT) {
		heat_off_ms = 0;
	} else if (heat_off_ms == 0) {
		heat_off_ms = now + HEAT_OFF_WAIT_MS;
		lite_notify("Temperature", "Much too hot", "Switching off. The charger starts it again.");
	} else if (now >= heat_off_ms) {
		heat_off_ms = now + HEAT_OFF_AGAIN_MS;
		charger_request_power_off();
	}
}

/* ---- the FPGA thread (main) ---- */

int main(void)
{
	struct w1_slot_state slots = {0};
	bool bt_ok = false;
	bool img_confirmed = false;

	/* Arm the 10 s hardware watchdog FIRST, before any hardware or BLE init,
	 * so a broken OTA that hangs during boot still resets and triggers
	 * MCUboot rollback even without a physical reset button. */
	wdt_start();

	if (hal_init() != 0) {
		LOG_ERR("FPGA pins not ready");
		return 0;
	}
	wdt_kick();
	if (touch_int.port) {
		gpio_pin_configure_dt(&touch_int, GPIO_INPUT);
	}
#ifdef W1_SIDE_BUTTON
	if (gpio_is_ready_dt(&side_btn)) {
		gpio_pin_configure_dt(&side_btn, GPIO_INPUT);
	}
#endif
	irq_setup();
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

	charger_init();
	heat_init();
	crown_init();
	haptics_init();
	sensors_init();
	audio_init();
	wdt_kick();
	lite_start(play_from_face);
	bt_ok = (phone_init(&esp) == 0);
	if (!bt_ok) {
		LOG_ERR("no Bluetooth: the phone cannot reach the watch");
	}
	wdt_kick();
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
		/* with the screen and the FPGA off: wake on the touch and expander
		 * interrupts (irq_setup), else poll every 50 ms; the slow loop
		 * (phone, haptics, charger) runs at least every 250 ms; light-sleep
		 * in between (src/sleep.c) */
		int n = hal_uart_read(b, sizeof(b), w1_sleep_idle() ? (irq_wake ? 250 : 50) : 2);

		if (n > 0) {
			w1_esp_rx(&esp, b, (size_t)n);
		}
		wdt_kick();
		w1_esp_poll(&esp);
		phone_poll();
		haptics_poll();
		charger_poll();
		sensors_poll(w1_sleep_idle());
		battery_guard();
		heat_guard();
		/* the crown: its turns go to the face while the FPGA is off */
		crown_poll(w1_sleep_idle(), esp.st == W1_OFF);
		if (crown_held_in_game() && w1_esp_in_game(&esp)) {
			w1_esp_exit_game(&esp);         /* saves, then the face */
		}
#ifdef CONFIG_BOOTLOADER_MCUBOOT
		/* B18 (esp32/ota.conf): confirm a test OTA only once Bluetooth is
		 * up AND the main loop has survived a full pass of sensors/crown/link. */
		if (bt_ok && !img_confirmed) {
			if (!boot_is_img_confirmed()) {
				if (boot_write_img_confirmed() == 0) {
					LOG_INF("new firmware confirmed (BT + main loop healthy)");
				} else {
					LOG_ERR("could not confirm the new firmware");
				}
			}
			img_confirmed = true;
		}
#else
		ARG_UNUSED(bt_ok);
		ARG_UNUSED(img_confirmed);
#endif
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
		if (batt_low && atomic_cas(&play_req, 1, 0)) {
			lite_notify("Battery", "Nearly empty", "Charge the watch to play.");
		}
		if (too_hot && atomic_cas(&play_req, 1, 0)) {
			lite_notify("Temperature", "Too hot", "Let the watch cool down to play.");
		}
		if (!atomic_get(&img_busy) && atomic_cas(&play_req, 1, 0) &&
		    w1_esp_play(&esp, (uint32_t)atomic_get(&play_asset), BACK_HOME) != 0) {
			LOG_WRN("a game is already starting or running");
		}
		w1_sleep_hold(W1_AWAKE_FPGA, esp.st != W1_OFF
#ifdef CONFIG_W1_DEVKIT_GAME
			      || devkit_game_running()
#endif
			      );
		/* touch: the FPGA's while it runs, the ESP32's face while it is off */
		if ((esp.st == W1_RUN || (esp.st == W1_OFF && IS_ENABLED(CONFIG_W1_LITE))) &&
		    device_is_ready(touch_i2c.bus)) {
			touch_poll();
		}
#ifdef W1_SIDE_BUTTON
		if (gpio_is_ready_dt(&side_btn)
#ifdef CONFIG_W1_DEVKIT_GAME
		    && !devkit_game_running()
#endif
		    ) {
			bool down = gpio_pin_get_dt(&side_btn) == 1;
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
