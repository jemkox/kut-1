/*
 * games.h — the face's game list: swipe up for it, tap a game to play it,
 * swipe down to go back (games.c). LVGL's thread only.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef GAMES_H
#define GAMES_H

#include <stdbool.h>
#include <stdint.h>
#include <lvgl.h>

void games_build(lv_obj_t *scr);
/* read the assets index and show the list: the number of games, <0 if none */
int games_open(void);
void games_close(void);
bool games_shown(void);
/* the game under a tap at panel pixels x, y, or 0 */
uint32_t games_at(uint16_t x, uint16_t y);
/* BOOT_SELECT for it: 0, or <0 */
int games_start(uint32_t asset_id);

#endif
