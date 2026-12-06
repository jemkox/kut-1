/*
 * w1_gb.c — Gadgetbridge's Bangle.js protocol (w1_gb.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_gb.h"
#include "w1proto.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- text */

/* append code point cp as UTF-8, if it fits whole (and the NUL) */
static void put_utf8(char *o, size_t *n, size_t cap, uint32_t cp)
{
	char b[4];
	size_t k;

	if (cp < 0x80) {
		b[0] = (char)cp;
		k = 1;
	} else if (cp < 0x800) {
		b[0] = (char)(0xC0 | cp >> 6);
		b[1] = (char)(0x80 | (cp & 0x3F));
		k = 2;
	} else {
		b[0] = (char)(0xE0 | (cp >> 12 & 0x0F));
		b[1] = (char)(0x80 | (cp >> 6 & 0x3F));
		b[2] = (char)(0x80 | (cp & 0x3F));
		k = 3;
	}
	if (*n + k < cap) {
		memcpy(o + *n, b, k);
		*n += k;
	}
}

static int b64v(char c)
{
	if (c >= 'A' && c <= 'Z') {
		return c - 'A';
	}
	if (c >= 'a' && c <= 'z') {
		return c - 'a' + 26;
	}
	if (c >= '0' && c <= '9') {
		return c - '0' + 52;
	}
	return c == '+' ? 62 : c == '/' ? 63 : -1;
}

static int hexv(char c)
{
	return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
		: c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
}

/* ------------------------------------------------------------ the parser */

struct cur {
	const char *s, *e;
};

static void ws(struct cur *c)
{
	while (c->s < c->e && (*c->s == ' ' || *c->s == '\t' || *c->s == '\r')) {
		c->s++;
	}
}

static bool eat(struct cur *c, char ch)
{
	ws(c);
	if (c->s < c->e && *c->s == ch) {
		c->s++;
		return true;
	}
	return false;
}

/* a "..." string with Espruino's escapes, into UTF-8 */
static bool quoted(struct cur *c, char *o, size_t cap)
{
	size_t n = 0;

	if (!eat(c, '"')) {
		return false;
	}
	while (c->s < c->e && *c->s != '"') {
		uint32_t cp = (uint8_t)*c->s++;

		if (cp == '\\' && c->s < c->e) {
			char x = *c->s++;

			switch (x) {
			case 'b': cp = 8; break;
			case 't': cp = 9; break;
			case 'n': cp = 10; break;
			case 'v': cp = 11; break;
			case 'f': cp = 12; break;
			case 'r': cp = 13; break;
			case 'x':
				if (c->e - c->s < 2 || hexv(c->s[0]) < 0 || hexv(c->s[1]) < 0) {
					return false;
				}
				cp = (uint32_t)(hexv(c->s[0]) << 4 | hexv(c->s[1]));
				c->s += 2;
				break;
			case 'u':
				if (c->e - c->s < 4) {
					return false;
				}
				cp = 0;
				for (int k = 0; k < 4; k++) {
					if (hexv(c->s[k]) < 0) {
						return false;
					}
					cp = cp << 4 | (uint32_t)hexv(c->s[k]);
				}
				c->s += 4;
				break;
			default:
				if (x >= '0' && x <= '7') {          /* up to 3 octal digits */
					cp = (uint32_t)(x - '0');
					for (int k = 0; k < 2 && c->s < c->e && *c->s >= '0' &&
							*c->s <= '7'; k++) {
						cp = cp * 8 + (uint32_t)(*c->s++ - '0');
					}
				} else {
					cp = (uint8_t)x;                    /* \" \\ \' and the rest */
				}
			}
		}
		put_utf8(o, &n, cap, cp);   /* raw bytes are ISO-8859-1 code points */
	}
	if (c->s >= c->e) {
		return false;
	}
	c->s++;
	if (cap) {
		o[n] = 0;
	}
	return true;
}

/* atob("...") */
static bool b64(struct cur *c, char *o, size_t cap)
{
	char raw[1200];
	size_t n = 0;
	uint32_t acc = 0;
	int bits = 0;

	if (!quoted(c, raw, sizeof(raw)) || !eat(c, ')')) {
		return false;
	}
	for (const char *p = raw; *p && *p != '='; p++) {
		int v = b64v(*p);

		if (v < 0) {
			return false;
		}
		acc = acc << 6 | (uint32_t)v;
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			put_utf8(o, &n, cap, acc >> bits & 0xFF);
		}
	}
	if (cap) {
		o[n] = 0;
	}
	return true;
}

enum { V_STR, V_NUM, V_BOOL, V_NULL, V_SKIP };

struct val {
	int kind;
	double num;
	char *str;
};

static bool skip_nested(struct cur *c)
{
	int depth = 0;

	do {
		if (c->s >= c->e) {
			return false;
		}
		if (*c->s == '"') {
			char dummy[1];

			if (!quoted(c, dummy, 0)) {
				return false;
			}
			continue;
		}
		depth += (*c->s == '{' || *c->s == '[') - (*c->s == '}' || *c->s == ']');
		c->s++;
	} while (depth > 0);
	return true;
}

static bool value(struct cur *c, struct val *v, char *pool, size_t cap)
{
	ws(c);
	if (c->s >= c->e) {
		return false;
	}
	v->str = pool;
	if (*c->s == '"') {
		v->kind = V_STR;
		return quoted(c, pool, cap);
	}
	if (c->e - c->s > 5 && memcmp(c->s, "atob(", 5) == 0) {
		c->s += 5;
		v->kind = V_STR;
		return b64(c, pool, cap);
	}
	if (*c->s == '{' || *c->s == '[') {
		v->kind = V_SKIP;
		return skip_nested(c);
	}
	if (c->e - c->s >= 4 && memcmp(c->s, "true", 4) == 0) {
		c->s += 4;
		v->kind = V_BOOL;
		v->num = 1;
		return true;
	}
	if (c->e - c->s >= 5 && memcmp(c->s, "false", 5) == 0) {
		c->s += 5;
		v->kind = V_BOOL;
		v->num = 0;
		return true;
	}
	if (c->e - c->s >= 4 && memcmp(c->s, "null", 4) == 0) {
		c->s += 4;
		v->kind = V_NULL;
		return true;
	}
	{
		char num[32];
		size_t k = 0;

		while (c->s < c->e && k < sizeof(num) - 1 &&
		       strchr("+-.0123456789eE", *c->s) && *c->s) {
			num[k++] = *c->s++;
		}
		num[k] = 0;
		if (k == 0) {
			return false;
		}
		v->kind = V_NUM;
		v->num = strtod(num, NULL);
		return true;
	}
}

static void copy(char *d, size_t cap, const struct val *v)
{
	if (v->kind == V_STR) {
		size_t n = strlen(v->str);

		if (n >= cap) {             /* cut on a UTF-8 character boundary */
			n = cap - 1;
			while (n && ((uint8_t)v->str[n] & 0xC0) == 0x80) {
				n--;
			}
		}
		memcpy(d, v->str, n);
		d[n] = 0;
	} else if (v->kind == V_NUM) {
		snprintf(d, cap, "%.0f", v->num);
	} else {
		d[0] = 0;
	}
}

/* GB({...}) into m */
static bool gb_object(struct cur *c, struct w1_gb_msg *m)
{
	static char pool[2048];
	char key[24];

	memset(m, 0, sizeof(*m));
	if (!eat(c, '{')) {
		return false;
	}
	if (eat(c, '}')) {
		return false;
	}
	do {
		struct val v;
		size_t k = 0;

		ws(c);
		if (c->s < c->e && *c->s == '"') {
			if (!quoted(c, key, sizeof(key))) {
				return false;
			}
		} else {                                  /* {t:"notify"}: bare keys */
			while (c->s < c->e && k < sizeof(key) - 1 &&
			       (*c->s == '_' || (*c->s >= 'a' && *c->s <= 'z') ||
				(*c->s >= 'A' && *c->s <= 'Z') || (*c->s >= '0' && *c->s <= '9'))) {
				key[k++] = *c->s++;
			}
			key[k] = 0;
		}
		if (!eat(c, ':') || !value(c, &v, pool, sizeof(pool))) {
			return false;
		}
#define S(name, f) else if (strcmp(key, name) == 0) copy(m->f, sizeof(m->f), &v)
#define N(name, f) else if (strcmp(key, name) == 0 && v.kind == V_NUM) m->f = (int32_t)v.num
		if (strcmp(key, "t") == 0) {
			copy(m->t, sizeof(m->t), &v);
		} else if (strcmp(key, "id") == 0 && v.kind == V_NUM) {
			m->id = (uint32_t)(int64_t)v.num;
		} else if (strcmp(key, "id") == 0) {
			copy(m->hid, sizeof(m->hid), &v);   /* a web request's id: the watch's own string */
		} else if (strcmp(key, "n") == 0 && v.kind == V_BOOL) {
			m->on = v.num != 0;
		} else if (strcmp(key, "reply") == 0) {
			m->reply = v.kind == V_BOOL ? v.num != 0 : v.kind != V_NULL;
		}
		S("src", src); S("title", title); S("body", body); S("sender", sender);
		S("cmd", cmd); S("name", name); S("number", number);
		S("artist", artist); S("track", track); S("state", state);
		S("txt", txt); S("loc", loc); S("resp", resp); S("err", err);
		N("temp", temp_k); N("hum", hum); N("code", code); N("dur", dur);
		N("position", position);
#undef S
#undef N
	} while (eat(c, ','));
	if (!eat(c, '}')) {
		return false;
	}
	if (strcmp(m->t, "notify") == 0) {
		m->kind = W1_GB_NOTIFY;
	} else if (strcmp(m->t, "notify-") == 0) {
		m->kind = W1_GB_NOTIFY_DEL;
	} else if (strcmp(m->t, "call") == 0) {
		m->kind = W1_GB_CALL;
	} else if (strcmp(m->t, "musicinfo") == 0) {
		m->kind = W1_GB_MUSICINFO;
	} else if (strcmp(m->t, "musicstate") == 0) {
		m->kind = W1_GB_MUSICSTATE;
	} else if (strcmp(m->t, "weather") == 0) {
		m->kind = W1_GB_WEATHER;
	} else if (strcmp(m->t, "find") == 0) {
		m->kind = W1_GB_FIND;
	} else if (strcmp(m->t, "http") == 0) {
		m->kind = W1_GB_HTTP;
	} else {
		m->kind = W1_GB_OTHER;
	}
	return m->t[0] != 0;
}

/* the number after "name(" in the line, if it is there */
static bool call_arg(const char *s, const char *e, const char *name, double *out)
{
	size_t k = strlen(name);

	for (const char *p = s; p + k <= e; p++) {
		if (memcmp(p, name, k) == 0) {
			char num[32];
			size_t n = 0;

			p += k;
			while (p < e && n < sizeof(num) - 1 && strchr("+-.0123456789", *p) && *p) {
				num[n++] = *p++;
			}
			num[n] = 0;
			if (n == 0) {
				return false;
			}
			*out = strtod(num, NULL);
			return true;
		}
	}
	return false;
}

static bool line(struct w1_gb *g, const char *s, size_t n, w1_gb_cb cb, void *ctx)
{
	struct cur c = {s, s + n};
	double t, tz = 0;

	if (c.s < c.e && *c.s == 0x10) {         /* Espruino's "don't echo" prefix */
		c.s++;
	}
	ws(&c);
	if (c.s == c.e) {
		return true;
	}
	if (call_arg(c.s, c.e, "setTime(", &t)) {
		memset(&g->msg, 0, sizeof(g->msg));
		g->msg.kind = W1_GB_TIME;
		g->msg.unix_s = (int64_t)t;
		if (call_arg(c.s, c.e, "E.setTimeZone(", &tz)) {
			g->msg.tz_min = (int16_t)(tz * 60 + (tz < 0 ? -0.5 : 0.5));
		}
		cb(ctx, &g->msg);
		return true;
	}
	if (c.e - c.s > 3 && memcmp(c.s, "GB(", 3) == 0) {
		c.s += 3;
		if (gb_object(&c, &g->msg) && eat(&c, ')')) {
			cb(ctx, &g->msg);
			return true;
		}
		return false;
	}
	return false;            /* other JavaScript: not for this watch */
}

void w1_gb_init(struct w1_gb *g)
{
	memset(g, 0, sizeof(*g));
}

int w1_gb_input(struct w1_gb *g, const uint8_t *b, size_t n, w1_gb_cb cb, void *ctx)
{
	int bad = 0;

	for (size_t i = 0; i < n; i++) {
		if (b[i] != '\n') {
			if (g->n < sizeof(g->line)) {
				g->line[g->n++] = (char)b[i];
			} else {
				g->over = true;
			}
			continue;
		}
		if (g->over || !line(g, g->line, g->n, cb, ctx)) {
			bad++;
		}
		g->n = 0;
		g->over = false;
	}
	return bad;
}

/* ------------------------------------------------------ to the FPGA */

static size_t put_str(uint8_t *p, size_t n, size_t cap, const char *s)
{
	size_t k = strlen(s);

	if (n + k + 1 > cap) {
		k = cap > n + 1 ? cap - n - 1 : 0;
		while (k && ((uint8_t)s[k] & 0xC0) == 0x80) {
			k--;
		}
	}
	memcpy(p + n, s, k);
	p[n + k] = 0;
	return n + k + 1;
}

static uint8_t music_msg(const struct w1_gb_music *mu, uint8_t *p, uint16_t *len)
{
	size_t n = 3;

	p[0] = mu->state;
	w1_put16(p + 1, mu->position_s);
	n = put_str(p, n, 256, mu->artist);
	n = put_str(p, n, 256, mu->track) - 1;          /* title: no NUL after it */
	*len = (uint16_t)n;
	return W1_MUSIC;
}

uint8_t w1_gb_to_link(const struct w1_gb_msg *m, struct w1_gb_music *music, uint8_t *p,
		      uint16_t *len)
{
	size_t n;

	switch (m->kind) {
	case W1_GB_NOTIFY:
		w1_put32(p, m->id);
		p[4] = 1;                                  /* a message */
		p[5] = m->reply ? 3 : 0;                   /* canned replies offered */
		n = put_str(p, 6, 256, m->src);
		n = put_str(p, n, 256, m->title[0] ? m->title : m->sender);
		n = put_str(p, n, 256, m->body) - 1;
		*len = (uint16_t)n;
		return W1_NOTIFICATION;
	case W1_GB_NOTIFY_DEL:
		w1_put32(p, m->id);
		*len = 4;
		return W1_NOTIFY_DELETE;
	case W1_GB_CALL:
		/* an incoming call shows as a notification of kind 2 with the
		 * fixed id W1_CALL_ID; the call's end takes it away */
		if (strcmp(m->cmd, "incoming") == 0) {
			w1_put32(p, W1_CALL_ID);
			p[4] = 2;
			p[5] = 0;
			n = put_str(p, 6, 256, "Phone");
			n = put_str(p, n, 256, m->name[0] ? m->name : m->number);
			n = put_str(p, n, 256, m->number) - 1;
			*len = (uint16_t)n;
			return W1_NOTIFICATION;
		}
		if (strcmp(m->cmd, "end") == 0 || strcmp(m->cmd, "reject") == 0 ||
		    strcmp(m->cmd, "accept") == 0 || strcmp(m->cmd, "start") == 0) {
			w1_put32(p, W1_CALL_ID);
			*len = 4;
			return W1_NOTIFY_DELETE;
		}
		return 0;
	case W1_GB_MUSICINFO:
		snprintf(music->artist, sizeof(music->artist), "%s", m->artist);
		snprintf(music->track, sizeof(music->track), "%s", m->track);
		return music_msg(music, p, len);
	case W1_GB_MUSICSTATE:
		music->state = strcmp(m->state, "play") == 0 ? 1 : strcmp(m->state, "pause") == 0 ? 2 : 0;
		music->position_s = (uint16_t)(m->position < 0 ? 0 : m->position > 65535 ? 65535
					       : m->position);
		return music_msg(music, p, len);
	case W1_GB_WEATHER: {
		int32_t c10 = m->temp_k * 10 - 2732;      /* Kelvin to tenths of °C */

		w1_put16(p, (uint16_t)(int16_t)c10);
		w1_put16(p + 2, (uint16_t)m->code);
		p[4] = (uint8_t)(m->hum < 0 ? 0 : m->hum > 100 ? 100 : m->hum);
		n = put_str(p, 5, 256, m->loc) - 1;
		*len = (uint16_t)n;
		return W1_WEATHER;
	}
	default:
		return 0;
	}
}

/* ------------------------------------------------------ to the phone */

/* s as a JSON string (UTF-8 passes through: Gadgetbridge reads the line
 * as ISO-8859-1, so only ASCII is safe; other bytes become \u escapes) */
static size_t jstr(char *o, size_t n, size_t cap, const char *s, size_t len)
{
	const uint8_t *u = (const uint8_t *)s, *e = u + len;

	n += (size_t)snprintf(o + n, cap - n, "\"");
	while (u < e && n + 8 < cap) {
		uint32_t cp = *u++;

		if (cp >= 0xC0 && u < e) {                  /* UTF-8 to a code point */
			int more = cp >= 0xE0 ? 2 : 1;

			cp &= more == 2 ? 0x0F : 0x1F;
			while (more-- && u < e) {
				cp = cp << 6 | (*u++ & 0x3F);
			}
		}
		if (cp == '"' || cp == '\\') {
			n += (size_t)snprintf(o + n, cap - n, "\\%c", (char)cp);
		} else if (cp < 0x20 || cp > 0x7E) {
			n += (size_t)snprintf(o + n, cap - n, "\\u%04x", (unsigned)(cp & 0xFFFF));
		} else {
			o[n++] = (char)cp;
		}
	}
	n += (size_t)snprintf(o + n, cap - n, "\"");
	return n;
}

size_t w1_gb_from_link(uint8_t type, const uint8_t *p, uint16_t len, char *out, size_t cap)
{
	static const char *const music[] = {"", "playpause", "next", "previous", "volumeup",
					    "volumedown"};
	static const char *const canned[] = {"OK", "On my way", "Can't talk now"};
	size_t n = 0;

	switch (type) {
	case W1_NOTIFY_ACTION: {
		uint32_t id;

		if (len < 6) {
			return 0;
		}
		id = w1_get32(p);
		if (p[4] == 2 || p[4] == 3) {               /* accept / reject a call */
			n = (size_t)snprintf(out, cap, "{\"t\":\"call\",\"n\":\"%s\"}\n",
					     p[4] == 2 ? "ACCEPT" : "REJECT");
		} else if (p[4] == 4 && p[5] < 3) {
			n = (size_t)snprintf(out, cap, "{\"t\":\"notify\",\"id\":%lu,\"n\":\"REPLY\","
					     "\"msg\":", (unsigned long)id);
			n = jstr(out, n, cap, canned[p[5]], strlen(canned[p[5]]));
			n += (size_t)snprintf(out + n, cap - n, "}\n");
		} else if (p[4] == 1) {
			n = (size_t)snprintf(out, cap, "{\"t\":\"notify\",\"id\":%lu,\"n\":\"DISMISS\"}\n",
					     (unsigned long)id);
		}
		break;
	}
	case W1_MUSIC:
		if (len >= 1 && p[0] >= 1 && p[0] <= 5) {
			n = (size_t)snprintf(out, cap, "{\"t\":\"music\",\"n\":\"%s\"}\n", music[p[0]]);
		}
		break;
	case W1_FIND_PHONE:
		if (len >= 1) {
			n = (size_t)snprintf(out, cap, "{\"t\":\"findPhone\",\"n\":%s}\n",
					     p[0] ? "true" : "false");
		}
		break;
	case W1_LOG:
		n = (size_t)snprintf(out, cap, "{\"t\":\"info\",\"msg\":");
		n = jstr(out, n, cap, (const char *)p, len);
		n += (size_t)snprintf(out + n, cap - n, "}\n");
		break;
	default:
		break;
	}
	return n < cap ? n : 0;
}

size_t w1_gb_status(int bat_pct, bool charging, char *out, size_t cap)
{
	int n = snprintf(out, cap, "{\"t\":\"status\",\"bat\":%d,\"chg\":%d}\n", bat_pct,
			 charging ? 1 : 0);

	return n > 0 && (size_t)n < cap ? (size_t)n : 0;
}
