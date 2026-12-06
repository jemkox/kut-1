/*
 * art.h — a little something on W1 Clock's face (art.c), brought up by a
 * long press in its middle, for four seconds.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef ART_H
#define ART_H

#include <stdbool.h>
#include <lvgl.h>

/* builds the (hidden) layer on the screen */
void art_build(lv_obj_t *scr);
void art_show(bool on);

#endif
