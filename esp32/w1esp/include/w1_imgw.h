/*
 * w1_imgw.h — write an image into a NAND partition (STATUS B17).
 *
 * A new board's NAND is blank. Over the bring-up test pads, a host tool
 * (tools/w1_flash.py) sends a partition image made by tools/w1_image.py in
 * pieces; this writes it the way the readers read it (contract §9.2):
 * logical block n of the partition is the n-th block, counted from the
 * partition's start, that is not marked bad. Blocks are erased as they are
 * reached. A block whose erase fails is marked bad and skipped; a page
 * whose program fails marks its block bad and ends the write with an error
 * (write the image again: the bad block is skipped next time). At the end
 * the image is read back and its CRC-32 (zlib's) checked.
 *
 * The caller powers the NAND (the switched rail, FPGA left unconfigured)
 * and keeps the FPGA off throughout. Plain C, no OS: tests/esp32/test_imgw.c.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_IMGW_H
#define W1_IMGW_H

#include <stdint.h>
#include "w1_esp.h"

struct w1_imgw {
	const struct w1_esp_hal *hal;
	uint32_t first, nblocks;        /* the partition, in blocks */
	uint32_t size, crc;             /* what the host says the image is */
	uint32_t got, run;              /* bytes taken so far, their CRC */
	uint32_t next;                  /* next physical block to try */
	int64_t blk;                    /* physical block being filled, -1 none */
	uint32_t pg, fill;              /* its next page, bytes in page[] */
	const char *err;                /* set once: every later call fails */
	uint8_t page[W1_NAND_PAGE];
};

/* part, part_size: byte offset and length of the partition (block
 * aligned); size, crc: the image's. 0, or <0 with w->err set */
int w1_imgw_begin(struct w1_imgw *w, const struct w1_esp_hal *hal, uint32_t part,
		  uint32_t part_size, uint32_t size, uint32_t crc);
int w1_imgw_write(struct w1_imgw *w, const uint8_t *b, uint32_t n);
/* the last page, then the read-back check */
int w1_imgw_end(struct w1_imgw *w);

#endif
