/*
 * <watch1/save.h> — settings and game saves in the NAND's `save` partition
 * (SYSTEM_CONTRACT.md §9.2): records of up to 253 952 bytes under a 32-bit
 * key, copy-on-write (a power cut loses at most the write in progress).
 * The format is in common/w1save/w1save.h. Thread-safe; mounted at boot.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef WATCH1_SAVE_H_
#define WATCH1_SAVE_H_

#include <stdint.h>

#define W1_SAVE_MAX_LEN 253952u

/* 0, -E2BIG, -ENOSPC, -EIO, -ENODEV (not mounted) */
int w1_save_write(uint32_t key, const void *data, uint32_t len);
/* the record's length (copied up to max), -ENOENT, -EIO */
int w1_save_read(uint32_t key, void *buf, uint32_t max);
int w1_save_delete(uint32_t key);
/* blocks free for new records (each holds one record) */
int w1_save_free(void);
/* read the partition again, as at boot (tests; after a NAND handover) */
int w1_save_mount(void);

#endif
