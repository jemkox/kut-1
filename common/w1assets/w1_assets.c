/*
 * w1_assets.c — the assets index (w1_assets.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_assets.h"

#include <string.h>

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int w1_assets_parse(const uint8_t page[4096], struct w1_asset *out, int max,
		    uint32_t (*crc32)(uint32_t crc, const void *b, uint32_t n))
{
	uint32_t len, n;

	/* the §9.4 header: magic "W1IM", version 1, type 3, image_id (byte 36)
	 * "AIDX", its own crc */
	if (get32(page) != 0x4D493157u || (page[4] | page[5] << 8) != 1 ||
	    (page[6] | page[7] << 8) != 3 || get32(page + 36) != W1_ASSETS_ID ||
	    crc32(0, page, 60) != get32(page + 60)) {
		return -1;
	}
	len = get32(page + 8);
	if (len % 64 != 0 || len / 64 > W1_ASSETS_MAX) {
		return -1;
	}
	if (crc32(0, page + 64, len) != get32(page + 12)) {
		return -2;
	}
	n = len / 64;
	if ((int)n > max) {
		n = (uint32_t)max;
	}
	for (uint32_t i = 0; i < n; i++) {
		const uint8_t *e = page + 64 + 64 * i;
		struct w1_asset *a = &out[i];

		a->id = get32(e);
		a->kind = e[4];
		a->flags = e[5];
		a->image_id = get32(e + 8);
		a->offset = get32(e + 12);
		a->length = get32(e + 16);
		a->crc32 = get32(e + 20);
		memcpy(a->name, e + 24, 40);
		a->name[40] = '\0';
	}
	return (int)n;
}

const struct w1_asset *w1_assets_find(const struct w1_asset *a, int n, uint32_t id)
{
	for (int i = 0; i < n; i++) {
		if (a[i].id == id && id != 0) {
			return &a[i];
		}
	}
	return NULL;
}
