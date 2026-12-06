/*
 * w1save.c — copy-on-write records in the `save` partition (w1save.h has
 * the format).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1save.h"

#include <errno.h>
#include <string.h>

#define MAGIC_HDR  0x56533157u   /* "W1SV" */
#define MAGIC_OK   0x4B4F3157u   /* "W1OK" */
#define TOMBSTONE  0xFFFFFFFFu   /* len of a delete record */

static uint32_t crc32(uint32_t crc, const uint8_t *p, uint32_t n)
{
	static const uint32_t t[16] = {
		0x00000000, 0x1DB71064, 0x3B6E20C8, 0x26D930AC, 0x76DC4190, 0x6B6B51F4,
		0x4DB26158, 0x5005713C, 0xEDB88320, 0xF00F9344, 0xD6D6A3E8, 0xCB61B38C,
		0x9B64C2B0, 0x86D3D2D4, 0xA00AE278, 0xBDBDF21C,
	};

	crc = ~crc;
	while (n--) {
		crc ^= *p++;
		crc = crc >> 4 ^ t[crc & 15];
		crc = crc >> 4 ^ t[crc & 15];
	}
	return ~crc;
}

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint32_t data_pages(uint32_t len)
{
	return len == TOMBSTONE ? 0 : (len + W1SAVE_PAGE - 1) / W1SAVE_PAGE;
}

static uint32_t row(const struct w1save *s, uint32_t i, uint32_t page)
{
	return (s->first_block + i) * W1SAVE_PAGES + page;
}

static bool all_ff(const uint8_t *p, uint32_t n)
{
	while (n--) {
		if (*p++ != 0xFF) {
			return false;
		}
	}
	return true;
}

/* erase block i (or retire it): FREE or BAD afterwards */
static void erase(struct w1save *s, uint32_t i)
{
	if (s->nand->erase(s->nand->ctx, s->first_block + i) == 0) {
		s->blk[i].state = W1SAVE_FREE;
	} else {
		s->nand->mark_bad(s->nand->ctx, s->first_block + i);
		s->blk[i].state = W1SAVE_BAD;
	}
}

/* keep the newest two records of key (and none if the newest is a delete) */
static void tidy(struct w1save *s, uint32_t key)
{
	uint32_t a = UINT32_MAX, b = UINT32_MAX;   /* the newest, the one before */
	bool del;

	for (uint32_t i = 0; i < s->n_blocks; i++) {
		if (s->blk[i].state != W1SAVE_USED || s->blk[i].key != key) {
			continue;
		}
		if (a == UINT32_MAX || s->blk[i].seq > s->blk[a].seq) {
			b = a;
			a = i;
		} else if (b == UINT32_MAX || s->blk[i].seq > s->blk[b].seq) {
			b = i;
		}
	}
	if (a == UINT32_MAX) {
		return;
	}
	del = s->blk[a].len == TOMBSTONE;
	/* older copies first, the delete record last: a cut in between
	 * leaves the delete record still in force */
	for (uint32_t i = 0; i < s->n_blocks; i++) {
		if (s->blk[i].state == W1SAVE_USED && s->blk[i].key == key && i != a &&
		    (del || i != b)) {
			erase(s, i);
		}
	}
	if (del) {
		erase(s, a);
	}
}

int w1save_mount(struct w1save *s, const struct w1save_nand *nand, uint32_t first_block,
		 uint32_t n_blocks)
{
	uint32_t newest = 0;

	if (n_blocks > W1SAVE_MAX_BLOCKS) {
		return -EINVAL;
	}
	memset(s, 0, sizeof(*s));
	s->nand = nand;
	s->first_block = first_block;
	s->n_blocks = n_blocks;

	for (uint32_t i = 0; i < n_blocks; i++) {
		struct w1save_blk *b = &s->blk[i];
		const uint8_t *h = s->page;
		uint32_t seq;
		int ecc;

		if (nand->bad(nand->ctx, first_block + i)) {
			b->state = W1SAVE_BAD;
			continue;
		}
		ecc = nand->read(nand->ctx, row(s, i, 0), s->page);
		if (ecc >= 0 && ecc != W1SAVE_ECC_BAD && all_ff(s->page, W1SAVE_PAGE)) {
			b->state = W1SAVE_FREE;
			continue;
		}
		b->state = W1SAVE_DIRTY;
		if (ecc < 0 || ecc == W1SAVE_ECC_BAD || get32(h) != MAGIC_HDR || get32(h + 4) != 1 ||
		    crc32(0, h, 24) != get32(h + 24)) {
			continue;
		}
		b->key = get32(h + 8);
		b->seq = seq = get32(h + 12);
		b->len = get32(h + 16);
		if (seq > s->seq) {
			s->seq = seq;           /* even uncommitted: seq never goes back */
		}
		if (b->len != TOMBSTONE && b->len > W1SAVE_MAX_LEN) {
			continue;
		}
		ecc = nand->read(nand->ctx, row(s, i, 1 + data_pages(b->len)), s->page);
		if (ecc >= 0 && ecc != W1SAVE_ECC_BAD && get32(h) == MAGIC_OK &&
		    get32(h + 4) == seq && crc32(0, h, 8) == get32(h + 8)) {
			b->state = W1SAVE_USED;
			if (seq >= newest) {
				newest = seq;
				s->next = (i + 1) % n_blocks;
			}
		}
	}
	for (uint32_t i = 0; i < n_blocks; i++) {
		if (s->blk[i].state == W1SAVE_USED) {
			tidy(s, s->blk[i].key);
		}
	}
	return 0;
}

/* is block i a key's copy before the newest? */
static bool older_copy(const struct w1save *s, uint32_t i)
{
	if (s->blk[i].state != W1SAVE_USED) {
		return false;
	}
	for (uint32_t j = 0; j < s->n_blocks; j++) {
		if (s->blk[j].state == W1SAVE_USED && s->blk[j].key == s->blk[i].key &&
		    s->blk[j].seq > s->blk[i].seq) {
			return true;
		}
	}
	return false;
}

/* a free block, erasing a dirty one if need be, and as a last resort the
 * oldest kept copy-before of some key (every key's newest copy stays);
 * UINT32_MAX if none */
static uint32_t take(struct w1save *s)
{
	uint32_t old = UINT32_MAX;

	for (uint32_t i = 0; i < s->n_blocks; i++) {
		if (older_copy(s, i) && (old == UINT32_MAX || s->blk[i].seq < s->blk[old].seq)) {
			old = i;
		}
	}
	for (int pass = 0; pass < 3; pass++) {
		if (pass == 2 && old != UINT32_MAX) {
			erase(s, old);
		}
		for (uint32_t k = 0; k < s->n_blocks; k++) {
			uint32_t i = (s->next + k) % s->n_blocks;

			if (pass == 1 && s->blk[i].state == W1SAVE_DIRTY) {
				erase(s, i);
			}
			if (s->blk[i].state == W1SAVE_FREE) {
				s->next = (i + 1) % s->n_blocks;
				return i;
			}
		}
	}
	return UINT32_MAX;
}

/* header, data, commit into block i; 0 or -EIO (the block is then bad) */
static int program(struct w1save *s, uint32_t i, uint32_t key, uint32_t seq,
		   const uint8_t *data, uint32_t len)
{
	const struct w1save_nand *n = s->nand;
	uint32_t np = data_pages(len), dcrc = len == TOMBSTONE ? 0 : crc32(0, data, len);
	uint8_t *p = s->page;

	memset(p, 0xFF, W1SAVE_PAGE);
	put32(p, MAGIC_HDR);
	put32(p + 4, 1);
	put32(p + 8, key);
	put32(p + 12, seq);
	put32(p + 16, len);
	put32(p + 20, dcrc);
	put32(p + 24, crc32(0, p, 24));
	if (n->program(n->ctx, row(s, i, 0), p) != 0) {
		return -EIO;
	}
	for (uint32_t k = 0; k < np; k++) {
		uint32_t m = len - k * W1SAVE_PAGE < W1SAVE_PAGE ? len - k * W1SAVE_PAGE : W1SAVE_PAGE;

		memset(p, 0xFF, W1SAVE_PAGE);
		memcpy(p, data + k * W1SAVE_PAGE, m);
		if (n->program(n->ctx, row(s, i, 1 + k), p) != 0) {
			return -EIO;
		}
	}
	memset(p, 0xFF, W1SAVE_PAGE);
	put32(p, MAGIC_OK);
	put32(p + 4, seq);
	put32(p + 8, crc32(0, p, 8));
	return n->program(n->ctx, row(s, i, 1 + np), p) == 0 ? 0 : -EIO;
}

static int put(struct w1save *s, uint32_t key, const uint8_t *data, uint32_t len)
{
	for (int tries = 0; tries < 4; tries++) {
		uint32_t i = take(s);

		if (i == UINT32_MAX) {
			return -ENOSPC;
		}
		s->seq++;
		s->blk[i].state = W1SAVE_DIRTY;         /* until the commit page is in */
		if (program(s, i, key, s->seq, data, len) == 0) {
			s->blk[i] = (struct w1save_blk){key, s->seq, len, W1SAVE_USED};
			tidy(s, key);
			return 0;
		}
		s->nand->mark_bad(s->nand->ctx, s->first_block + i);
		s->blk[i].state = W1SAVE_BAD;
	}
	return -EIO;
}

static bool exists(const struct w1save *s, uint32_t key)
{
	for (uint32_t i = 0; i < s->n_blocks; i++) {
		if (s->blk[i].state == W1SAVE_USED && s->blk[i].key == key) {
			return true;
		}
	}
	return false;
}

int w1save_write(struct w1save *s, uint32_t key, const void *data, uint32_t len)
{
	if (len > W1SAVE_MAX_LEN) {
		return -E2BIG;
	}
	/* a new key leaves one block spare, so a full store can still
	 * rewrite and delete */
	if (!exists(s, key) && w1save_free(s) < 2) {
		uint32_t spare = w1save_free(s);

		for (uint32_t i = 0; i < s->n_blocks && spare < 2; i++) {
			spare += older_copy(s, i);
		}
		if (spare < 2) {
			return -ENOSPC;
		}
	}
	return put(s, key, data, len);
}

int w1save_delete(struct w1save *s, uint32_t key)
{
	return exists(s, key) ? put(s, key, NULL, TOMBSTONE) : -ENOENT;
}

/* the record in block i into buf (up to max) if it reads back whole */
static int load(struct w1save *s, uint32_t i, uint8_t *buf, uint32_t max)
{
	const struct w1save_nand *n = s->nand;
	uint32_t len = s->blk[i].len, crc = 0, want;
	int ecc = n->read(n->ctx, row(s, i, 0), s->page);

	if (ecc < 0 || ecc == W1SAVE_ECC_BAD) {
		return -EIO;
	}
	want = get32(s->page + 20);
	for (uint32_t k = 0; k < data_pages(len); k++) {
		uint32_t off = k * W1SAVE_PAGE;
		uint32_t m = len - off < W1SAVE_PAGE ? len - off : W1SAVE_PAGE;

		ecc = n->read(n->ctx, row(s, i, 1 + k), s->page);
		if (ecc < 0 || ecc == W1SAVE_ECC_BAD) {
			return -EIO;
		}
		crc = crc32(crc, s->page, m);
		if (off < max) {
			memcpy(buf + off, s->page, max - off < m ? max - off : m);
		}
	}
	return crc == want ? (int)len : -EIO;
}

int w1save_read(struct w1save *s, uint32_t key, void *buf, uint32_t max)
{
	uint32_t a = UINT32_MAX, b = UINT32_MAX;
	int r;

	for (uint32_t i = 0; i < s->n_blocks; i++) {
		if (s->blk[i].state != W1SAVE_USED || s->blk[i].key != key) {
			continue;
		}
		if (a == UINT32_MAX || s->blk[i].seq > s->blk[a].seq) {
			b = a;
			a = i;
		} else if (b == UINT32_MAX || s->blk[i].seq > s->blk[b].seq) {
			b = i;
		}
	}
	if (a == UINT32_MAX || s->blk[a].len == TOMBSTONE) {
		return -ENOENT;
	}
	r = load(s, a, buf, max);
	if (r < 0 && b != UINT32_MAX && s->blk[b].len != TOMBSTONE) {
		r = load(s, b, buf, max);       /* the copy before it */
	}
	return r;
}

uint32_t w1save_free(const struct w1save *s)
{
	uint32_t n = 0;

	for (uint32_t i = 0; i < s->n_blocks; i++) {
		n += s->blk[i].state == W1SAVE_FREE || s->blk[i].state == W1SAVE_DIRTY;
	}
	return n;
}
