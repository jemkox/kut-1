/*
 * gba/macro.h, the port's wrapper: the decompilation's own macro.h, with every
 * DMA the game starts also handed to Port_DmaSet (common/agbport/port_dma.c).
 * Written by the local Qwen 3.6 35B-A3B from a spec.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PORT_GBA_MACRO_H
#define PORT_GBA_MACRO_H
#include_next "gba/macro.h"
void Port_DmaSet(int ch);
#undef DmaSetUnchecked
#define DmaSetUnchecked(dmaNum, src, dest, control)   \
{                                                     \
    vu32 *dmaRegs = (vu32 *)REG_ADDR_DMA##dmaNum;     \
    dmaRegs[0] = (vu32)(src);                         \
    dmaRegs[1] = (vu32)(dest);                        \
    dmaRegs[2] = (vu32)(control);                     \
    Port_DmaSet(dmaNum);                              \
}
#endif
