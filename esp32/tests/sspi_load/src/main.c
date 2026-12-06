/*
 * main.c — sspi_load: the ESP32 loads the GW5A over SSPI on the sandbox
 * (contract §8 step 5, D-4). The watch's sequence (w1esp/w1_gowin.c) over
 * SPI2 on IO1 / IO39 / IO6 with IO18 as SSPI_CS_N (app.overlay), and a test
 * bitstream kept in this chip's flash (tools/fs2bin.py; blink by default).
 *
 * Shell, on the board's USB-C port:
 *   sspi id          Read ID (11h): 0001281B is the GW5A-25
 *   sspi status      Read Status (41h), the bits UG704 names
 *   sspi load        the whole sequence and the bitstream, timed
 *   sspi clk HZ      the SPI clock (default 10 MHz; jumper wires)
 *   sspi pins        which wires touch (the Dock's pull resistors)
 *   sspi jtag        the ID over JTAG on the same four wires
 *   sspi jload       load the bitstream over JTAG on the same wires
 *   sspi release     let go of them, for the Dock's own debugger
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdlib.h>
#include <string.h>

#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/spi.h>
#include <zephyr/kernel.h>
#include <zephyr/shell/shell.h>

#include "w1_gowin.h"

static const uint8_t bitstream[] = {
#include "bitstream.inc"
};

static const struct device *const spi = DEVICE_DT_GET(DT_NODELABEL(spi2));
static const struct gpio_dt_spec cs = GPIO_DT_SPEC_GET(DT_PATH(zephyr_user), cs_gpios);
static struct spi_config cfg = {
	.frequency = 10000000,
	.operation = SPI_WORD_SET(8) | SPI_TRANSFER_MSB | SPI_OP_MODE_MASTER,
};

/* CS by hand: low for a transaction (and kept low with hold), high after */
static int g_xfer(void *c, const uint8_t *out, uint8_t *in, size_t n, bool hold)
{
	struct spi_buf tb = {.buf = (void *)out, .len = n}, rb = {.buf = in, .len = n};
	struct spi_buf_set ts = {&tb, 1}, rs = {&rb, 1};
	int r = 0;

	ARG_UNUSED(c);
	if (n) {
		gpio_pin_set_dt(&cs, 1);
		r = spi_transceive(spi, &cfg, out ? &ts : NULL, in ? &rs : NULL);
	}
	if (!hold) {
		gpio_pin_set_dt(&cs, 0);
	}
	return r;
}

static int g_idle(void *c, unsigned n)
{
	static const uint8_t ones[4] = {0xFF, 0xFF, 0xFF, 0xFF};
	struct spi_buf tb = {.buf = (void *)ones, .len = MIN((n + 7) / 8, sizeof(ones))};
	struct spi_buf_set ts = {&tb, 1};

	ARG_UNUSED(c);
	gpio_pin_set_dt(&cs, 0);
	return spi_write(spi, &cfg, &ts);
}

static void g_sleep(void *c, uint32_t ms)
{
	ARG_UNUSED(c);
	k_msleep(ms);
}

static const struct w1_gowin_ops ops = {NULL, g_xfer, g_idle, g_sleep};

static void status_bits(const struct shell *sh, uint32_t st)
{
	shell_print(sh, "status %08x:%s%s%s%s", st, st & W1_GW_ST_ERRORS ? " ERRORS" : "",
		    st & W1_GW_ST_EDIT_MODE ? " edit-mode" : "",
		    st & W1_GW_ST_DONE_FINAL ? " DONE" : " not-done",
		    st & W1_GW_ST_SSPI_MODE ? " sspi-mode" : "");
}

static int cmd_id(const struct shell *sh, size_t argc, char **argv)
{
	struct w1_gowin g = {.ops = &ops};
	uint32_t id = 0;
	int r = w1_gowin_id(&g, &id);

	shell_print(sh, "id %08x%s (%d)", id, id == 0x0001281Bu ? ": GW5A-25" : "", r);
	return r;
}

static int cmd_status(const struct shell *sh, size_t argc, char **argv)
{
	struct w1_gowin g = {.ops = &ops};
	uint32_t st = 0;
	int r = w1_gowin_status(&g, &st);

	status_bits(sh, st);
	return r;
}

static int cmd_load(const struct shell *sh, size_t argc, char **argv)
{
	struct w1_gowin g;
	uint32_t st = 0, t0 = k_uptime_get_32();
	int e = w1_gowin_begin(&g, &ops);

	shell_print(sh, "before: id %08x", g.id);
	status_bits(sh, g.status);
	for (size_t off = 0; e == 0 && off < sizeof(bitstream); off += 4096) {
		e = w1_gowin_data(&g, bitstream + off, MIN(sizeof(bitstream) - off, 4096u));
	}
	if (e == 0) {
		e = w1_gowin_end(&g, true);
	}
	k_msleep(5);
	w1_gowin_status(&g, &st);
	shell_print(sh, "%u bytes in %u ms (%d)", (unsigned)sizeof(bitstream), k_uptime_get_32() - t0, e);
	status_bits(sh, st);
	return e;
}

/* ---- wiring checks: the same four lines as plain GPIOs (SPI2 is not used
 * again until a reset). On the Dock, TDO has 6.1 k to GND (R11 + R10, through
 * BL616_BOOT) and TCK 5.1 k (R9): with this chip's ~45 k pull-up on, a wire
 * that touches reads 0, one that doesn't reads 1. ---- */
#define P_TCK 1
#define P_TDO 6
#define P_TDI 39
#define P_TMS 18

static const struct device *const gpio0 = DEVICE_DT_GET(DT_NODELABEL(gpio0));
static const struct device *const gpio1 = DEVICE_DT_GET(DT_NODELABEL(gpio1));

static const struct device *port(int pin)
{
	return pin < 32 ? gpio0 : gpio1;
}

static void pin_cfg(int pin, gpio_flags_t f)
{
	gpio_pin_configure(port(pin), pin % 32, f);
}

static void pin_set(int pin, int v)
{
	gpio_pin_set_raw(port(pin), pin % 32, v);
}

static int pin_get(int pin)
{
	return gpio_pin_get_raw(port(pin), pin % 32);
}

static int cmd_pins(const struct shell *sh, size_t argc, char **argv)
{
	static const struct {
		int pin;
		const char *name;
	} p[] = {{P_TCK, "IO1  -> TCK"}, {P_TDO, "IO6  <- TDO"}, {P_TDI, "IO39 -> TDI"}, {P_TMS, "IO18 -> TMS"}};

	for (size_t i = 0; i < ARRAY_SIZE(p); i++) {
		int up, down;

		pin_cfg(p[i].pin, GPIO_INPUT | GPIO_PULL_UP);
		k_msleep(2);
		up = pin_get(p[i].pin);
		pin_cfg(p[i].pin, GPIO_INPUT | GPIO_PULL_DOWN);
		k_msleep(2);
		down = pin_get(p[i].pin);
		shell_print(sh, "%s: pull-up reads %d, pull-down reads %d: %s", p[i].name, up, down,
			    up == 0 ? "held low by the Dock (connected)" :
			    down == 1 ? "held high by the Dock (connected)" : "floating (no contact, or no pull there)");
	}
	return 0;
}

/* JTAG by hand on the same balls: TMS / TDI set while TCK is low, TDO
 * sampled before the rising edge */
static int jtag_bit(int tms, int tdi)
{
	int tdo;

	pin_set(P_TMS, tms);
	pin_set(P_TDI, tdi);
	k_busy_wait(2);
	tdo = pin_get(P_TDO);
	pin_set(P_TCK, 1);
	k_busy_wait(2);
	pin_set(P_TCK, 0);
	return tdo;
}

static uint32_t jtag_shift(uint32_t v, int n)
{
	uint32_t out = 0;

	for (int i = 0; i < n; i++) {
		out |= (uint32_t)jtag_bit(i == n - 1, (v >> i) & 1) << i;   /* the last bit leaves Shift */
	}
	jtag_bit(1, 0);           /* Update */
	jtag_bit(0, 0);           /* Run-Test/Idle */
	return out;
}

static int cmd_jtag(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t a, b, st;

	pin_cfg(P_TCK, GPIO_OUTPUT_LOW);
	pin_cfg(P_TMS, GPIO_OUTPUT_HIGH);
	pin_cfg(P_TDI, GPIO_OUTPUT_LOW);
	pin_cfg(P_TDO, GPIO_INPUT | GPIO_PULL_UP);
	for (int i = 0; i < 6; i++) {
		jtag_bit(1, 0);   /* Test-Logic-Reset */
	}
	jtag_bit(0, 0);                       /* Idle */
	jtag_bit(1, 0), jtag_bit(0, 0), jtag_bit(0, 0);       /* Select-DR, Capture, Shift */
	a = jtag_shift(0, 32);                /* the DR after reset (IDCODE on most parts) */
	jtag_bit(1, 0), jtag_bit(1, 0), jtag_bit(0, 0), jtag_bit(0, 0);   /* Select-DR, -IR, Capture, Shift */
	jtag_shift(0x11, 8);                  /* Gowin's READ_ID (11h) */
	jtag_bit(1, 0), jtag_bit(0, 0), jtag_bit(0, 0);
	b = jtag_shift(0, 32);
	jtag_bit(1, 0), jtag_bit(1, 0), jtag_bit(0, 0), jtag_bit(0, 0);
	jtag_shift(0x41, 8);                  /* READ_STATUS (41h) */
	jtag_bit(1, 0), jtag_bit(0, 0), jtag_bit(0, 0);
	st = jtag_shift(0, 32);
	shell_print(sh, "JTAG: status %08x (bits: 0-3 errors, 7 edit mode, 12 memory erase?,"
		    " 13 done, 15 mspi-related, 17 sspi mode, 20 ready)", st);
	shell_print(sh, "JTAG: DR after reset %08x, READ_ID %08x%s", a, b,
		    (a == 0x0001281Bu || b == 0x0001281Bu) ? ": GW5A-25, the wiring is right" : "");
	shell_print(sh, "(SPI is off on these pins until a reset: kernel reboot cold)");
	return 0;
}

/* Read ID over SSPI by hand (TCK = clock, TMS = CS, TDI = data in,
 * TDO = data out), slow, sampling both edges: rules out SPI2's routing */
static int cmd_bbid(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t rise = 0, fall = 0;
	const uint8_t cmd[4] = {0x11, 0, 0, 0};

	pin_cfg(P_TCK, GPIO_OUTPUT_LOW);
	pin_cfg(P_TMS, GPIO_OUTPUT_HIGH);
	pin_cfg(P_TDI, GPIO_OUTPUT_HIGH);
	pin_cfg(P_TDO, GPIO_INPUT);
	for (int i = 0; i < 16; i++) {                  /* clocks with CS high */
		pin_set(P_TCK, 1), k_busy_wait(5), pin_set(P_TCK, 0), k_busy_wait(5);
	}
	pin_set(P_TMS, 0);                              /* CS low */
	k_busy_wait(5);
	for (int i = 0; i < 64; i++) {
		int bit = i < 32 ? (cmd[i / 8] >> (7 - i % 8)) & 1 : 0;

		pin_set(P_TDI, bit);
		k_busy_wait(5);
		pin_set(P_TCK, 1);
		k_busy_wait(3);
		if (i >= 32) {
			rise = rise << 1 | pin_get(P_TDO);
		}
		k_busy_wait(2);
		pin_set(P_TCK, 0);
		k_busy_wait(3);
		if (i >= 31 && i < 63) {
			fall = fall << 1 | pin_get(P_TDO);
		}
	}
	pin_set(P_TMS, 1);
	shell_print(sh, "SSPI by hand: ID sampled at the rising edge %08x, at the falling edge %08x", rise, fall);
	return 0;
}

/* ---- loading over JTAG on the same four balls: openFPGALoader's GW5A SRAM
 * sequence (src/gowin.cpp: programSRAM, eraseSRAM, writeSRAM), clocked by
 * hand. The watch's fallback if SSPI fails, and the devkit's only way,
 * since the module ties SSPI_WPN to its oscillator. ---- */
#ifndef W1_SSPI_SUM
#define W1_SSPI_SUM 0
#endif

static void j_clocks(uint32_t n)
{
	pin_set(P_TMS, 0);
	while (n--) {
		pin_set(P_TCK, 1);
		pin_set(P_TCK, 0);
	}
}

static int j_bit(int tms, int tdi)
{
	int tdo;

	pin_set(P_TMS, tms);
	pin_set(P_TDI, tdi);
	tdo = pin_get(P_TDO);
	pin_set(P_TCK, 1);
	pin_set(P_TCK, 0);
	return tdo;
}

/* from Run-Test/Idle: an instruction, then back to Idle and 6 clocks there */
static void j_ir(uint8_t op)
{
	j_bit(1, 0), j_bit(1, 0), j_bit(0, 0), j_bit(0, 0);  /* Select-DR, -IR, Capture-IR, Shift-IR */
	for (int i = 0; i < 8; i++) {
		j_bit(i == 7, (op >> i) & 1);
	}
	j_bit(1, 0), j_bit(0, 0);                             /* Update-IR, Idle */
	j_clocks(6);
}

static uint32_t j_dr32(uint32_t v)
{
	uint32_t out = 0;

	j_bit(1, 0), j_bit(0, 0), j_bit(0, 0);               /* Select-DR, Capture, Shift */
	for (int i = 0; i < 32; i++) {
		out |= (uint32_t)j_bit(i == 31, (v >> i) & 1) << i;
	}
	j_bit(1, 0), j_bit(0, 0);
	return out;
}

static uint32_t j_status(void)
{
	j_ir(0x41);
	return j_dr32(0xFFFFFFFF);
}

static bool j_poll(uint32_t mask, uint32_t want, const struct shell *sh, const char *what)
{
	for (int i = 0; i < 100000; i++) {
		if ((j_status() & mask) == want) {
			return true;
		}
	}
	shell_print(sh, "timed out waiting for %s (status %08x)", what, j_status());
	return false;
}

static int cmd_jload(const struct shell *sh, size_t argc, char **argv)
{
	uint32_t st, t0 = k_uptime_get_32();

	pin_cfg(P_TCK, GPIO_OUTPUT_LOW);
	pin_cfg(P_TMS, GPIO_OUTPUT_HIGH);
	pin_cfg(P_TDI, GPIO_OUTPUT_LOW);
	pin_cfg(P_TDO, GPIO_INPUT);
	for (int i = 0; i < 6; i++) {
		j_bit(1, 0);                                  /* Test-Logic-Reset */
	}
	j_bit(0, 0);                                          /* Idle */
	j_ir(0x3C), j_ir(0x02);                               /* RELOAD, NOOP */
	j_clocks(1000000);
	st = j_status();
	shell_print(sh, "start: status %08x", st);
	if (st & (0x8 | 0x10 | 0x2)) {                        /* timeout, 2nd boot failed, bad command */
		j_ir(0x15), j_ir(0x3F), j_ir(0x3A), j_ir(0x02), j_ir(0x11), j_ir(0x02);
		j_clocks(1000);
	}
	for (int pass = 0;; pass++) {                         /* erase SRAM, at least twice */
		j_ir(0x15);                                   /* CONFIG_ENABLE */
		if (!j_poll(0x80, 0x80, sh, "edit mode")) {
			return -1;
		}
		j_ir(0x05), j_ir(0x02);                       /* ERASE_SRAM, NOOP */
		if (!j_poll(0x20, 0x20, sh, "memory erase")) {
			return -1;
		}
		j_ir(0x09), j_ir(0x02);                       /* XFER_DONE, NOOP */
		j_ir(0x3A), j_ir(0x02);                       /* CONFIG_DISABLE, NOOP */
		if (!j_poll(0x80, 0, sh, "edit mode off")) {
			return -1;
		}
		st = j_status();
		if (pass >= 1 && !(st & 0x2000)) {
			break;
		}
		if (pass > 4) {
			shell_print(sh, "SRAM erase did not clear DONE (status %08x)", st);
			return -1;
		}
	}
	shell_print(sh, "erased: status %08x (%u ms)", st, k_uptime_get_32() - t0);
	j_ir(0x15), j_ir(0x12), j_ir(0x17);                   /* CONFIG_ENABLE, INIT_ADDR, XFER_WRITE */
	j_bit(1, 0), j_bit(0, 0), j_bit(0, 0);               /* Shift-DR */
	for (size_t i = 0; i < sizeof(bitstream); i++) {     /* the .fs bits in order: MSB of each byte first */
		for (int b = 7; b >= 0; b--) {
			j_bit(i == sizeof(bitstream) - 1 && b == 0, (bitstream[i] >> b) & 1);
		}
	}
	j_bit(1, 0), j_bit(0, 0);                             /* Update-DR, Idle */
	j_ir(0x0A);
	j_dr32(W1_SSPI_SUM);                                  /* the .fs header's checksum */
	j_ir(0x08);
	j_ir(0x3A), j_ir(0x02);                               /* CONFIG_DISABLE, NOOP */
	st = j_status();
	shell_print(sh, "%u bytes over JTAG in %u ms: status %08x, %s", (unsigned)sizeof(bitstream),
		    k_uptime_get_32() - t0, st, st & 0x2000 ? "DONE: the FPGA runs it" : "not done");
	return st & 0x2000 ? 0 : -1;
}

/* all four lines let go (inputs, no pull), so the Dock's BL616 can drive
 * them again (J7 EN off GND); SPI2 comes back with a reset */
static int cmd_release(const struct shell *sh, size_t argc, char **argv)
{
	pin_cfg(P_TCK, GPIO_INPUT);
	pin_cfg(P_TDO, GPIO_INPUT);
	pin_cfg(P_TDI, GPIO_INPUT);
	pin_cfg(P_TMS, GPIO_INPUT);
	shell_print(sh, "IO1, IO6, IO39, IO18 are inputs: the Dock's debugger can use J7");
	return 0;
}

static int cmd_clk(const struct shell *sh, size_t argc, char **argv)
{
	cfg.frequency = strtoul(argv[1], NULL, 0);
	shell_print(sh, "SPI clock %u Hz", cfg.frequency);
	return 0;
}

SHELL_STATIC_SUBCMD_SET_CREATE(sspi_cmds,
	SHELL_CMD(id, NULL, "Read ID", cmd_id),
	SHELL_CMD(status, NULL, "Read Status", cmd_status),
	SHELL_CMD(load, NULL, "load the built-in bitstream", cmd_load),
	SHELL_CMD_ARG(clk, NULL, "SPI clock in Hz", cmd_clk, 2, 0),
	SHELL_CMD(pins, NULL, "which wires touch (the Dock's pull resistors)", cmd_pins),
	SHELL_CMD(jtag, NULL, "the ID over JTAG on the same wires", cmd_jtag),
	SHELL_CMD(bbid, NULL, "Read ID over SSPI by hand, slowly", cmd_bbid),
	SHELL_CMD(jload, NULL, "load the built-in bitstream over JTAG (openFPGALoader's GW5A sequence)", cmd_jload),
	SHELL_CMD(release, NULL, "let go of the four lines (for the Dock's debugger)", cmd_release),
	SHELL_SUBCMD_SET_END);
SHELL_CMD_REGISTER(sspi, &sspi_cmds, "the GW5A's SSPI", NULL);

int main(void)
{
	gpio_pin_configure_dt(&cs, GPIO_OUTPUT_INACTIVE);
	printk("sspi_load: %u-byte bitstream; wiring in app.overlay; try: sspi id\n",
	       (unsigned)sizeof(bitstream));
	return 0;
}
