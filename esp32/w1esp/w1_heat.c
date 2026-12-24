/*
 * w1_heat.c — the watch is too hot (w1_heat.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_heat.h"

static uint8_t count(uint8_t n, bool on)
{
	return on ? (uint8_t)(n < UINT8_MAX ? n + 1 : n) : 0;
}

enum w1_heat_state w1_heat_update(struct w1_heat *h, const struct w1_heat_in *in)
{
	bool cell_hot, hot, cool, crit;

	if (!in->have_die && !in->have_skin) {
		return h->state;                /* nothing known: as it was */
	}
	cell_hot = in->cell_out && (in->have_die ? in->die_mc >= W1_HEAT_DIE_WARM_MC
						 : in->skin_mc >= W1_HEAT_SKIN_WARM_MC);
	crit = in->have_die && in->die_mc >= W1_HEAT_DIE_CRIT_MC;
	hot = cell_hot || (in->have_die && in->die_mc >= W1_HEAT_DIE_HOT_MC) ||
	      (in->have_skin && in->skin_mc >= W1_HEAT_SKIN_HOT_MC);
	cool = !cell_hot && (!in->have_die || in->die_mc < W1_HEAT_DIE_OK_MC) &&
	       (!in->have_skin || in->skin_mc < W1_HEAT_SKIN_OK_MC);
	h->n_crit = count(h->n_crit, crit);
	h->n_hot = count(h->n_hot, hot);
	h->n_cool = count(h->n_cool, cool);

	if (h->n_crit >= W1_HEAT_N_CRIT) {
		h->state = W1_HEAT_CRIT;
	} else if (h->state == W1_HEAT_CRIT && in->have_die && in->die_mc < W1_HEAT_DIE_CRIT_OK) {
		h->state = W1_HEAT_HOT;
	} else if (h->state == W1_HEAT_OK && h->n_hot >= W1_HEAT_N) {
		h->state = W1_HEAT_HOT;
	}
	if (h->state == W1_HEAT_HOT && h->n_cool >= W1_HEAT_N) {
		h->state = W1_HEAT_OK;
	}
	return h->state;
}
