/*
 * test_imgw.c — PC tests for the NAND image writer (esp32/w1esp/w1_imgw.c):
 * `make esp_host_test`. A fake NAND of 24 blocks with bad marks and erase or
 * program failures on chosen blocks; images are read back the way the boot
 * code reads them (the n-th good block).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_imgw.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define BLOCKS 24
#define PPB (W1_NAND_BLOCK / W1_NAND_PAGE)

static struct {
	uint8_t nand[BLOCKS * W1_NAND_BLOCK];
	uint8_t bad[BLOCKS], erase_fails[BLOCKS], program_fails[BLOCKS];
	int erases, programs, double_programs;
	uint8_t written[BLOCKS * PPB];
} N;

static int n_read(void *c, uint32_t page, uint8_t *buf)
{
	(void)c;
	if (page >= BLOCKS * PPB) {
		return -1;
	}
	memcpy(buf, N.nand + (size_t)page * W1_NAND_PAGE, W1_NAND_PAGE);
	return 0;
}
static bool n_bad(void *c, uint32_t b) { (void)c; return b >= BLOCKS || N.bad[b]; }
static int n_program(void *c, uint32_t page, const uint8_t *buf)
{
	uint8_t *d = N.nand + (size_t)page * W1_NAND_PAGE;

	(void)c;
	CHECK(page < BLOCKS * PPB);
	if (N.program_fails[page / PPB]) {
		return -5;
	}
	N.double_programs += N.written[page];
	N.written[page] = 1;
	for (uint32_t i = 0; i < W1_NAND_PAGE; i++) {
		d[i] &= buf[i];
	}
	N.programs++;
	return 0;
}
static int n_erase(void *c, uint32_t b)
{
	(void)c;
	CHECK(b < BLOCKS);
	CHECK(!N.bad[b]);
	if (N.erase_fails[b]) {
		return -5;
	}
	memset(N.nand + (size_t)b * W1_NAND_BLOCK, 0xFF, W1_NAND_BLOCK);
	memset(N.written + b * PPB, 0, PPB);
	N.erases++;
	return 0;
}
static void n_mark(void *c, uint32_t b) { (void)c; N.bad[b] = 1; }

static const struct w1_esp_hal hal = {
	.nand_read_page = n_read, .nand_block_bad = n_bad, .nand_program_page = n_program,
	.nand_erase_block = n_erase, .nand_mark_bad = n_mark,
};

static void reset(void)
{
	memset(&N, 0, sizeof(N));
	memset(N.nand, 0x5A, sizeof(N.nand));   /* old contents: the writer must erase */
}

static uint8_t *image(uint32_t n, uint32_t seed)
{
	uint8_t *p = malloc(n);

	for (uint32_t i = 0; i < n; i++) {
		seed = seed * 1103515245u + 12345u;
		p[i] = (uint8_t)(seed >> 16);
	}
	return p;
}

/* the reader's view: byte i of the partition's image (n-th good block) */
static int reader_cmp(uint32_t first, uint32_t nblocks, const uint8_t *img, uint32_t n)
{
	uint32_t blk = first, done = 0;

	while (done < n) {
		while (blk < first + nblocks && N.bad[blk]) {
			blk++;
		}
		if (blk == first + nblocks) {
			return -1;
		}
		uint32_t k = n - done < W1_NAND_BLOCK ? n - done : W1_NAND_BLOCK;

		if (memcmp(N.nand + (size_t)blk * W1_NAND_BLOCK, img + done, k) != 0) {
			return -1;
		}
		done += k;
		blk++;
	}
	return 0;
}

/* send in uneven pieces, like the host's base64 lines */
static int send(struct w1_imgw *w, const uint8_t *img, uint32_t n, uint32_t piece)
{
	for (uint32_t i = 0; i < n; i += piece) {
		if (w1_imgw_write(w, img + i, n - i < piece ? n - i : piece) != 0) {
			return -1;
		}
	}
	return 0;
}

int main(void)
{
	struct w1_imgw *w = malloc(sizeof(*w));
	const uint32_t part = 4 * W1_NAND_BLOCK, psize = 8 * W1_NAND_BLOCK;
	uint32_t n;
	uint8_t *img;

	/* 1: plain write, size not a page multiple, odd piece size */
	reset();
	n = 2 * W1_NAND_BLOCK + 3 * W1_NAND_PAGE + 123;
	img = image(n, 1);
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n)) == 0);
	CHECK(send(w, img, n, 512) == 0);
	CHECK(w1_imgw_end(w) == 0);
	CHECK(w->err == NULL);
	CHECK(reader_cmp(4, 8, img, n) == 0);
	CHECK(N.erases == 3);                   /* only the blocks it used */
	CHECK(N.double_programs == 0);
	CHECK(N.nand[3 * W1_NAND_BLOCK] == 0x5A);   /* the block before: untouched */
	free(img);

	/* 2: a factory bad block inside the partition is skipped */
	reset();
	N.bad[5] = 1;
	n = 3 * W1_NAND_BLOCK;
	img = image(n, 2);
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n)) == 0);
	CHECK(send(w, img, n, 777) == 0);
	CHECK(w1_imgw_end(w) == 0);
	CHECK(reader_cmp(4, 8, img, n) == 0);
	CHECK(N.nand[5 * W1_NAND_BLOCK] == 0x5A);
	free(img);

	/* 3: a block that will not erase is marked bad and skipped */
	reset();
	N.erase_fails[4] = 1;
	n = W1_NAND_BLOCK + 10;
	img = image(n, 3);
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n)) == 0);
	CHECK(send(w, img, n, 4096) == 0);
	CHECK(w1_imgw_end(w) == 0);
	CHECK(N.bad[4] == 1);
	CHECK(reader_cmp(4, 8, img, n) == 0);
	free(img);

	/* 4: a program failure marks the block and fails; the second try works */
	reset();
	N.program_fails[5] = 1;
	n = 2 * W1_NAND_BLOCK;
	img = image(n, 4);
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n)) == 0);
	CHECK(send(w, img, n, 1000) != 0);
	CHECK(w->err != NULL);
	CHECK(N.bad[5] == 1);
	CHECK(w1_imgw_write(w, img, 1) != 0);   /* stays failed */
	N.program_fails[5] = 0;
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n)) == 0);
	CHECK(send(w, img, n, 1000) == 0);
	CHECK(w1_imgw_end(w) == 0);
	CHECK(reader_cmp(4, 8, img, n) == 0);
	free(img);

	/* 5: wrong CRC, short image, too much data, too big, misaligned */
	reset();
	n = 5000;
	img = image(n, 5);
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n) ^ 1) == 0);
	CHECK(send(w, img, n, 1000) == 0);
	CHECK(w1_imgw_end(w) != 0);
	CHECK(w->err && strstr(w->err, "CRC"));
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n)) == 0);
	CHECK(send(w, img, n - 1, 1000) == 0);
	CHECK(w1_imgw_end(w) != 0);
	CHECK(w1_imgw_begin(w, &hal, part, psize, n - 1, 0) == 0);
	CHECK(w1_imgw_write(w, img, n) != 0);
	N.bad[6] = N.bad[7] = 1;
	CHECK(w1_imgw_begin(w, &hal, part, psize, 7 * W1_NAND_BLOCK, 0) != 0);
	CHECK(w1_imgw_begin(w, &hal, part + 4096, psize, n, 0) != 0);
	CHECK(w1_imgw_begin(w, &hal, part, 0, n, 0) != 0);
	free(img);

	/* 6: the partition runs out of good blocks during erase failures */
	reset();
	for (int b = 5; b < 12; b++) {
		N.erase_fails[b] = 1;
	}
	n = 2 * W1_NAND_BLOCK;
	img = image(n, 6);
	CHECK(w1_imgw_begin(w, &hal, part, psize, n, w1_crc32(0, img, n)) == 0);
	CHECK(send(w, img, n, 4096) != 0);
	CHECK(w->err && strstr(w->err, "full"));
	free(img);

	/* 7: a board without NAND writing */
	{
		struct w1_esp_hal ro = hal;

		ro.nand_program_page = NULL;
		CHECK(w1_imgw_begin(w, &ro, part, psize, 10, 0) != 0);
	}

	free(w);
	printf("imgw: %d checks, %d failed\n%s\n", checks, fails, fails ? "TEST FAILED" : "TEST PASSED");
	return fails != 0;
}
