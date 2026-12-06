/*
 * w1_gowin_jtag.h — loading the GW5A's SRAM over JTAG from the ESP32, on the
 * four balls the MG121 shares between JTAG and SSPI (contract §8, D-4). The
 * sequence is openFPGALoader's for the GW5A (src/gowin.cpp: programSRAM,
 * eraseSRAM, writeSRAM): RELOAD, recovery after a timeout, the SRAM erased
 * twice, CONFIG_ENABLE, INIT_ADDR, XFER_WRITE with the bitstream in Shift-DR,
 * the .fs header's checksum between 0Ah and 08h, CONFIG_DISABLE.
 *
 * The devkit's way in (its module ties SSPI_WPN to the oscillator, so SSPI
 * never answers there: docs/watch1/BRINGUP.md step 10) and the watch's
 * fallback if SSPI fails. Plain C over pin callbacks.
 * SPDX-License-Identifier: Apache-2.0
 */
#ifndef W1_GOWIN_JTAG_H
#define W1_GOWIN_JTAG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define W1_GJ_ID_GW5A_25  0x0001281Bu
#define W1_GJ_ST_DONE     (1u << 13)

struct w1_jtag_ops {
	void *ctx;
	/* one TCK cycle: TMS and TDI set while TCK is low, TDO read before
	 * the rising edge; returns TDO */
	int (*bit)(void *ctx, int tms, int tdi);
	/* n bytes in Shift-DR, each MSB first, TMS low throughout (the last bit,
	 * which leaves Shift-DR, goes through bit()); the hot loop, so the HAL
	 * may write its GPIO registers directly */
	void (*shift)(void *ctx, const uint8_t *b, size_t n);
	/* n TCK cycles with TMS low (Run-Test/Idle) */
	void (*clocks)(void *ctx, uint32_t n);
	/* a real wait: after RELOAD the FPGA spends ~32 ms trying its flash
	 * (MSPI) and reads all zeros meanwhile; clock counts alone are too short
	 * when the clock is fast (may be NULL: no wait) */
	void (*sleep_ms)(void *ctx, uint32_t ms);
};

struct w1_gowin_jtag {
	const struct w1_jtag_ops *ops;
	uint32_t status;              /* the last status read */
	bool pending;                 /* a last byte held back for the exit bit */
	uint8_t last;
};

/* to Run-Test/Idle; the device's ID (0001281Bh for the GW5A-25) */
uint32_t w1_gowin_jtag_id(struct w1_gowin_jtag *g, const struct w1_jtag_ops *ops);
uint32_t w1_gowin_jtag_status(struct w1_gowin_jtag *g);
/* RELOAD, the erase, and up to the bitstream's Shift-DR. 0 or <0 */
int w1_gowin_jtag_begin(struct w1_gowin_jtag *g, const struct w1_jtag_ops *ops);
/* the bitstream in pieces, in order (the .fs bits as bytes, MSB first) */
void w1_gowin_jtag_data(struct w1_gowin_jtag *g, const uint8_t *b, size_t n);
/* the checksum (the .fs header's) and CONFIG_DISABLE; 0 once DONE is set */
int w1_gowin_jtag_end(struct w1_gowin_jtag *g, uint32_t checksum);
/* an instruction from Run-Test/Idle (for diagnostics) */
void w1_gowin_jtag_ir(struct w1_gowin_jtag *g, uint8_t op);
/* the SRAM erased: the FPGA holds no design (the devkit's "off"). 0 or <0 */
int w1_gowin_jtag_erase(struct w1_gowin_jtag *g, const struct w1_jtag_ops *ops);

#endif
