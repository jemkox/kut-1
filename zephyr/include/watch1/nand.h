/*
 * <watch1/nand.h> — raw pages of the watch's SPI NAND (XT26G08D: 4096 +
 * 256-byte pages, 64 pages a block, 4096 blocks) through NAND_CTRL
 * (SYSTEM_CONTRACT.md §5.4). Thread-safe. Rows are block × 64 + page.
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
#define W1_NAND_BLOCKS 4096u

/* ECC of a page read: 0 clean, 1 corrected, 2 uncorrectable, 3 corrected
 * at the limit (refresh the block); or a negative errno */
int w1_nand_read(uint32_t row, uint8_t *data, uint8_t *spare);
/* data 4096 bytes; spare 256 bytes or NULL (all FFh). 0 or -EIO */
int w1_nand_program(uint32_t row, const uint8_t *data, const uint8_t *spare);
int w1_nand_erase(uint32_t block);
/* the factory bad mark: spare byte 0 of page 0 not FFh */
bool w1_nand_is_bad(uint32_t block);
void w1_nand_mark_bad(uint32_t block);
/* manufacturer << 8 | device (0x0B37) */
int w1_nand_id(void);

#endif
