/*
 * port_rv_map.h — where the GBA's memory lives in the RV32 build on w1_soc's
 * Gen 3 image (docs/watch1/POKEMON.md, step 3). The FPGA build has no MMU,
 * so the game's addresses are moved here, at compile time.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef PORT_RV_MAP_H
#define PORT_RV_MAP_H

#define PORT_AGB2D      0x11000000   /* AGB2D: display registers +0, palette +0x1000, OAM +0x2000, control +0x3000 */
#define PORT_VRAM       0x81000000   /* AGB_VRAM, in RAM (w1_soc's default) */
#define PORT_EWRAM      0x81100000   /* 256 KB; the game's ewram_data is linked here */
#define PORT_IWRAM      0x81140000   /* 32 KB, right after: "below IWRAM_END" stays true for EWRAM */
#define PORT_IO         0x81148000   /* the GBA's other I/O registers (0x60 and up), plain RAM run by the port */
#define PORT_IO_SIZE    0x400

#endif
