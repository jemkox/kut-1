/*
 * w1_gowin.c — the GW5A's SRAM over SSPI (w1_gowin.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_gowin.h"

#include <errno.h>

static int cmd(struct w1_gowin *g, uint8_t op)
{
	const uint8_t b[2] = {op, 0x00};
	int r = g->ops->idle_clocks(g->ops->ctx, 8);

	return r ? r : g->ops->xfer(g->ops->ctx, b, NULL, 2, false);
}

/* 4-byte instruction, then 32 bits back */
static int read32(struct w1_gowin *g, uint8_t op, uint32_t *v)
{
	uint8_t out[8] = {op, 0, 0, 0, 0, 0, 0, 0}, in[8];
	int r = g->ops->idle_clocks(g->ops->ctx, 8);

	if (r == 0) {
		r = g->ops->xfer(g->ops->ctx, out, in, 8, false);
	}
	if (r == 0) {
		*v = (uint32_t)in[4] << 24 | (uint32_t)in[5] << 16 | (uint32_t)in[6] << 8 | in[7];
	}
	return r;
}

int w1_gowin_status(struct w1_gowin *g, uint32_t *st)
{
	return read32(g, 0x41, st);
}

int w1_gowin_id(struct w1_gowin *g, uint32_t *id)
{
	return read32(g, 0x11, id);
}

int w1_gowin_begin(struct w1_gowin *g, const struct w1_gowin_ops *ops)
{
	static const uint8_t write_data = 0x3B;
	int r;

	g->ops = ops;
	if ((r = w1_gowin_id(g, &g->id)) || (r = w1_gowin_status(g, &g->status))) {
		return r;
	}
	if (g->status & W1_GW_ST_ERRORS) {
		if ((r = cmd(g, 0x3F))) {                    /* Reinit */
			return r;
		}
		ops->sleep_ms(ops->ctx, 1);
	} else if (g->status & W1_GW_ST_DONE_FINAL) {
		if ((r = cmd(g, 0x05))) {                    /* Erase SRAM */
			return r;
		}
		ops->sleep_ms(ops->ctx, 10);                 /* UG704: at least 10 ms */
	}
	if ((r = cmd(g, 0x12)) || (r = cmd(g, 0x15))) {     /* Init Address, Write Enable */
		return r;
	}
	if ((r = ops->idle_clocks(ops->ctx, 8))) {
		return r;
	}
	return ops->xfer(ops->ctx, &write_data, NULL, 1, true);
}

int w1_gowin_data(struct w1_gowin *g, const uint8_t *b, size_t n)
{
	return g->ops->xfer(g->ops->ctx, b, NULL, n, true);
}

int w1_gowin_end(struct w1_gowin *g, bool ok)
{
	int r = g->ops->xfer(g->ops->ctx, NULL, NULL, 0, false);     /* CS high */

	if (r) {
		return r;
	}
	return cmd(g, ok ? 0x3A : 0x3F);        /* Write Disable, or Reinit after a bad image */
}
