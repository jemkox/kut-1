/*
 * devkit_game.h — games started from HOME's list on the sandbox (devkit_game.c).
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef DEVKIT_GAME_H
#define DEVKIT_GAME_H

#include <stdbool.h>
#include <stdint.h>
#include "w1_assets.h"

#define DEVKIT_SLOTS   2
#define DEVKIT_GAME_ID 0xBA1A7120u      /* + the slot */

/* the games in this chip's flash as assets for the list: how many (<= max) */
int devkit_game_init(struct w1_asset *a, int max);
/* a game from the list (its asset id); ignored while one runs */
void devkit_game_start(uint32_t id);
bool devkit_game_running(void);
/* the panel's touch (pixels) while a game runs */
void devkit_game_touch(bool down, int x, int y);
/* slot metadata for the launcher UI: returns true if id is a valid devkit slot */
bool devkit_game_meta(uint32_t id, bool *is_gb, bool *has_save);
/* print loaded devkit slots into the Zephyr shell */
int devkit_game_count(void);
bool devkit_game_info(int idx, uint32_t *id, const char **title, bool *is_gb, bool *has_save);

#endif
