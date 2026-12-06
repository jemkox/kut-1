/*
 * w1_gowin_jtag.c — the GW5A's SRAM over JTAG (w1_gowin_jtag.h).
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_gowin_jtag.h"

#define I_NOOP       0x02
#define I_ERASE_SRAM 0x05
#define I_XFER_DONE  0x09
#define I_READ_ID    0x11
#define I_INIT_ADDR  0x12
#define I_CFG_ENABLE 0x15
#define I_XFER_WRITE 0x17
#define I_CFG_DISABLE 0x3A
#define I_RELOAD     0x3C
#define I_STATUS     0x41

#define ST_ERRORS    0x0000001Au      /* bad command, timeout, second boot failed */
#define ST_ERASED    (1u << 5)
#define ST_EDIT_MODE (1u << 7)

/* from Run-Test/Idle: an instruction, back to Idle, and 6 clocks there */
static void ir(struct w1_gowin_jtag *g, uint8_t op)
{
	const struct w1_jtag_ops *o = g->ops;

	o->bit(o->ctx, 1, 0), o->bit(o->ctx, 1, 0);   /* Select-DR, Select-IR */
	o->bit(o->ctx, 0, 0), o->bit(o->ctx, 0, 0);   /* Capture-IR, Shift-IR */
	for (int i = 0; i < 8; i++) {
		o->bit(o->ctx, i == 7, (op >> i) & 1);
	}
	o->bit(o->ctx, 1, 0), o->bit(o->ctx, 0, 0);   /* Update-IR, Idle */
	o->clocks(o->ctx, 6);
}

static uint32_t dr32(struct w1_gowin_jtag *g, uint32_t v)
{
	const struct w1_jtag_ops *o = g->ops;
	uint32_t out = 0;

	o->bit(o->ctx, 1, 0), o->bit(o->ctx, 0, 0), o->bit(o->ctx, 0, 0);   /* to Shift-DR */
	for (int i = 0; i < 32; i++) {
		out |= (uint32_t)o->bit(o->ctx, i == 31, (v >> i) & 1) << i;
	}
	o->bit(o->ctx, 1, 0), o->bit(o->ctx, 0, 0);
	return out;
}

static void to_idle(struct w1_gowin_jtag *g)
{
	for (int i = 0; i < 6; i++) {
		g->ops->bit(g->ops->ctx, 1, 0);       /* Test-Logic-Reset */
	}
	g->ops->bit(g->ops->ctx, 0, 0);
}

uint32_t w1_gowin_jtag_status(struct w1_gowin_jtag *g)
{
	ir(g, I_STATUS);
	return g->status = dr32(g, 0xFFFFFFFFu);
}

uint32_t w1_gowin_jtag_id(struct w1_gowin_jtag *g, const struct w1_jtag_ops *ops)
{
	g->ops = ops;
	to_idle(g);
	ir(g, I_READ_ID);
	return dr32(g, 0);
}

static int poll(struct w1_gowin_jtag *g, uint32_t mask, uint32_t want)
{
	for (int i = 0; i < 20000; i++) {
		if ((w1_gowin_jtag_status(g) & mask) == want) {
			return 0;
		}
	}
	return -(int)mask;                    /* which wait timed out, for the log */
}

/* erased at least twice, until DONE reads clear (openFPGALoader: eraseSRAM) */
static int erase(struct w1_gowin_jtag *g)
{
	for (int pass = 0; pass < 6; pass++) {
		int e;

		ir(g, I_CFG_ENABLE);
		if ((e = poll(g, ST_EDIT_MODE, ST_EDIT_MODE))) {
			return e;
		}
		ir(g, I_ERASE_SRAM), ir(g, I_NOOP);
		if ((e = poll(g, ST_ERASED, ST_ERASED))) {
			return e;
		}
		ir(g, I_XFER_DONE), ir(g, I_NOOP);
		ir(g, I_CFG_DISABLE), ir(g, I_NOOP);
		if ((e = poll(g, ST_EDIT_MODE, 0)) != 0) {
			return e - 1000;
		}
		if (pass >= 1 && !(w1_gowin_jtag_status(g) & W1_GJ_ST_DONE)) {
			return 0;
		}
	}
	return -1;
}

/* After RELOAD (and the reinit) the GW5A tries its flash, then every read is
 * zero until the TAP is reset: measured on the devkit, where neither 100 ms
 * nor 10 M more Run-Test/Idle clocks brought it back, and a Test-Logic-Reset
 * did at once. */
static void idle_until_answer(struct w1_gowin_jtag *g, uint32_t n)
{
	g->ops->clocks(g->ops->ctx, n);
}

static int start(struct w1_gowin_jtag *g, const struct w1_jtag_ops *ops)
{
	g->ops = ops;
	g->pending = false;
	to_idle(g);
	/* no RELOAD first: openFPGALoader's source keeps one but marks it "no more
	 * required", and the build here (2026-10) loads without it; after it a
	 * cold, empty-flash GW5A read all zeros until a TAP reset */
	if (w1_gowin_jtag_status(g) & ST_ERRORS) {    /* after a timeout or a bad command */
		ir(g, I_CFG_ENABLE), ir(g, 0x3F), ir(g, I_CFG_DISABLE), ir(g, I_NOOP);
		ir(g, I_READ_ID), ir(g, I_NOOP);
		idle_until_answer(g, 1000);
	}
	return erase(g);
}

int w1_gowin_jtag_erase(struct w1_gowin_jtag *g, const struct w1_jtag_ops *ops)
{
	return start(g, ops);
}

int w1_gowin_jtag_begin(struct w1_gowin_jtag *g, const struct w1_jtag_ops *ops)
{
	const struct w1_jtag_ops *o = ops;

	if (start(g, ops)) {
		return -1;
	}
	ir(g, I_CFG_ENABLE), ir(g, I_INIT_ADDR), ir(g, I_XFER_WRITE);
	o->bit(o->ctx, 1, 0), o->bit(o->ctx, 0, 0), o->bit(o->ctx, 0, 0);   /* to Shift-DR */
	return 0;
}

/* the last byte of everything so far is held back: its last bit leaves Shift-DR */
void w1_gowin_jtag_data(struct w1_gowin_jtag *g, const uint8_t *b, size_t n)
{
	if (n == 0) {
		return;
	}
	if (g->pending) {
		g->ops->shift(g->ops->ctx, &g->last, 1);
	}
	g->ops->shift(g->ops->ctx, b, n - 1);
	g->last = b[n - 1];
	g->pending = true;
}

int w1_gowin_jtag_end(struct w1_gowin_jtag *g, uint32_t checksum)
{
	const struct w1_jtag_ops *o = g->ops;

	if (g->pending) {
		for (int b = 7; b >= 0; b--) {
			o->bit(o->ctx, b == 0, (g->last >> b) & 1);
		}
		g->pending = false;
	}
	o->bit(o->ctx, 1, 0), o->bit(o->ctx, 0, 0);   /* Update-DR, Idle */
	ir(g, 0x0A);
	dr32(g, checksum);
	ir(g, 0x08);
	ir(g, I_CFG_DISABLE), ir(g, I_NOOP);
	g->ops->clocks(g->ops->ctx, 2500);           /* the wake-up runs on TCK too */
	return (w1_gowin_jtag_status(g) & W1_GJ_ST_DONE) ? 0 : -1;
}

void w1_gowin_jtag_ir(struct w1_gowin_jtag *g, uint8_t op)
{
	ir(g, op);
}
