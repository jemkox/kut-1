/*
 * png.c — 240x160 BGR555 frames to PNG (stored deflate, no zlib), safe in a signal handler: one static buffer, open/write/close.
 * Written by the local Qwen 3.6 35B-A3B from a spec; the zlib header, the stored blocks' source and the Adler-32 fixed in review.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "png.h"
#include <unistd.h>
#include <fcntl.h>

/* CRC-32 table */
static uint32_t crc_table[256];
static int crc_table_init = 0;

static void init_crc_table(void) {
    uint32_t poly = 0xEDB88320;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int j = 0; j < 8; j++) {
            if (c & 1)
                c = (c >> 1) ^ poly;
            else
                c = c >> 1;
        }
        crc_table[i] = c;
    }
    crc_table_init = 1;
}

static uint32_t crc32(uint32_t crc, const uint8_t *data, int len) {
    if (!crc_table_init) init_crc_table();
    for (int i = 0; i < len; i++) {
        crc = (crc >> 8) ^ crc_table[(crc ^ data[i]) & 0xFF];
    }
    return crc;
}

/* Adler32 */
static uint32_t adler32(const uint8_t *data, int len) {
    uint32_t a = 1;
    uint32_t b = 0;
    for (int i = 0; i < len; i++) {
        a = (a + data[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}

/* Write a chunk: length (4B BE), type (4B), data (len), crc (4B BE) */
static void write_chunk(int fd, const char *type, const uint8_t *data, int len) {
    uint32_t crc = 0xFFFFFFFF;
    crc = crc32(crc, (const uint8_t *)type, 4);
    crc = crc32(crc, data, len);
    crc ^= 0xFFFFFFFF;

    uint8_t hdr[4];
    hdr[0] = (len >> 24) & 0xFF;
    hdr[1] = (len >> 16) & 0xFF;
    hdr[2] = (len >> 8) & 0xFF;
    hdr[3] = len & 0xFF;
    write(fd, hdr, 4);
    write(fd, type, 4);
    if (len > 0) write(fd, data, len);
    uint8_t crc_hdr[4];
    crc_hdr[0] = (crc >> 24) & 0xFF;
    crc_hdr[1] = (crc >> 16) & 0xFF;
    crc_hdr[2] = (crc >> 8) & 0xFF;
    crc_hdr[3] = crc & 0xFF;
    write(fd, crc_hdr, 4);
}

int png_write_bgr555(const char *path, const uint16_t *pix, int w, int h) {
    /* Max size check: 240x160 BGR555 -> 240*160*3 + row filters + zlib overhead + PNG headers
       Raw pixel data: 240*160*3 = 115200 bytes.
       With filter bytes: 115200 + 160 = 115360.
       Zlib STORED: each block max 65535 bytes. 115360 bytes -> ~2 blocks.
       Block header: 2 bytes (BFINAL+BTYPE) + 2 bytes LEN + 2 bytes NLEN = 6 bytes per block.
       So zlib overhead ~ 12 bytes.
       Adler32: 4 bytes.
       IDAT chunk: ~115360 + 12 + 4 = 115376 bytes + 12 bytes chunk header = 115388.
       IHDR: 13 bytes + 12 = 25.
       Signature: 8 bytes.
       IEND: 0 data + 12 = 12.
       Total ~ 115425 bytes. 300000 is plenty.
    */
    if (w <= 0 || h <= 0) return -1;

    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return -1;

    /* PNG Signature */
    const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    write(fd, sig, 8);

    /* IHDR */
    uint8_t ihdr_data[13];
    ihdr_data[0] = (w >> 24) & 0xFF;
    ihdr_data[1] = (w >> 16) & 0xFF;
    ihdr_data[2] = (w >> 8) & 0xFF;
    ihdr_data[3] = w & 0xFF;
    ihdr_data[4] = (h >> 24) & 0xFF;
    ihdr_data[5] = (h >> 16) & 0xFF;
    ihdr_data[6] = (h >> 8) & 0xFF;
    ihdr_data[7] = h & 0xFF;
    ihdr_data[8] = 8;  /* bit depth */
    ihdr_data[9] = 2;  /* color type: RGB */
    ihdr_data[10] = 0; /* compression */
    ihdr_data[11] = 0; /* filter */
    ihdr_data[12] = 0; /* interlace */
    write_chunk(fd, "IHDR", ihdr_data, 13);

    /* Build raw image data: BGR555 to RGB888 */
    /* We need to build the raw pixel data into a buffer.
       Each pixel: 3 bytes (R, G, B).
       Each row: filter byte 0 + w*3 bytes.
       Total raw size: h * (1 + w*3)
    */
    int raw_row_size = 1 + w * 3;
    int raw_total_size = h * raw_row_size;

    /* Check if raw_total_size fits in our static buffer minus some margin for zlib */
    /* We'll use the static buffer for raw data and zlib output */
    static uint8_t buf[300000];
    if (raw_total_size > 200000) {
        close(fd);
        return -1;
    }

    /* Convert BGR555 to RGB888 and add filter bytes */
    uint8_t *raw = buf;
    for (int y = 0; y < h; y++) {
        *raw++ = 0; /* filter byte */
        for (int x = 0; x < w; x++) {
            uint16_t c = pix[y * w + x];
            uint8_t r = c & 0x1F;
            uint8_t g = (c >> 5) & 0x1F;
            uint8_t b = (c >> 10) & 0x1F;
            /* Expand 5-bit to 8-bit: (x << 3) | (x >> 2) */
            *raw++ = (r << 3) | (r >> 2);
            *raw++ = (g << 3) | (g >> 2);
            *raw++ = (b << 3) | (b >> 2);
        }
    }

    /* Build zlib stream after the raw rows: header, STORED blocks, adler32 */
    raw = buf;
    uint8_t *zlib = buf + raw_total_size;
    int remaining = raw_total_size;
    uint8_t *zlib_start = zlib;
    *zlib++ = 0x78;
    *zlib++ = 0x01;

    while (remaining > 0) {
        int block_len = remaining;
        if (block_len > 65535) block_len = 65535;

        uint8_t bfinal_btype = 0;
        if (remaining <= 65535) bfinal_btype = 0x01; /* BFINAL=1, BTYPE=00 */
        else bfinal_btype = 0x00; /* BFINAL=0, BTYPE=00 */

        *zlib++ = bfinal_btype;

        uint16_t len = block_len;
        *zlib++ = len & 0xFF;
        *zlib++ = (len >> 8) & 0xFF;

        uint16_t nlen = ~len;
        *zlib++ = nlen & 0xFF;
        *zlib++ = (nlen >> 8) & 0xFF;

        /* Copy raw data */
        for (int i = 0; i < block_len; i++) {
            *zlib++ = *raw++;
        }
        remaining -= block_len;
    }

    /* Append Adler32 of the raw rows */
    uint32_t adler = adler32(buf, raw_total_size);
    *zlib++ = (adler >> 24) & 0xFF;
    *zlib++ = (adler >> 16) & 0xFF;
    *zlib++ = (adler >> 8) & 0xFF;
    *zlib++ = adler & 0xFF;

    int zlib_total = zlib - zlib_start;

    /* Write IDAT chunk */
    write_chunk(fd, "IDAT", zlib_start, zlib_total);

    /* Write IEND */
    write_chunk(fd, "IEND", NULL, 0);

    close(fd);
    return 0;
}
