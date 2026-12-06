/*
 * w1save.h — the `save` partition (SYSTEM_CONTRACT.md §9.2: 32 MB at
 * 0x0200_0000, written by the FPGA only): settings and game saves as
 * records under a 32-bit key, copy-on-write so that a power cut loses at
 * most the save in progress, never an older one (§11).
 *
 * Format v1 (this file defines it; contract D-8 left it to the SDK):
 *  - one record per 256 KB block: page 0 the header, pages 1..n the data,
 *    page n+1 the commit page. NAND pages are programmed in order, so the
 *    commit page is the last thing written; a record without it does not
 *    exist.
 *  - header page, little-endian: magic "W1SV", version 1, key, seq (one
 *    counter for the whole partition, higher is newer), len, crc32 of the
 *    data, crc32 of the header. Commit page: magic "W1OK", seq, crc32.
 *  - a block whose page 0 is all FFh is free; one with the factory bad
 *    mark (spare byte 0 of page 0 not FFh) is never used; a block whose
 *    erase or program fails gets that mark too.
 *  - the newest committed record of a key is the current one; the copy
 *    before it is kept until a newer one commits, older ones are erased.
 *  - mount reads page 0 of every block (128 reads), and the commit page of
 *    each record found.
 *
 * Plain C over struct w1save_nand, so the same code runs in Zephyr
 * (zephyr/drivers/flash/w1_spinand.c) and in the PC tests with power cuts
 * (tests/save). One caller at a time.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1SAVE_H
#define W1SAVE_H

#include <stdbool.h>
#include <stdint.h>

#define W1SAVE_PAGE        4096u
#define W1SAVE_PAGES       64u           /* per block */
#define W1SAVE_MAX_LEN     ((W1SAVE_PAGES - 2) * W1SAVE_PAGE)   /* 253 952 */
#define W1SAVE_MAX_BLOCKS  128u          /* 32 MB */

/* ECC result of a page read */
enum { W1SAVE_ECC_OK = 0, W1SAVE_ECC_FIXED = 1, W1SAVE_ECC_BAD = 2 };

struct w1save_nand {
	void *ctx;
	/* the page's 4096 data bytes; returns W1SAVE_ECC_* or <0 on error */
	int (*read)(void *ctx, uint32_t row, uint8_t *data);
	/* spare byte 0 of page 0: the factory bad mark */
	bool (*bad)(void *ctx, uint32_t block);
	/* 0, or <0 if the NAND reports a failure */
	int (*program)(void *ctx, uint32_t row, const uint8_t *data);
	int (*erase)(void *ctx, uint32_t block);
	/* put the bad mark on a block that failed */
	void (*mark_bad)(void *ctx, uint32_t block);
};

struct w1save_blk {
	uint32_t key, seq, len;
	uint8_t state;                /* W1SAVE_FREE, _USED, _BAD, _DIRTY */
};
enum { W1SAVE_FREE, W1SAVE_USED, W1SAVE_BAD, W1SAVE_DIRTY };

struct w1save {
	const struct w1save_nand *nand;
	uint32_t first_block, n_blocks;
	struct w1save_blk blk[W1SAVE_MAX_BLOCKS];
	uint32_t seq;                 /* the last one used */
	uint32_t next;                /* where to look for a free block */
	uint8_t page[W1SAVE_PAGE];
};

/* first_block: the partition's first block (0x0200_0000 / 256 KB = 128) */
int w1save_mount(struct w1save *s, const struct w1save_nand *nand, uint32_t first_block,
		 uint32_t n_blocks);
/* 0, -E2BIG, -ENOSPC (a new key needs two free blocks, a rewrite one), -EIO */
int w1save_write(struct w1save *s, uint32_t key, const void *data, uint32_t len);
/* the record's length (copied up to max), or -ENOENT, -EIO (both copies bad) */
int w1save_read(struct w1save *s, uint32_t key, void *buf, uint32_t max);
int w1save_delete(struct w1save *s, uint32_t key);
/* blocks free for new records (erased or erasable) */
uint32_t w1save_free(const struct w1save *s);

#endif
