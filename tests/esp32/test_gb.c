/*
 * test_gb.c — the Gadgetbridge layer (esp32/w1esp/w1_gb.c) on the PC, fed
 * the lines Gadgetbridge's BangleJSDeviceSupport builds (its setTime line,
 * GB({...}) with jsonToString's escapes and atob), and the lines it gets
 * back. Part of `make esp_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_gb.h"
#include "w1proto.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static struct w1_gb_msg got[16];
static int n_got;

static void cb(void *ctx, const struct w1_gb_msg *m)
{
	(void)ctx;
	if (n_got < 16) {
		got[n_got++] = *m;
	}
}

static int feed(struct w1_gb *g, const char *s)
{
	n_got = 0;
	return w1_gb_input(g, (const uint8_t *)s, strlen(s), cb, NULL);
}

int main(void)
{
	struct w1_gb g;
	struct w1_gb_music mu = {0};
	uint8_t p[300];
	uint16_t len;
	char out[300];
	size_t n;

	w1_gb_init(&g);

	/* setTime, as transmitTime() sends it */
	CHECK(feed(&g, "\x10setTime(1794580025);E.setTimeZone(1.0);(s=>s&&(s.timezone=1.0,"
		       "require('Storage').write('setting.json',s)))(require('Storage')"
		       ".readJSON('setting.json',1))\n") == 0);
	CHECK(n_got == 1 && got[0].kind == W1_GB_TIME && got[0].unix_s == 1794580025 &&
	      got[0].tz_min == 60);
	CHECK(feed(&g, "\x10setTime(1794580025);E.setTimeZone(-3.5);\n") == 0);
	CHECK(n_got == 1 && got[0].tz_min == -210);
	CHECK(feed(&g, "\x10setTime(1794580025);E.setTimeZone(5.75);\n") == 0 && got[0].tz_min == 345);

	/* a notification: Latin-1 in \x (é = E9h is in GB's C2h-F4h range),
	 * a raw Latin-1 byte (ü = FCh), \u for the euro sign, \n, \" and \\,
	 * octal \1 and \x01 before a digit, \20 (DLE) */
	CHECK(feed(&g, "\x10GB({\"t\":\"notify\",\"id\":1234567,\"src\":\"Signal\",\"title\":\"Caf\\xe9 "
		       "\xfc\",\"body\":\"5 \\u20ac\\nsaid \\\"hi\\\" \\\\o/ \\1x\\x015\\20\","
		       "\"sender\":\"Ana\",\"tel\":\"+90\",\"reply\":true})\n") == 0);
	CHECK(n_got == 1 && got[0].kind == W1_GB_NOTIFY && got[0].id == 1234567 && got[0].reply);
	CHECK(strcmp(got[0].src, "Signal") == 0);
	CHECK(strcmp(got[0].title, "Caf\xc3\xa9 \xc3\xbc") == 0);
	CHECK(strcmp(got[0].body, "5 \xe2\x82\xac\nsaid \"hi\" \\o/ \x01x\x01" "5\x10") == 0);
	CHECK(strcmp(got[0].sender, "Ana") == 0);
	/* to the FPGA: NOTIFICATION id, kind, replies, app NUL title NUL body */
	CHECK(w1_gb_to_link(&got[0], &mu, p, &len) == W1_NOTIFICATION);
	CHECK(w1_get32(p) == 1234567 && p[4] == 1 && p[5] == 3);
	CHECK(strcmp((char *)p + 6, "Signal") == 0 &&
	      strcmp((char *)p + 13, "Caf\xc3\xa9 \xc3\xbc") == 0);
	CHECK(len == 13 + strlen("Caf\xc3\xa9 \xc3\xbc") + 1 + strlen(got[0].body));

	/* atob when base64 is shorter: "\x01\x02\x03\x04\x05\x06" */
	CHECK(feed(&g, "\x10GB({\"t\":\"notify\",\"id\":5,\"src\":\"x\",\"title\":atob(\"QUJD\"),"
		       "\"body\":atob(\"aGVsbG8gd29ybGQ=\")})\n") == 0);
	CHECK(n_got == 1 && strcmp(got[0].title, "ABC") == 0 &&
	      strcmp(got[0].body, "hello world") == 0 && !got[0].reply);

	/* bare keys too (Espruino accepts them), and a deletion */
	CHECK(feed(&g, "GB({t:\"notify-\",id:1234567})\n") == 0);
	CHECK(n_got == 1 && got[0].kind == W1_GB_NOTIFY_DEL && got[0].id == 1234567);
	CHECK(w1_gb_to_link(&got[0], &mu, p, &len) == W1_NOTIFY_DELETE && len == 4 &&
	      w1_get32(p) == 1234567);

	/* a line split over BLE packets, two lines in one */
	n_got = 0;
	{
		const char *first = "\x10GB({\"t\":\"call\",\"cmd\":\"inc";

		CHECK(w1_gb_input(&g, (const uint8_t *)first, strlen(first), cb, NULL) == 0);
	}
	CHECK(n_got == 0);
	{
		const char *rest = "oming\",\"name\":\"Mom\",\"number\":\"+905551234\"})\n"
				   "\x10GB({\"t\":\"call\",\"cmd\":\"end\",\"name\":\"\",\"number\":\"\"})\n";

		CHECK(w1_gb_input(&g, (const uint8_t *)rest, strlen(rest), cb, NULL) == 0);
	}
	CHECK(n_got == 2 && got[0].kind == W1_GB_CALL && strcmp(got[0].cmd, "incoming") == 0 &&
	      strcmp(got[0].name, "Mom") == 0 && strcmp(got[0].number, "+905551234") == 0);
	CHECK(w1_gb_to_link(&got[0], &mu, p, &len) == W1_NOTIFICATION && w1_get32(p) == W1_CALL_ID &&
	      p[4] == 2 && strcmp((char *)p + 6, "Phone") == 0 && strcmp((char *)p + 12, "Mom") == 0);
	CHECK(w1_gb_to_link(&got[1], &mu, p, &len) == W1_NOTIFY_DELETE && w1_get32(p) == W1_CALL_ID);

	/* music: info and state come apart, each MUSIC carries both */
	CHECK(feed(&g, "\x10GB({\"t\":\"musicinfo\",\"artist\":\"Bar\\xe7\\u0131\\u015f Man\\xe7o\","
		       "\"album\":\"x\",\"track\":\"Gesi Ba\\u011flar\\u0131\",\"dur\":240,\"c\":1,\"n\":1})\n"
		       "\x10GB({\"t\":\"musicstate\",\"state\":\"play\",\"position\":63,\"shuffle\":1,"
		       "\"repeat\":1})\n") == 0);
	CHECK(n_got == 2 && got[0].kind == W1_GB_MUSICINFO && got[1].kind == W1_GB_MUSICSTATE);
	CHECK(w1_gb_to_link(&got[0], &mu, p, &len) == W1_MUSIC && p[0] == W1_MUSIC_STOPPED);
	CHECK(w1_gb_to_link(&got[1], &mu, p, &len) == W1_MUSIC);
	CHECK(p[0] == W1_MUSIC_PLAYING && w1_get16(p + 1) == 63);
	CHECK(strcmp((char *)p + 3, "Bar\xc3\xa7\xc4\xb1\xc5\x9f Man\xc3\xa7o") == 0);
	CHECK(memcmp(p + 3 + strlen((char *)p + 3) + 1, "Gesi Ba\xc4\x9flar\xc4\xb1", 14) == 0);

	/* weather: Kelvin to tenths of a degree */
	CHECK(feed(&g, "\x10GB({\"t\":\"weather\",\"temp\":288,\"hi\":291,\"lo\":280,\"hum\":64,"
		       "\"rain\":10,\"uv\":2,\"code\":801,\"txt\":\"few clouds\",\"wind\":12,\"wdir\":200,"
		       "\"loc\":\"Istanbul\"})\n") == 0);
	CHECK(n_got == 1 && got[0].kind == W1_GB_WEATHER && got[0].temp_k == 288);
	CHECK(w1_gb_to_link(&got[0], &mu, p, &len) == W1_WEATHER);
	CHECK((int16_t)w1_get16(p) == 148 && w1_get16(p + 2) == 801 && p[4] == 64 &&
	      len == 5 + 8 && memcmp(p + 5, "Istanbul", 8) == 0);

	/* find the watch, an alarm list (not ours: OTHER), nested values */
	CHECK(feed(&g, "\x10GB({\"t\":\"find\",\"n\":true})\n") == 0);
	CHECK(n_got == 1 && got[0].kind == W1_GB_FIND && got[0].on);
	CHECK(w1_gb_to_link(&got[0], &mu, p, &len) == 0);
	CHECK(feed(&g, "\x10GB({\"t\":\"alarm\",\"d\":[{\"h\":7,\"m\":30,\"rep\":31,\"on\":true}]})\n") == 0);
	CHECK(n_got == 1 && got[0].kind == W1_GB_OTHER && strcmp(got[0].t, "alarm") == 0);

	/* other JavaScript and broken lines are counted, not delivered */
	CHECK(feed(&g, "\x10load()\n\x10GB({\"t\":\"notify\",\"id\":1,\"title\":\"x)\n") == 2 &&
	      n_got == 0);
	CHECK(feed(&g, "\x10GB({\"t\":\"notify\",\"id\":2,\"body\":\"ok\"})\n") == 0 && n_got == 1);

	/* a long body is cut on a character boundary */
	{
		char line[1200];
		int k = snprintf(line, sizeof(line), "GB({\"t\":\"notify\",\"id\":3,\"body\":\"");

		for (int i = 0; i < 250; i++) {
			k += snprintf(line + k, sizeof(line) - (size_t)k, "\\xe9");   /* é, 2 bytes in UTF-8 */
		}
		snprintf(line + k, sizeof(line) - (size_t)k, "\"})\n");
		CHECK(feed(&g, line) == 0 && n_got == 1);
		CHECK(strlen(got[0].body) == 418 && ((uint8_t)got[0].body[417] & 0xC0) == 0x80);
	}

	/* back to the phone */
	w1_put32(p, 1234567);
	p[4] = 1;
	p[5] = 0;
	n = w1_gb_from_link(W1_NOTIFY_ACTION, p, 6, out, sizeof(out));
	CHECK(n && strcmp(out, "{\"t\":\"notify\",\"id\":1234567,\"n\":\"DISMISS\"}\n") == 0);
	p[4] = 4;
	p[5] = 1;
	n = w1_gb_from_link(W1_NOTIFY_ACTION, p, 6, out, sizeof(out));
	CHECK(n && strcmp(out, "{\"t\":\"notify\",\"id\":1234567,\"n\":\"REPLY\",\"msg\":\"On my way\"}\n") == 0);
	p[4] = 2;
	n = w1_gb_from_link(W1_NOTIFY_ACTION, p, 6, out, sizeof(out));
	CHECK(n && strcmp(out, "{\"t\":\"call\",\"n\":\"ACCEPT\"}\n") == 0);
	p[0] = 2;
	n = w1_gb_from_link(W1_MUSIC, p, 1, out, sizeof(out));
	CHECK(n && strcmp(out, "{\"t\":\"music\",\"n\":\"next\"}\n") == 0);
	p[0] = 1;
	n = w1_gb_from_link(W1_FIND_PHONE, p, 1, out, sizeof(out));
	CHECK(n && strcmp(out, "{\"t\":\"findPhone\",\"n\":true}\n") == 0);
	n = w1_gb_from_link(W1_LOG, (const uint8_t *)"saat \xc3\xa7ok \"ge\xc3\xa7\"", 16, out, sizeof(out));
	CHECK(n && strcmp(out, "{\"t\":\"info\",\"msg\":\"saat \\u00e7ok \\\"ge\\u00e7\\\"\"}\n") == 0);
	n = w1_gb_status(87, true, out, sizeof(out));
	CHECK(n && strcmp(out, "{\"t\":\"status\",\"bat\":87,\"chg\":1}\n") == 0);
	CHECK(w1_gb_from_link(W1_HEARTBEAT, p, 5, out, sizeof(out)) == 0);

	printf("gadgetbridge: %d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("test_gb: TEST PASSED\n");
	}
	return fails != 0;
}
