/*
 * bios.c — the GBA BIOS calls the Gen 3 games make (copies, decompression,
 * division, square root, arctangent, affine set-up, RAM reset), in C.
 * Written by the local Qwen 3.6 35B-A3B from a spec, two rounds; LZ77 flag
 * and size, and ObjAffineSet's stride, fixed in review.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "port_addr.h"

void LZ77UnCompVram(const void *src, void *dest);
void RLUnCompVram(const void *src, void *dest);

/* Struct layouts from types.h */
struct BgAffineSrcData { int32_t texX, texY; int16_t scrX, scrY, sx, sy; uint16_t alpha; };
struct BgAffineDstData { int16_t pa, pb, pc, pd; int32_t dx, dy; };
struct ObjAffineSrcData { int16_t xScale, yScale; uint16_t rotation; };

/* Sine LUT */
static int16_t sSinLut[256];
static int sSinLutInitialized = 0;

static void InitSinLut(void) {
    int i;
    for (i = 0; i < 256; i++) {
        sSinLut[i] = (int16_t)lround(sin(i * 2.0 * M_PI / 256.0) * 16384.0);
    }
    sSinLutInitialized = 1;
}

static int16_t GetSin(int16_t angle) {
    if (!sSinLutInitialized) InitSinLut();
    return sSinLut[(angle >> 8) & 0xFF];
}

static int16_t GetCos(uint16_t angle) {
    if (!sSinLutInitialized) InitSinLut();
    return sSinLut[((angle >> 8) + 64) & 0xFF];
}

void CpuSet(const void *src, void *dest, uint32_t control) {
    uint32_t count = control & 0x1FFFFF;
    int32_t size = control & (1 << 26);
    int32_t fixed = control & (1 << 24);
    
    if (count == 0) return;
    
    if (fixed) {
        /* Fill mode */
        uint32_t val;
        if (size) {
            val = ((const uint32_t*)src)[0];
        } else {
            val = ((const uint16_t*)src)[0];
        }
        
        if (size) {
            uint32_t *d = (uint32_t*)dest;
            for (uint32_t i = 0; i < count; i++) {
                d[i] = val;
            }
        } else {
            uint16_t *d = (uint16_t*)dest;
            for (uint32_t i = 0; i < count; i++) {
                d[i] = (uint16_t)val;
            }
        }
    } else {
        /* Copy mode */
        if (size) {
            const uint32_t *s = (const uint32_t*)src;
            uint32_t *d = (uint32_t*)dest;
            for (uint32_t i = 0; i < count; i++) {
                d[i] = s[i];
            }
        } else {
            const uint16_t *s = (const uint16_t*)src;
            uint16_t *d = (uint16_t*)dest;
            for (uint32_t i = 0; i < count; i++) {
                d[i] = s[i];
            }
        }
    }
}

void CpuFastSet(const void *src, void *dest, uint32_t control) {
    uint32_t count = control & 0x1FFFFF;
    int32_t fixed = control & (1 << 24);
    
    /* Round count up to multiple of 8 words */
    uint32_t rounded_count = (count + 7) & ~7;
    
    if (rounded_count == 0) return;
    
    if (fixed) {
        /* Fill mode */
        uint32_t val = ((const uint32_t*)src)[0];
        uint32_t *d = (uint32_t*)dest;
        for (uint32_t i = 0; i < rounded_count; i++) {
            d[i] = val;
        }
    } else {
        /* Copy mode */
        const uint32_t *s = (const uint32_t*)src;
        uint32_t *d = (uint32_t*)dest;
        for (uint32_t i = 0; i < rounded_count; i++) {
            d[i] = s[i];
        }
    }
}

void LZ77UnCompWram(const void *src, void *dest) {
    LZ77UnCompVram(src, dest);
}

void LZ77UnCompVram(const void *src, void *dest) {
    const uint8_t *s = (const uint8_t*)src;
    uint8_t *d = (uint8_t*)dest;
    
    /* Header: bits 0-7 = 0x10, bits 8-31 = size */
    uint32_t header = ((const uint32_t*)src)[0];
    uint32_t size = header >> 8;
    
    /* Skip header */
    s += 4;
    
    uint32_t written = 0;
    
    while (written < size) {
        uint8_t flag = *s++;
        
        int i;
        for (i = 0; i < 8; i++) {
            if (written >= size) break;
            
            if (!(flag & 0x80)) {
                /* Literal */
                d[written++] = *s++;
            } else {
                /* Back-reference */
                uint8_t b0 = *s++;
                uint8_t b1 = *s++;
                uint32_t length = (b0 >> 4) + 3;
                uint32_t displacement = ((b0 & 0xF) << 8 | b1) + 1;
                
                uint8_t *src_ref = d + written - displacement;
                uint32_t j;
                for (j = 0; j < length; j++) {
                    if (written >= size) break;
                    d[written++] = src_ref[j];
                }
            }
            flag <<= 1;
        }
    }
}

void RLUnCompWram(const void *src, void *dest) {
    RLUnCompVram(src, dest);
}

void RLUnCompVram(const void *src, void *dest) {
    const uint8_t *s = (const uint8_t*)src;
    uint8_t *d = (uint8_t*)dest;
    
    /* Header: bits 8-31 = size */
    uint32_t header = ((const uint32_t*)src)[0];
    uint32_t size = header >> 8;
    
    /* Skip header */
    s += 4;
    
    uint32_t written = 0;
    
    while (written < size) {
        uint8_t flag = *s++;
        
        if (flag & 0x80) {
            /* Run */
            uint8_t count = (flag & 0x7F) + 3;
            uint8_t val = *s++;
            uint32_t i;
            for (i = 0; i < count; i++) {
                if (written >= size) break;
                d[written++] = val;
            }
        } else {
            /* Literal */
            uint8_t count = (flag & 0x7F) + 1;
            uint32_t i;
            for (i = 0; i < count; i++) {
                if (written >= size) break;
                d[written++] = *s++;
            }
        }
    }
}

int32_t Div(int32_t num, int32_t denom) {
    if (denom == 0) return 0;
    if (num == INT32_MIN && denom == -1) return INT32_MIN;
    return num / denom;
}

uint16_t Sqrt(uint32_t num) {
    uint32_t res = 0;
    uint32_t bit = 1u << 30;
    while (bit > num) bit >>= 2;
    while (bit) {
        if (num >= res + bit) {
            num -= res + bit;
            res = (res >> 1) + bit;
        } else {
            res >>= 1;
        }
        bit >>= 2;
    }
    return (uint16_t)res;
}

uint16_t ArcTan2(int16_t x, int16_t y) {
    if (!sSinLutInitialized) InitSinLut();
    
    if (x == 0 && y == 0) return 0;
    
    double angle = atan2((double)y, (double)x);
    double normalized = angle / (2.0 * M_PI);
    
    /* Wrap to 0..1 */
    if (normalized < 0.0) normalized += 1.0;
    if (normalized >= 1.0) normalized -= 1.0;
    
    double result = normalized * 65536.0;
    
    /* Wrap to 0..65535 */
    if (result < 0.0) result += 65536.0;
    if (result >= 65536.0) result -= 65536.0;
    
    return (uint16_t)lround(result);
}

void BgAffineSet(struct BgAffineSrcData *src, struct BgAffineDstData *dest, int32_t count) {
    int32_t i;
    for (i = 0; i < count; i++) {
        int16_t theta = src[i].alpha;
        int16_t s = GetSin(theta);
        int16_t c = GetCos((uint16_t)theta);
        
        int32_t sx = src[i].sx;
        int32_t sy = src[i].sy;
        int32_t scrX = src[i].scrX;
        int32_t scrY = src[i].scrY;
        
        int32_t pa = (sx * c) >> 14;
        int32_t pb = -(sx * s) >> 14;
        int32_t pc = (sy * s) >> 14;
        int32_t pd = (sy * c) >> 14;
        
        int32_t dx = src[i].texX - (pa * scrX + pb * scrY);
        int32_t dy = src[i].texY - (pc * scrX + pd * scrY);
        
        dest[i].pa = (int16_t)pa;
        dest[i].pb = (int16_t)pb;
        dest[i].pc = (int16_t)pc;
        dest[i].pd = (int16_t)pd;
        dest[i].dx = dx;
        dest[i].dy = dy;
    }
}

void ObjAffineSet(struct ObjAffineSrcData *src, void *dest, int32_t count, int32_t offset) {
    int32_t i;
    for (i = 0; i < count; i++) {
        uint16_t theta = src[i].rotation;
        int16_t sx = src[i].xScale;
        int16_t sy = src[i].yScale;
        
        int16_t s = GetSin((int16_t)theta);
        int16_t c = GetCos(theta);
        
        int32_t pa = (sx * c) >> 14;
        int32_t pb = -(sx * s) >> 14;
        int32_t pc = (sy * s) >> 14;
        int32_t pd = (sy * c) >> 14;
        
        uint8_t *d = (uint8_t*)dest + i * 4 * offset;
        /* one value every `offset` bytes: 2 for a packed matrix, 8 into OAM */
        *(int16_t *)(d + 0 * offset) = (int16_t)pa;
        *(int16_t *)(d + 1 * offset) = (int16_t)pb;
        *(int16_t *)(d + 2 * offset) = (int16_t)pc;
        *(int16_t *)(d + 3 * offset) = (int16_t)pd;
    }
}

/* palette, OAM and the display registers may be AGB2D's (the RV32 build),
 * which takes no byte writes: clear them a halfword at a time */
static void Clear16(uint32_t addr, uint32_t bytes) {
    for (uint32_t i = 0; i < bytes; i += 2)
        *(volatile uint16_t *)(addr + i) = 0;
}

void RegisterRamReset(uint32_t flags) {
    if (flags & (1 << 0))
        memset((void *)PA_EWRAM, 0, 0x40000);
    if (flags & (1 << 1))
        memset((void *)PA_IWRAM, 0, 0x8000 - 0x200);
    if (flags & (1 << 2))
        Clear16(PA_PLTT, 0x400);
    if (flags & (1 << 3))
        memset((void *)PA_VRAM, 0, 0x18000);
    if (flags & (1 << 4))
        Clear16(PA_OAM, 0x400);
    if (flags & (1 << 5)) {
        memset((void *)(PA_IO + 0x120), 0, 0x15F - 0x120 + 1);
        /* KEYINPUT (0x130) is the buttons, an input the BIOS cannot clear */
        *(volatile uint16_t *)(PA_IO + 0x130) = 0x03FF;
    }
    if (flags & (1 << 6))
        memset((void *)(PA_IO + 0x60), 0, 0xAF - 0x60 + 1);
    if (flags & (1 << 7)) {
        /* Clear all other I/O registers */
        Clear16(PA_DISP, 0x60);
        memset((void *)(PA_IO + 0x0B0), 0, 0x11F - 0x0B0 + 1);
        memset((void *)(PA_IO + 0x200), 0, 0x20B - 0x200 + 1);
        /* DISPCNT: forced blank */
        *(volatile uint16_t *)PA_DISP = 0x0080;
    }
}

extern void Port_SoftReset(uint32_t flags) __attribute__((noreturn));

void SoftReset(uint32_t flags) {
    Port_SoftReset(flags);
}
