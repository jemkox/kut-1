/*
 * port_dma.c — the GBA's four DMA channels for the PC port: started at once, at VBlank or at each HBlank, as the game's register writes ask.
 * Written by the local Qwen 3.6 35B-A3B from a spec; a count of 0 (0x4000 / 0x10000 units) fixed in review.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include "port_addr.h"

extern void Port_RaiseIrq(uint16_t bit);

typedef struct {
    uint32_t src;
    uint32_t dst;
    uint32_t count;
    uint16_t control;
    int active;
} DmaState;

static DmaState dma[4];

static void latch(int ch) {
    uint32_t base = PA_IO + 0xB0 + 12 * ch;
    dma[ch].src = *(volatile uint32_t *)(base + 0);
    dma[ch].dst = *(volatile uint32_t *)(base + 4);
    dma[ch].count = *(volatile uint16_t *)(base + 8);
    if (dma[ch].count == 0)
        dma[ch].count = ch == 3 ? 0x10000 : 0x4000;
    dma[ch].control = *(volatile uint16_t *)(base + 10);
    dma[ch].active = 1;
}

static void transfer(int ch) {
    uint16_t control = dma[ch].control;
    int is32bit = (control >> 10) & 1;
    int dst_step = (control >> 5) & 3;
    int src_step = (control >> 7) & 3;
    int repeat = (control >> 9) & 1;
    int timing = (control >> 12) & 3;
    int irq = (control >> 14) & 1;

    uint32_t unit = is32bit ? 4 : 2;
    uint32_t src = dma[ch].src;
    uint32_t dst = dma[ch].dst;
    uint32_t count = dma[ch].count;

    /* Mask src and dst down to a multiple of unit */
    if (unit == 4) {
        src &= ~0x3;
        dst &= ~0x3;
    } else {
        src &= ~0x1;
        dst &= ~0x1;
    }

    uint32_t dad = dma[ch].dst;
    uint32_t cnt_l = *(volatile uint16_t *)(PA_IO + 0xB0 + 12 * ch + 8);
    if (cnt_l == 0) {
        if (ch == 3) {
            cnt_l = 0x10000;
        } else {
            cnt_l = 0x4000;
        }
    }

    for (uint32_t i = 0; i < count; i++) {
        if (is32bit) {
            volatile uint32_t *s = (volatile uint32_t *)src;
            volatile uint32_t *d = (volatile uint32_t *)dst;
            *d = *s;
        } else {
            volatile uint16_t *s = (volatile uint16_t *)src;
            volatile uint16_t *d = (volatile uint16_t *)dst;
            *d = *s;
        }

        if (src_step == 0) {
            src += unit;
        } else if (src_step == 1) {
            src -= unit;
        }
        /* step 2 is fixed, step 3 is increment and reload (only dst) */

        if (dst_step == 0) {
            dst += unit;
        } else if (dst_step == 1) {
            dst -= unit;
        } else if (dst_step == 3) {
            dst += unit;
        }
        /* step 2 is fixed */
    }

    if (repeat && timing != 0) {
        dma[ch].src = src;
        dma[ch].dst = dst;
        dma[ch].count = cnt_l;
        if (dst_step == 3) {
            dma[ch].dst = dad;
        }
        /* Channel stays active */
    } else {
        /* Disable channel */
        uint16_t new_control = *(volatile uint16_t *)(PA_IO + 0xB0 + 12 * ch + 10);
        new_control &= ~(1 << 15);
        *(volatile uint16_t *)(PA_IO + 0xB0 + 12 * ch + 10) = new_control;
        dma[ch].active = 0;
        if (irq) {
            Port_RaiseIrq(0x100 << ch);
        }
    }
}

void Port_DmaSet(int ch) {
    if (ch < 0 || ch > 3) return;
    uint16_t control = *(volatile uint16_t *)(PA_IO + 0xB0 + 12 * ch + 10);
    if (!(control & (1 << 15))) {
        dma[ch].active = 0;
        return;
    }
    latch(ch);
    int timing = (control >> 12) & 3;
    if (timing == 0) {
        transfer(ch);
    } else if (timing == 3) {
        dma[ch].active = 0;
    } else {
        /* Timing 1 or 2: leave active, handled by Port_DmaTimed */
    }
}

void Port_DmaTimed(int timing) {
    int ch;
    for (ch = 0; ch < 4; ch++) {
        uint16_t control = *(volatile uint16_t *)(PA_IO + 0xB0 + 12 * ch + 10);
        if (!(control & (1 << 15))) {
            dma[ch].active = 0;
            continue;
        }
        if (!dma[ch].active) {
            latch(ch);
        }
        if (dma[ch].active) {
            int t = (dma[ch].control >> 12) & 3;
            if (t == timing) {
                transfer(ch);
            }
        }
    }
}
