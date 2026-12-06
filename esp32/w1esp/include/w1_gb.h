/*
 * w1_gb.h — the phone side: Gadgetbridge (the free Android companion app)
 * through its Bangle.js protocol, text lines over the BLE Nordic UART
 * service. Plain C, tested on the PC (tests/esp32).
 *
 * Phone to watch, one line each:
 *   \x10setTime(1794580025);E.setTimeZone(1.0);(...)\n
 *   \x10GB({"t":"notify","id":1,"src":"Signal","title":"Ana","body":"hi"})\n
 * The "JSON" is JavaScript as Espruino reads it: strings may hold \xHH,
 * \uHHHH, \N octal and raw Latin-1 bytes, or come as atob("base64").
 * Watch to phone: one JSON object a line, {"t":"info","msg":"..."} etc.
 *
 * w1_gb_input() turns the phone's lines into struct w1_gb_msg;
 * w1_gb_to_link() turns those into link messages for the FPGA (contract
 * §10.4); w1_gb_from_link() turns the FPGA's messages into lines for the
 * phone. Text reaches the link as UTF-8.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_GB_H
#define W1_GB_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum w1_gb_kind {
	W1_GB_TIME = 1,       /* unix_s, tz_min */
	W1_GB_NOTIFY,         /* id, src, title, body, sender, reply */
	W1_GB_NOTIFY_DEL,     /* id */
	W1_GB_CALL,           /* cmd, name, number */
	W1_GB_MUSICINFO,      /* artist, track, dur */
	W1_GB_MUSICSTATE,     /* state, position */
	W1_GB_WEATHER,        /* temp_k, hum, code, txt, loc */
	W1_GB_FIND,           /* on: find the watch (buzz) */
	W1_GB_HTTP,           /* hid, resp (or err): the answer to the watch's web request */
	W1_GB_OTHER,          /* a GB({...}) the watch does not use: t holds its type */
};

struct w1_gb_msg {
	enum w1_gb_kind kind;
	char t[16];
	int64_t unix_s;
	int16_t tz_min;
	uint32_t id;
	bool reply, on;
	int32_t temp_k, hum, code, dur, position;
	char src[32], title[96], body[420], sender[48];
	char cmd[16], name[96], number[32];
	char artist[96], track[96], state[8];
	char txt[48], loc[48];
	char hid[24], resp[1200], err[96];
};

struct w1_gb {
	char line[2400];
	size_t n;
	bool over;
	struct w1_gb_msg msg;
};

typedef void (*w1_gb_cb)(void *ctx, const struct w1_gb_msg *m);

void w1_gb_init(struct w1_gb *g);
/* bytes from the phone; calls cb for each message understood. Returns
 * the number of lines that could not be parsed. */
int w1_gb_input(struct w1_gb *g, const uint8_t *b, size_t n, w1_gb_cb cb, void *ctx);

/* the music state the phone sent last (musicinfo and musicstate come
 * apart; the link's MUSIC message carries both) */
struct w1_gb_music {
	char artist[96], track[96];
	uint8_t state;        /* 0 stopped, 1 playing, 2 paused */
	uint16_t position_s;
};

/* a link message for the FPGA (W1_NOTIFICATION, W1_NOTIFY_DELETE,
 * W1_MUSIC, W1_WEATHER) from one phone message; returns its type and
 * fills p / len, or 0 when the FPGA gets nothing (time, find: the ESP32
 * itself handles them) */
uint8_t w1_gb_to_link(const struct w1_gb_msg *m, struct w1_gb_music *music, uint8_t *p,
		      uint16_t *len);
/* the line for the phone (with its \n) from one FPGA message
 * (NOTIFY_ACTION, MUSIC, FIND_PHONE, LOG); returns its length, or 0 */
size_t w1_gb_from_link(uint8_t type, const uint8_t *p, uint16_t len, char *out, size_t cap);
/* {"t":"status","bat":N,"chg":C} for the phone */
size_t w1_gb_status(int bat_pct, bool charging, char *out, size_t cap);

#endif
