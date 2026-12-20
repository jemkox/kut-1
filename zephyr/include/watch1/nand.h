/*
 * <watch1/nand.h> — raw pages of the watch's SPI NAND (W25N04KV, 512 MB)
 * through NAND_CTRL (SYSTEM_CONTRACT.md §5.4), as the controller presents
 * it: 4096 + 256-byte pages, 64 pages a block, 2048 blocks (each page is
 * one page of each of two chip blocks). Thread-safe. Rows are block × 64 +
 * page.
 * Most code wants <watch1/save.h> instead.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef WATCH1_NAND_H_
#define WATCH1_NAND_H_

#include <stdbool.h>
#include <stdint.h>

#define W1_NAND_PAGE   4096u
#define W1_NAND_SPARE  256u
#define W1_NAND_PAGES  64u
#define W1_NAND_BLOCKS 2048u

/* ECC of a page read (the worse half): 0 clean, 1 corrected, 2
 * uncorrectable, 3 corrected above the threshold (refresh the block); or a
 * negative errno */
int w1_nand_read(uint32_t row, uint8_t *data, uint8_t *spare);
/* data 4096 bytes; spare 256 bytes or NULL (all FFh). 0 or -EIO */
int w1_nand_program(uint32_t row, const uint8_t *data, const uint8_t *spare);
int w1_nand_erase(uint32_t block);
/* the factory bad mark: spare byte 0 or 128 of page 0 (either chip
 * block's own mark) not FFh */
bool w1_nand_is_bad(uint32_t block);
void w1_nand_mark_bad(uint32_t block);
/* manufacturer << 8 | device (0xEFAA) */
int w1_nand_id(void);

#endif
