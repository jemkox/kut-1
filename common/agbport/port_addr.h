/*
 * port_addr.h — where the port layer finds the GBA's memory: at the GBA's own
 * addresses on the PC (port_hw.c maps them there), moved on w1_soc's Gen 3
 * image (PORT_RV, rv/include/port_rv_map.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PORT_ADDR_H
#define PORT_ADDR_H
#ifdef PORT_RV
#include "port_rv_map.h"
#define PA_EWRAM   PORT_EWRAM
#define PA_IWRAM   PORT_IWRAM
#define PA_DISP    PORT_AGB2D              /* the display registers, 0x00-0x57 */
#define PA_IO      PORT_IO                 /* every other I/O register, by its GBA offset */
#define PA_PLTT    (PORT_AGB2D + 0x1000)
#define PA_VRAM    PORT_VRAM
#define PA_OAM     (PORT_AGB2D + 0x2000)
#else
#define PA_EWRAM   0x02000000
#define PA_IWRAM   0x03000000
#define PA_DISP    0x04000000
#define PA_IO      0x04000000
#define PA_PLTT    0x05000000
#define PA_VRAM    0x06000000
#define PA_OAM     0x07000000
#endif
#endif
