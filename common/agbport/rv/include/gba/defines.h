/*
 * gba/defines.h, the RV32 build's wrapper: the decompilation's own header,
 * with the GBA's memory moved to where w1_soc's Gen 3 image has it
 * (port_rv_map.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PORT_RV_GBA_DEFINES_H
#define PORT_RV_GBA_DEFINES_H
#include_next "gba/defines.h"
#include "port_rv_map.h"

#undef SOUND_INFO_PTR
#undef INTR_CHECK
#undef INTR_VECTOR
#define SOUND_INFO_PTR (*(struct SoundInfo **)(PORT_IWRAM + 0x7FF0))
#define INTR_CHECK     (*(u16 *)(PORT_IWRAM + 0x7FF8))
#define INTR_VECTOR    (*(void **)(PORT_IWRAM + 0x7FFC))

#undef EWRAM_START
#undef IWRAM_START
#undef PLTT
#undef VRAM
#undef OAM
#define EWRAM_START PORT_EWRAM
#define IWRAM_START PORT_IWRAM
#define PLTT        (PORT_AGB2D + 0x1000)
#define VRAM        PORT_VRAM
#define OAM         (PORT_AGB2D + 0x2000)
#endif
