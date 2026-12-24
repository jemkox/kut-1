/*
 * phone.c — the phone over Bluetooth LE: Gadgetbridge's Bangle.js protocol
 * (w1esp/w1_gb.c) on Zephyr's Nordic UART service.
 *
 * Gadgetbridge pairs with devices whose name starts "Bangle.js",
 * "Espruino", "Puck.js", "Pixl.js" or "MDBT42Q" and that offer the Nordic
 * UART service; the watch advertises as CONFIG_BT_DEVICE_NAME ("Espruino
 * W1") so that Gadgetbridge's Bangle.js support talks to it.
 *
 * Bytes from the phone go through a ring buffer to the FPGA thread
 * (main.c), which owns the link: phone_poll() parses them there. Messages
 * for the FPGA wait in a small queue while it is off or booting and go
 * out once it runs. The time goes to the ESP32's own clock as well.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdio.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/services/nus.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/ring_buffer.h>

#include "audio.h"
#include "hal.h"
#include "haptics.h"
#include "lite.h"
#include "phone.h"
#include "w1_gb.h"
#include "w1_haptic.h"
#include "voice.h"

LOG_MODULE_REGISTER(w1_phone, LOG_LEVEL_INF);

RING_BUF_DECLARE(phone_rx, 2048);
static struct bt_conn *conn;
static struct w1_gb gb;
static struct w1_gb_music music;
static struct w1_esp *esp;

/* messages for the FPGA while it is not running: the newest QN */
#define QN 8
static struct {
	uint8_t type;
	uint16_t len;
	uint8_t p[260];
} q[QN];
static int q_head, q_n;

static const struct bt_data ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME, sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};
static const struct bt_data sd[] = {
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_NUS_SRV_VAL),
};

/* 30-60 ms apart for the first half minute, so the phone finds the watch at
 * once; then 1-1.2 s, or a watch away from its phone would spend more on
 * advertising than on everything else asleep */
#define ADV_FAST_S 30
static void adv_slow(struct k_work *w);
static K_WORK_DELAYABLE_DEFINE(adv_slow_work, adv_slow);

static void adv_start(const struct bt_le_adv_param *param)
{
	int e = bt_le_adv_start(param, ad, ARRAY_SIZE(ad), sd, ARRAY_SIZE(sd));

	if (e && e != -EALREADY) {
		LOG_ERR("advertising failed (%d)", e);
	}
}

static void adv_slow(struct k_work *w)
{
	ARG_UNUSED(w);
	if (conn || bt_le_adv_stop() != 0) {
		return;
	}
	adv_start(BT_LE_ADV_PARAM(BT_LE_ADV_OPT_CONN, BT_GAP_ADV_SLOW_INT_MIN,
				  BT_GAP_ADV_SLOW_INT_MAX, NULL));
}

static void advertise(void)
{
	adv_start(BT_LE_ADV_CONN_FAST_1);
	k_work_reschedule(&adv_slow_work, K_SECONDS(ADV_FAST_S));
}

static void connected(struct bt_conn *c, uint8_t err)
{
	if (err) {
		return;
	}
	conn = bt_conn_ref(c);
	lite_phone(true);
	LOG_INF("phone connected");
}

static void disconnected(struct bt_conn *c, uint8_t reason)
{
	ARG_UNUSED(c);
	if (conn) {
		bt_conn_unref(conn);
		conn = NULL;
	}
	lite_phone(false);
	LOG_INF("phone disconnected (%u)", reason);
}

static void recycled(void)
{
	advertise();
}

BT_CONN_CB_DEFINE(conn_cb) = {
	.connected = connected,
	.disconnected = disconnected,
	.recycled = recycled,
};

/* pairing: a code on the watch, typed on the phone. Firmware updates over
 * Bluetooth (ota.conf) are only open to a phone paired this way */
static void pair_code(struct bt_conn *c, unsigned int code)
{
	char t[16];

	ARG_UNUSED(c);
	snprintf(t, sizeof(t), "%06u", code);
	lite_notify("Bluetooth", "Pairing code", t);
	LOG_INF("pairing code %s", t);
}

static void pair_cancel(struct bt_conn *c)
{
	ARG_UNUSED(c);
	LOG_WRN("pairing cancelled");
}

static struct bt_conn_auth_cb auth_cb = {
	.passkey_display = pair_code,
	.cancel = pair_cancel,
};

/* the Bluetooth thread: just queue the bytes */
static void received(struct bt_conn *c, const void *data, uint16_t len, void *ctx)
{
	ARG_UNUSED(c);
	ARG_UNUSED(ctx);
	if (ring_buf_put(&phone_rx, data, len) != len) {
		LOG_WRN("phone bytes dropped");
	}
}

static struct bt_nus_cb nus_cb = {.received = received};

/* a line for the phone, in MTU-sized pieces; when the stack's buffers are
 * full (a long line: the watch's speech), wait for them, for up to 2 s at a
 * time. false if the line did not all go */
static bool send_line(const char *s, size_t n)
{
	uint16_t chunk;

	if (!conn) {
		return false;
	}
	chunk = (uint16_t)(bt_gatt_get_mtu(conn) - 3);
	for (size_t o = 0; o < n; o += chunk) {
		int r, tries = 0;

		while ((r = bt_nus_send(conn, s + o, (uint16_t)MIN(chunk, n - o))) == -ENOMEM && tries++ < 400) {
			k_msleep(5);
		}
		if (r != 0) {
			LOG_WRN("line to the phone cut at %u of %u bytes (%d)", (unsigned)o, (unsigned)n, r);
			return false;
		}
	}
	return true;
}

bool phone_send(const char *s, size_t n)
{
	return send_line(s, n);
}

bool phone_connected(void)
{
	return conn != NULL;
}

bool phone_music_cmd(uint8_t cmd)
{
	char line[96];
	uint8_t p[1] = {cmd};
	size_t n = w1_gb_from_link(W1_MUSIC, p, 1, line, sizeof(line));

	return n > 0 && send_line(line, n);
}

bool phone_notify_action(uint32_t id, uint8_t act, uint8_t reply_idx)
{
	char line[160];
	uint8_t p[6];
	size_t n;

	w1_put32(p, id);
	p[4] = act;
	p[5] = reply_idx;
	n = w1_gb_from_link(W1_NOTIFY_ACTION, p, sizeof(p), line, sizeof(line));
	return n > 0 && send_line(line, n);
}

bool phone_find_phone(bool on)
{
	char line[64];
	uint8_t p[1] = {on ? 1 : 0};
	size_t n = w1_gb_from_link(W1_FIND_PHONE, p, 1, line, sizeof(line));

	return n > 0 && send_line(line, n);
}

static void to_fpga(uint8_t type, const uint8_t *p, uint16_t len)
{
	if (len > sizeof(q[0].p)) {
		return;
	}
	if (esp->st == W1_RUN && w1_esp_send(esp, type, p, len) == 0) {
		return;
	}
	q[(q_head + q_n) % QN].type = type;
	q[(q_head + q_n) % QN].len = len;
	memcpy(q[(q_head + q_n) % QN].p, p, len);
	if (q_n < QN) {
		q_n++;
	} else {
		q_head = (q_head + 1) % QN;     /* full: the oldest goes */
	}
}

static void from_phone(void *ctx, const struct w1_gb_msg *m)
{
	uint8_t p[260];
	uint16_t len;
	uint8_t type;

	ARG_UNUSED(ctx);
	switch (m->kind) {
	case W1_GB_TIME:
		hal_set_time((uint64_t)m->unix_s * 1000, m->tz_min);
		w1_esp_time_changed(esp);
		LOG_INF("time from the phone, zone %d min", m->tz_min);
		return;
	case W1_GB_HTTP:
		voice_http(m);                  /* the answer to the watch's web request */
		return;
	case W1_GB_FIND:
		/* find the watch: pulse until the phone says stop (and flash screen) */
		lite_find_watch(m->on);
		if (m->on) {
			haptics_play(W1_FX_PULSING_STRONG, W1_HAPTIC_FOREVER);
			audio_chime(W1_CHIME_FIND);
		} else {
			haptics_stop();
		}
		return;
	default:
		if (m->kind == W1_GB_NOTIFY) {
			LOG_INF("notification %u from %s: %s", m->id, m->src, m->title);
			lite_notify_ex(m->id, m->src, m->title[0] ? m->title : m->sender, m->body, m->reply);
		} else if (m->kind == W1_GB_NOTIFY_DEL) {
			lite_notify_del(m->id);
		} else if (m->kind == W1_GB_CALL) {
			LOG_INF("call %s: %s", m->cmd, m->name[0] ? m->name : m->number);
			if (strcmp(m->cmd, "incoming") == 0) {
				lite_call(true, m->name[0] ? m->name : m->number, m->number);
			} else if (strcmp(m->cmd, "end") == 0 || strcmp(m->cmd, "reject") == 0 ||
				   strcmp(m->cmd, "accept") == 0 || strcmp(m->cmd, "start") == 0) {
				lite_call(false, "", "");
			}
		} else if (m->kind == W1_GB_WEATHER) {
			int32_t c10 = m->temp_k * 10 - 2732;

			lite_weather((int16_t)c10, (uint8_t)CLAMP(m->hum, 0, 100),
				     (uint16_t)m->code, m->txt, m->loc);
		} else if (m->kind != W1_GB_MUSICINFO && m->kind != W1_GB_MUSICSTATE) {
			LOG_INF("from the phone: %s", m->t);
		}
		type = w1_gb_to_link(m, &music, p, &len);
		if (m->kind == W1_GB_MUSICINFO || m->kind == W1_GB_MUSICSTATE) {
			lite_music(music.state, music.artist, music.track);
		}
		if (type == W1_NOTIFICATION) {
			/* a call pulses until it is answered or ends, a message
			 * clicks twice */
			if (w1_get32(p) == W1_CALL_ID) {
				haptics_play(W1_FX_PULSING_STRONG, W1_HAPTIC_FOREVER);
				audio_chime(W1_CHIME_CALL);
			} else {
				haptics_play(W1_FX_DOUBLE_CLICK, 0);
				audio_chime(W1_CHIME_NOTIFY);
			}
		} else if (type == W1_NOTIFY_DELETE && w1_get32(p) == W1_CALL_ID) {
			haptics_stop();
		}
		if (type) {
			to_fpga(type, p, len);
		}
	}
}

int phone_init(struct w1_esp *e)
{
	int r;

	esp = e;
	w1_gb_init(&gb);
	r = bt_enable(NULL);
	if (r) {
		LOG_ERR("Bluetooth failed (%d)", r);
		return r;
	}
	if (IS_ENABLED(CONFIG_BT_SETTINGS)) {
		settings_load_subtree("bt");    /* the paired phone, after a restart */
	}
	bt_conn_auth_cb_register(&auth_cb);
	bt_nus_cb_register(&nus_cb, NULL);
	advertise();
	LOG_INF("advertising as \"%s\"", CONFIG_BT_DEVICE_NAME);
	return 0;
}

void phone_poll(void)
{
	uint8_t b[128];
	uint32_t n;

	while ((n = ring_buf_get(&phone_rx, b, sizeof(b))) > 0) {
		if (w1_gb_input(&gb, b, n, from_phone, NULL) > 0) {
			LOG_DBG("phone line not understood");
		}
	}
	while (q_n && esp->st == W1_RUN && w1link_space(&esp->link) > 1) {
		w1_esp_send(esp, q[q_head].type, q[q_head].p, q[q_head].len);
		q_head = (q_head + 1) % QN;
		q_n--;
	}
}

uint8_t phone_from_fpga(uint8_t type, const uint8_t *p, uint16_t len)
{
	char line[320];
	size_t n = w1_gb_from_link(type, p, len, line, sizeof(line));

	if (n == 0) {
		return W1_ACK_UNKNOWN;
	}
	send_line(line, n);
	return W1_ACK_OK;
}
