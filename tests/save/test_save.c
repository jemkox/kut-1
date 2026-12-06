/*
 * test_save.c — the `save` store (common/w1save) on the PC against a fake
 * NAND that keeps the rules of the real one: a page is programmed once
 * after an erase, in page order within the block, and programming only
 * clears bits. It can also cut the power in the middle of any program or
 * erase (the page or block is left half done: random bytes), fail a
 * program or erase, and make a page read back uncorrectable.
 * `make save_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1save.h"

#include <errno.h>
#include <setjmp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define FIRST 128u
#define NBLK  24u

static struct {
	uint8_t *mem;                       /* NBLK blocks of data */
	uint8_t bad[NBLK];                  /* the spare's bad mark */
	int8_t last_prog[NBLK];             /* last page programmed since erase */
	uint8_t ecc_bad[NBLK][W1SAVE_PAGES];
	uint32_t erases[NBLK];
	uint8_t fail_prog[NBLK];            /* the next program in this block fails */
	long ops, cut_at;                   /* power cut at operation cut_at (-1: never) */
	int violations;
	jmp_buf cut;
} N;

static uint32_t rng = 1;
static uint8_t rnd8(void) { rng = rng * 1103515245u + 12345u; return (uint8_t)(rng >> 16); }

static uint8_t *pg(uint32_t row)
{
	return N.mem + (size_t)(row - FIRST * W1SAVE_PAGES) * W1SAVE_PAGE;
}

static void op(void)
{
	if (N.cut_at >= 0 && N.ops++ == N.cut_at) {
		longjmp(N.cut, 1);
	}
}

static int n_read(void *c, uint32_t row, uint8_t *data)
{
	uint32_t b = row / W1SAVE_PAGES - FIRST;

	(void)c;
	memcpy(data, pg(row), W1SAVE_PAGE);
	return N.ecc_bad[b][row % W1SAVE_PAGES] ? W1SAVE_ECC_BAD : W1SAVE_ECC_OK;
}

static bool n_bad(void *c, uint32_t block) { (void)c; return N.bad[block - FIRST] != 0xFF; }

static int n_program(void *c, uint32_t row, const uint8_t *data)
{
	uint32_t b = row / W1SAVE_PAGES - FIRST, p = row % W1SAVE_PAGES;
	uint8_t *d = pg(row);

	(void)c;
	if ((int)p <= N.last_prog[b]) {
		N.violations++;                 /* out of order, or twice */
		printf("  violation: block %u page %u after page %d\n", b, p, N.last_prog[b]);
	}
	N.last_prog[b] = (int8_t)p;
	if (N.cut_at >= 0 && N.ops == N.cut_at) {
		for (uint32_t i = 0; i < W1SAVE_PAGE; i++) {
			d[i] &= rnd8() | data[i];       /* torn: some bits programmed */
		}
	}
	op();
	if (N.fail_prog[b]) {
		N.fail_prog[b] = 0;
		for (uint32_t i = 0; i < W1SAVE_PAGE; i += 7) {
			d[i] &= data[i];
		}
		return -1;
	}
	for (uint32_t i = 0; i < W1SAVE_PAGE; i++) {
		d[i] &= data[i];
	}
	return 0;
}

static int n_erase(void *c, uint32_t block)
{
	uint32_t b = block - FIRST;
	uint8_t *d = pg(block * W1SAVE_PAGES);

	(void)c;
	if (N.cut_at >= 0 && N.ops == N.cut_at) {
		for (int i = 0; i < (int)(W1SAVE_PAGES * W1SAVE_PAGE); i += 509) {
			d[i] |= rnd8();             /* half erased */
		}
	}
	op();
	memset(d, 0xFF, (size_t)W1SAVE_PAGES * W1SAVE_PAGE);
	memset(N.ecc_bad[b], 0, sizeof(N.ecc_bad[b]));
	N.last_prog[b] = -1;
	N.erases[b]++;
	return 0;
}

static void n_mark_bad(void *c, uint32_t block) { (void)c; N.bad[block - FIRST] = 0; }

static const struct w1save_nand nand = {NULL, n_read, n_bad, n_program, n_erase, n_mark_bad};

static void nand_fresh(void)
{
	memset(N.mem, 0xFF, (size_t)NBLK * W1SAVE_PAGES * W1SAVE_PAGE);
	memset(N.bad, 0xFF, sizeof(N.bad));
	memset(N.last_prog, -1, sizeof(N.last_prog));
	memset(N.ecc_bad, 0, sizeof(N.ecc_bad));
	memset(N.erases, 0, sizeof(N.erases));
	memset(N.fail_prog, 0, sizeof(N.fail_prog));
	N.cut_at = -1;
	N.ops = 0;
}

static uint8_t buf[W1SAVE_MAX_LEN + 8], want[W1SAVE_MAX_LEN + 8];

static void fill(uint8_t *p, uint32_t len, uint32_t seed)
{
	for (uint32_t i = 0; i < len; i++) {
		p[i] = (uint8_t)(seed * 31 + i * 7 + (i >> 9));
	}
}

static bool holds(struct w1save *s, uint32_t key, uint32_t len, uint32_t seed)
{
	int r = w1save_read(s, key, buf, sizeof(buf));

	fill(want, len, seed);
	return r == (int)len && memcmp(buf, want, len) == 0;
}

static struct w1save s;

static void test_basic(void)
{
	static const uint32_t lens[] = {0, 1, 100, 4095, 4096, 4097, 65536, W1SAVE_MAX_LEN};

	nand_fresh();
	N.bad[5] = 0x00;                    /* a factory bad block */
	CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0);
	CHECK(w1save_free(&s) == NBLK - 1);
	CHECK(w1save_read(&s, 1, buf, sizeof(buf)) == -ENOENT);
	for (uint32_t k = 0; k < 8; k++) {
		fill(want, lens[k], k);
		CHECK(w1save_write(&s, 100 + k, want, lens[k]) == 0);
	}
	CHECK(w1save_write(&s, 9, want, W1SAVE_MAX_LEN + 1) == -E2BIG);
	for (uint32_t k = 0; k < 8; k++) {
		CHECK(holds(&s, 100 + k, lens[k], k));
	}
	/* rewrite one, remount, everything still there, block 5 untouched */
	fill(want, 5000, 77);
	CHECK(w1save_write(&s, 103, want, 5000) == 0);
	CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0);
	CHECK(holds(&s, 103, 5000, 77));
	for (uint32_t k = 0; k < 8; k++) {
		CHECK(k == 3 || holds(&s, 100 + k, lens[k], k));
	}
	CHECK(N.last_prog[5] == -1 && N.erases[5] == 0);
	/* a short buffer gets the start, and the full length back */
	CHECK(w1save_read(&s, 106, buf, 10) == 65536);
	/* delete */
	CHECK(w1save_delete(&s, 103) == 0);
	CHECK(w1save_read(&s, 103, buf, sizeof(buf)) == -ENOENT);
	CHECK(w1save_delete(&s, 103) == -ENOENT);
	CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0);
	CHECK(w1save_read(&s, 103, buf, sizeof(buf)) == -ENOENT);
	CHECK(holds(&s, 107, W1SAVE_MAX_LEN, 7));
	CHECK(N.violations == 0);
	printf("basic: 8 records from 0 to %u bytes, rewrite, delete, remounts\n", W1SAVE_MAX_LEN);
}

static void test_full(void)
{
	uint32_t k = 0;
	int r;

	nand_fresh();
	CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0);
	fill(want, 3000, 1);
	while ((r = w1save_write(&s, 1000 + k, want, 3000)) == 0) {
		k++;
	}
	CHECK(r == -ENOSPC && k == NBLK - 1);
	/* full: a rewrite and a delete still work (the spare block) */
	fill(want, 3000, 2);
	CHECK(w1save_write(&s, 1005, want, 3000) == 0 && holds(&s, 1005, 3000, 2));
	CHECK(w1save_delete(&s, 1000) == 0);
	CHECK(w1save_write(&s, 5000, want, 3000) == 0);
	printf("full: %u records in %u blocks, then -ENOSPC; rewrite and delete still work\n", k, NBLK);
	/* with one block kept free it keeps working: the normal state */
	nand_fresh();
	CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0);
	fill(want, 3000, 1);
	for (k = 0; k < NBLK - 3; k++) {
		CHECK(w1save_write(&s, 2000 + k, want, 3000) == 0);
	}
	for (int i = 0; i < 50; i++) {
		CHECK(w1save_write(&s, 2000, want, 3000) == 0);
	}
	CHECK(holds(&s, 2000, 3000, 1) && holds(&s, 2000 + NBLK - 4, 3000, 1));
}

/* the step under test, cut short when the power fails */
static void step(int what, long cut)
{
	N.ops = 0;
	N.cut_at = cut;
	if (setjmp(N.cut) == 0) {
		fill(want, 12000, 3);
		if (what == 0) {
			w1save_write(&s, 7, want, 12000);
		} else {
			w1save_delete(&s, 7);
		}
	}
	N.cut_at = -1;
}

/* the power fails at every step of a rewrite and of a delete: after a
 * remount the key reads as the old or the new version, never anything
 * else, and the store works again */
static void test_cuts(void)
{
	int ok_old = 0, ok_new = 0, ok_gone = 0;
	long n_ops;

	for (int what = 0; what < 2; what++) {
		/* count the operations of the step without a cut */
		nand_fresh();
		w1save_mount(&s, &nand, FIRST, NBLK);
		fill(want, 20000, 1);
		w1save_write(&s, 7, want, 20000);
		fill(want, 9000, 2);
		w1save_write(&s, 7, want, 9000);       /* two versions kept */
		fill(want, 300, 9);
		w1save_write(&s, 8, want, 300);
		step(what, 1L << 30);
		n_ops = N.ops;

		for (long cut = 0; cut <= n_ops; cut++) {
			nand_fresh();
			w1save_mount(&s, &nand, FIRST, NBLK);
			fill(want, 20000, 1);
			w1save_write(&s, 7, want, 20000);
			fill(want, 9000, 2);
			w1save_write(&s, 7, want, 9000);
			fill(want, 300, 9);
			w1save_write(&s, 8, want, 300);
			step(what, cut);
			/* power back: mount and look */
			CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0);
			if (holds(&s, 7, 9000, 2)) {
				ok_old++;
			} else if (what == 0 && holds(&s, 7, 12000, 3)) {
				ok_new++;
			} else if (what == 1 && w1save_read(&s, 7, buf, sizeof(buf)) == -ENOENT) {
				ok_gone++;
			} else {
				CHECK(!"key 7 is neither the old nor the new version");
				printf("  cut %ld of %s\n", cut, what ? "delete" : "write");
			}
			CHECK(holds(&s, 8, 300, 9));
			fill(want, 5000, 4);
			CHECK(w1save_write(&s, 7, want, 5000) == 0);
			CHECK(holds(&s, 7, 5000, 4));
			CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0 && holds(&s, 7, 5000, 4));
		}
		printf("power cut at each of the %ld steps of a %s: old %d, new %d, deleted %d\n",
		       n_ops + 1, what ? "delete" : "rewrite", ok_old, ok_new, ok_gone);
		ok_old = ok_new = ok_gone = 0;
	}
	CHECK(N.violations == 0);
}

static void test_faults(void)
{
	uint32_t newest = 0;

	/* an uncorrectable page in the newest copy: the one before is read */
	nand_fresh();
	w1save_mount(&s, &nand, FIRST, NBLK);
	fill(want, 10000, 1);
	w1save_write(&s, 3, want, 10000);
	fill(want, 10000, 2);
	w1save_write(&s, 3, want, 10000);
	for (uint32_t i = 0; i < NBLK; i++) {
		if (s.blk[i].state == W1SAVE_USED && s.blk[i].seq > s.blk[newest].seq) {
			newest = i;
		}
	}
	N.ecc_bad[newest][2] = 1;
	CHECK(holds(&s, 3, 10000, 1));
	printf("ECC: uncorrectable page in the newest copy, the copy before read instead\n");

	/* a program fails: that block is marked bad, the record lands elsewhere */
	nand_fresh();
	w1save_mount(&s, &nand, FIRST, NBLK);
	N.fail_prog[s.next] = 1;
	{
		uint32_t failing = s.next;

		fill(want, 7000, 5);
		CHECK(w1save_write(&s, 4, want, 7000) == 0);
		CHECK(holds(&s, 4, 7000, 5));
		CHECK(N.bad[failing] == 0);
		CHECK(w1save_mount(&s, &nand, FIRST, NBLK) == 0 && holds(&s, 4, 7000, 5));
		CHECK(s.blk[failing].state == W1SAVE_BAD);
	}
	printf("program failure: block marked bad, record written to the next one\n");
}

/* one key written 2000 times: the erases spread over the blocks */
static void test_wear(void)
{
	uint32_t lo = UINT32_MAX, hi = 0;

	nand_fresh();
	w1save_mount(&s, &nand, FIRST, NBLK);
	fill(want, 2000, 3);
	for (int i = 0; i < 2000; i++) {
		w1save_write(&s, 1, want, 2000);
	}
	for (uint32_t b = 0; b < NBLK; b++) {
		lo = N.erases[b] < lo ? N.erases[b] : lo;
		hi = N.erases[b] > hi ? N.erases[b] : hi;
	}
	CHECK(hi - lo <= 2);
	CHECK(holds(&s, 1, 2000, 3));
	printf("wear: 2000 rewrites of one key, erases per block %u..%u\n", lo, hi);
}

int main(void)
{
	N.mem = malloc((size_t)NBLK * W1SAVE_PAGES * W1SAVE_PAGE);
	test_basic();
	test_full();
	test_cuts();
	test_faults();
	test_wear();
	free(N.mem);
	printf("%d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("save_host_test: TEST PASSED\n");
	}
	return fails != 0;
}
