/*
 * w1_assets.h — the `assets` partition's index (SYSTEM_CONTRACT.md §9.2: from
 * 0x0900_0000, written by the ESP32 only): which games and other assets the
 * watch holds and where. Format v1 (contract D-8, rev 1.24):
 *
 *  - the partition is skip-bad-block linear storage (§9.2); "logical"
 *    offsets below count good blocks only;
 *  - logical page 0: a 64-byte image header (§9.4) with image_type 3
 *    (ASSETS), image_id "AIDX", length = 64 x the number of entries, crc32
 *    of the entries; the entries follow from byte 64, 64 bytes each, at most
 *    63 so the whole index is one page;
 *  - an entry, little-endian:
 *      0  asset_id u32       unique, never 0
 *      4  kind u8            W1_ASSET_*
 *      5  flags u8           reserved, 0
 *      6  reserved u16
 *      8  image_id u32       the console bitstream that runs it ("GBC1"), 0 for
 *                            the ESP32's own games
 *     12  offset u32         logical byte offset in the partition, block aligned
 *     16  length u32         bytes
 *     20  crc32 u32          of the bytes
 *     24  name[40]           UTF-8, NUL-padded
 *  - each asset starts at a block boundary (a GBC game wastes the rest of
 *    its last 256 KB block; the partition has room for thousands).
 *
 * Plain C, shared by the ESP32 (esp32/w1esp), the HOME image's launcher and
 * tools/w1_assets.py, which builds the partition.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_ASSETS_H
#define W1_ASSETS_H

#include <stdint.h>

#define W1_PART_ASSETS    0x09000000u
#define W1_PART_CSAVE     0x08000000u     /* console saves: w1save records under asset_id */
#define W1_CSAVE_BLOCKS   64u             /* 16 MB */
#define W1_ASSETS_MAX     63
#define W1_ASSETS_ID      0x58444941u     /* "AIDX" */

enum {
	W1_ASSET_GB = 1,          /* a Game Boy / Game Boy Color game for the GBC1 image */
	W1_ASSET_ESP_GAME = 2,    /* a game the ESP32 runs itself (the FPGA stays off) */
	W1_ASSET_OTHER = 3,       /* GIFs, faces and the like */
};

struct w1_asset {
	uint32_t id;
	uint8_t kind, flags;
	uint32_t image_id, offset, length, crc32;
	char name[41];
};

/* the index page: the number of entries (0..63), or <0 if there is no valid
 * index (-1 bad header, -2 bad crc). crc32 is the §9.4 one (w1_crc32). */
int w1_assets_parse(const uint8_t page[4096], struct w1_asset *out, int max,
		    uint32_t (*crc32)(uint32_t crc, const void *b, uint32_t n));
/* the entry with this id, or NULL */
const struct w1_asset *w1_assets_find(const struct w1_asset *a, int n, uint32_t id);

#endif
