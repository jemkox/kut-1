/*
 * w1_gowin.h — loading the GW5A's SRAM over SSPI from the ESP32, the
 * sequence of Gowin's UG704 (1.0.9E, section 3.5: Table 3-10 and Figure
 * 3-28): clocks with CS high, Read Status, Reinit after an error or Erase
 * SRAM if the FPGA is already configured, Init Address, Write Enable,
 * Write Data (3Bh and the bitstream, CS held low), Write Disable.
 *
 * UG704 is the 138K / 75K guide; Gowin moved the 25K's out of it in 2023.
 * The SSPI command set is the Arora V family's and is assumed to hold for
 * the GW5A-25: check it on the devkit before the watch board.
 * Plain C over one SPI callback; tests/esp32/test_gowin.c runs it against
 * a model of the configuration port.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_GOWIN_H
#define W1_GOWIN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* status register bits (UG704 Table 5-1) */
#define W1_GW_ST_ERRORS     0x0000000Fu   /* CRC, bad command, ID verify, timeout */
#define W1_GW_ST_EDIT_MODE  (1u << 7)
#define W1_GW_ST_DONE_FINAL (1u << 13)    /* configured and woken up */
#define W1_GW_ST_SSPI_MODE  (1u << 17)

struct w1_gowin_ops {
	void *ctx;
	/* one transaction with SSPI_CS_N low: out n bytes, the n bytes clocked
	 * in at the same time into in (may be NULL); hold = keep CS low after
	 * it (the bitstream goes in pieces). 0 or <0 */
	int (*xfer)(void *ctx, const uint8_t *out, uint8_t *in, size_t n, bool hold);
	/* n clocks with CS high (UG704: "more than two" before an instruction) */
	int (*idle_clocks)(void *ctx, unsigned n);
	void (*sleep_ms)(void *ctx, uint32_t ms);
};

struct w1_gowin {
	const struct w1_gowin_ops *ops;
	uint32_t id, status;           /* read at begin, for the log */
};

/* up to Write Enable and the 3Bh of Write Data, CS left low: then
 * w1_gowin_data() for the bitstream and w1_gowin_end(). 0 or <0 */
int w1_gowin_begin(struct w1_gowin *g, const struct w1_gowin_ops *ops);
int w1_gowin_data(struct w1_gowin *g, const uint8_t *b, size_t n);
/* CS high, Write Disable; ok = false: the bitstream was bad, so only CS
 * high and Reinit (nothing wakes) */
int w1_gowin_end(struct w1_gowin *g, bool ok);
int w1_gowin_status(struct w1_gowin *g, uint32_t *st);
int w1_gowin_id(struct w1_gowin *g, uint32_t *id);

#endif
