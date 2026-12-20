/*
 * w1_imgw.c — write an image into a NAND partition (include/w1_imgw.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include "w1_imgw.h"

#define PAGES_PER_BLOCK (W1_NAND_BLOCK / W1_NAND_PAGE)

static int fail(struct w1_imgw *w, const char *why)
{
	if (!w->err) {
		w->err = why;
	}
	return -1;
}

static bool bad(struct w1_imgw *w, uint32_t b)
{
	return w->hal->nand_block_bad(w->hal->ctx, b);
}

/* the next good block, erased; a block that will not erase is marked bad */
static int open_block(struct w1_imgw *w)
{
	for (; w->next < w->first + w->nblocks; w->next++) {
		uint32_t b = w->next;

		if (bad(w, b)) {
			continue;
		}
		if (w->hal->nand_erase_block(w->hal->ctx, b) != 0) {
			w->hal->nand_mark_bad(w->hal->ctx, b);
			continue;
		}
		w->blk = b;
		w->pg = 0;
		w->next = b + 1;
		return 0;
	}
	return fail(w, "partition full (bad blocks)");
}

static int flush_page(struct w1_imgw *w)
{
	if (w->blk < 0 && open_block(w) != 0) {
		return -1;
	}
	memset(w->page + w->fill, 0xFF, W1_NAND_PAGE - w->fill);
	if (w->hal->nand_program_page(w->hal->ctx,
				      (uint32_t)w->blk * PAGES_PER_BLOCK + w->pg, w->page) != 0) {
		w->hal->nand_mark_bad(w->hal->ctx, (uint32_t)w->blk);
		return fail(w, "program failed: block marked bad, write the image again");
	}
	w->fill = 0;
	if (++w->pg == PAGES_PER_BLOCK) {
		w->blk = -1;
	}
	return 0;
}

int w1_imgw_begin(struct w1_imgw *w, const struct w1_esp_hal *hal, uint32_t part,
		  uint32_t part_size, uint32_t size, uint32_t crc)
{
	uint32_t good = 0;

	memset(w, 0, sizeof(*w));
	w->hal = hal;
	w->blk = -1;
	if (!hal->nand_program_page || !hal->nand_erase_block || !hal->nand_mark_bad) {
		return fail(w, "this board cannot write the NAND");
	}
	if (part % W1_NAND_BLOCK || part_size % W1_NAND_BLOCK || part_size == 0) {
		return fail(w, "partition not block aligned");
	}
	w->first = w->next = part / W1_NAND_BLOCK;
	w->nblocks = part_size / W1_NAND_BLOCK;
	for (uint32_t b = 0; b < w->nblocks; b++) {
		good += !bad(w, w->first + b);
	}
	if (size == 0 || (uint64_t)size > (uint64_t)good * W1_NAND_BLOCK) {
		return fail(w, "image does not fit the partition's good blocks");
	}
	w->size = size;
	w->crc = crc;
	return 0;
}

int w1_imgw_write(struct w1_imgw *w, const uint8_t *b, uint32_t n)
{
	if (w->err) {
		return -1;
	}
	if ((uint64_t)w->got + n > w->size) {
		return fail(w, "more data than the image size");
	}
	w->run = w1_crc32(w->run, b, n);
	w->got += n;
	while (n) {
		uint32_t k = W1_NAND_PAGE - w->fill;

		if (k > n) {
			k = n;
		}
		memcpy(w->page + w->fill, b, k);
		w->fill += k;
		b += k;
		n -= k;
		if (w->fill == W1_NAND_PAGE && flush_page(w) != 0) {
			return -1;
		}
	}
	return 0;
}

int w1_imgw_end(struct w1_imgw *w)
{
	uint32_t left, crc = 0, page = 0;
	int64_t b = -1;

	if (w->err) {
		return -1;
	}
	if (w->got != w->size) {
		return fail(w, "image shorter than its size");
	}
	if (w->run != w->crc) {
		return fail(w, "CRC of the received data does not match");
	}
	if (w->fill && flush_page(w) != 0) {
		return -1;
	}
	/* read back the way the readers do: the n-th good block */
	left = w->size;
	for (uint32_t phys = w->first; left; page++) {
		uint32_t k = left < W1_NAND_PAGE ? left : W1_NAND_PAGE;

		if (page % PAGES_PER_BLOCK == 0) {
			while (phys < w->first + w->nblocks && bad(w, phys)) {
				phys++;
			}
			if (phys == w->first + w->nblocks) {
				return fail(w, "read-back ran out of blocks");
			}
			b = phys++;
		}
		if (w->hal->nand_read_page(w->hal->ctx,
					   (uint32_t)b * PAGES_PER_BLOCK + page % PAGES_PER_BLOCK,
					   w->page) != 0) {
			return fail(w, "read-back failed");
		}
		crc = w1_crc32(crc, w->page, k);
		left -= k;
	}
	if (crc != w->crc) {
		return fail(w, "read-back CRC does not match");
	}
	return 0;
}
