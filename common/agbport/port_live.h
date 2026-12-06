/*
 * port_live.h — what the PC port (the game, 32-bit) and its viewer
 * (common/agbport/viewer/pokeview.c, 64-bit SDL2) share, through a file
 * both map (/dev/shm/...): the latest frame, the buttons held, and the
 * sound as a ring of 8-bit stereo samples. Every field is fixed-size, so the
 * layout is the same for both.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PORT_LIVE_H
#define PORT_LIVE_H
#include <stdint.h>

#define PORT_LIVE_MAGIC   0x57314C56u      /* "W1LV" */
#define PORT_LIVE_AUDIO   32768u           /* ring size in stereo samples (a power of two) */

struct PortLive {
    uint32_t magic;                        /* the game writes it once mapped */
    volatile uint32_t frame;               /* frames finished; bumped after pix is written */
    volatile uint16_t keys;                /* buttons held, GBA bit order (bit 0 A ... bit 9 L), 1 = held */
    volatile uint16_t quit;                /* the viewer sets 1: the game exits */
    uint32_t audioRate;                    /* samples a second (the game sets it, 0 until the first frame) */
    volatile uint32_t audioWrite;          /* stereo samples written so far (the game) */
    volatile uint32_t audioRead;           /* stereo samples consumed so far (the viewer) */
    uint16_t pix[160][240];                /* BGR555, as the GBA */
    int8_t audio[PORT_LIVE_AUDIO][2];      /* [i % PORT_LIVE_AUDIO] = {left, right} */
};

#endif
