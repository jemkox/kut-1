/*
 * misc.c — the last small stand-ins of the PC port: the ROM header's two
 * fields, the GameCube link library and the BIOS multiboot call.
 * Written by the local Qwen 3.6 35B-A3B from a spec; reviewed.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>

/* ROM header game code placeholder for native PC build */
const uint8_t RomHeaderGameCode[4] = { 'B', 'P', 'E', 'E' };

/* ROM header software version placeholder for native PC build */
const uint8_t RomHeaderSoftwareVersion = 0;

/* GameCube multi-boot main stub; no GameCube hardware on PC */
void GameCubeMultiBoot_Main(void *p) { (void)p; }

/* GameCube multi-boot execute program stub; no GameCube hardware on PC */
void GameCubeMultiBoot_ExecuteProgram(void *p) { (void)p; }

/* GameCube multi-boot init stub; no GameCube hardware on PC */
void GameCubeMultiBoot_Init(void *p) { (void)p; }

/* GameCube multi-boot serial interrupt handler stub; no GameCube hardware on PC */
void GameCubeMultiBoot_HandleSerialInterrupt(void *p) { (void)p; }

/* GameCube multi-boot quit stub; no GameCube hardware on PC */
void GameCubeMultiBoot_Quit(void) { }

/* BIOS multiboot transfer stub; no target device on PC */
int MultiBoot(void *mp) { (void)mp; return 1; }
