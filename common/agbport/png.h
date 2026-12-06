/*
 * png.h — the PC port's frame writer.
 * Written by the local Qwen 3.6 35B-A3B from a spec; reviewed.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PNG_H
#define PNG_H

#include <stdint.h>

int png_write_bgr555(const char *path, const uint16_t *pix, int w, int h);

#endif
