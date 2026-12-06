/*
 * test_gowin.c — the ESP32's SSPI loader (esp32/w1esp/w1_gowin.c) against a
 * model of the GW5A's configuration port as UG704 describes it: clocks with
 * CS high before each instruction, Read ID / Status, Reinit, Erase SRAM
 * (10 ms) only when configured, Init Address and Write Enable before Write
 * Data, the bitstream received whole, Write Disable to wake up. Part of
 * `make esp_host_test`.
 * SPDX-License-Identifier: Apache-2.0
 */
#include "w1_gowin.h"

#include <stdio.h>
#include <string.h>

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

#define GW5A_25_ID 0x0001281Bu

static struct {
	bool configured, error, enabled, addr_init, writing, woke;
	unsigned idle;              /* clocks with CS high since the last instruction */
	uint32_t erase_at, now;
	int violations;
	uint8_t inst[8];
	size_t n_inst;
	uint8_t data[4096];
	size_t n_data;
	char log[256];
} M;

static void note(const char *s)
{
	strncat(M.log, s, sizeof(M.log) - strlen(M.log) - 1);
}

static void bad(const char *why)
{
	M.violations++;
	printf("  violation: %s\n", why);
}

static int idle(void *c, unsigned n)
{
	(void)c;
	M.idle += n;
	return 0;
}

static void sl(void *c, uint32_t ms)
{
	(void)c;
	M.now += ms;
}

static uint32_t status(void)
{
	return (M.error ? 0x2u : 0) | (M.configured ? W1_GW_ST_DONE_FINAL : 0) |
	       (M.enabled ? W1_GW_ST_EDIT_MODE : 0) | W1_GW_ST_SSPI_MODE;
}

/* the end of one CS-low stretch */
static void finish(void)
{
	uint8_t op = M.inst[0];

	if (M.writing) {
		M.writing = false;
		note("data ");
		return;
	}
	if (M.n_inst == 0) {
		return;
	}
	if (op != 0x3B && M.idle < 3) {
		bad("instruction without clocks with CS high before it");
	}
	switch (op) {
	case 0x11: note("id "); break;
	case 0x41: note("status "); break;
	case 0x3F: note("reinit "); M.error = false; M.enabled = false; break;
	case 0x05:
		note("erase ");
		if (!M.configured) {
			bad("erase of an unconfigured FPGA");
		}
		M.configured = false;
		M.erase_at = M.now;
		break;
	case 0x12: note("addr "); M.addr_init = true; break;
	case 0x15:
		note("enable ");
		if (M.configured) {
			bad("write enable while still configured");
		}
		if (M.erase_at && M.now - M.erase_at < 10) {
			bad("less than 10 ms after Erase SRAM");
		}
		M.enabled = true;
		break;
	case 0x3A:
		note("disable ");
		if (!M.enabled || M.n_data == 0) {
			bad("write disable without data");
		} else {
			M.configured = M.woke = true;
		}
		M.enabled = false;
		break;
	default: bad("unknown instruction"); break;
	}
	if (op != 0x41 && op != 0x11 && M.n_inst != 2) {
		bad("instruction not two bytes");
	}
}

static int xfer(void *c, const uint8_t *out, uint8_t *in, size_t n, bool hold)
{
	(void)c;
	for (size_t i = 0; i < n; i++) {
		uint8_t b = out ? out[i] : 0;

		if (M.writing) {
			if (M.n_data < sizeof(M.data)) {
				M.data[M.n_data++] = b;
			}
			continue;
		}
		if (M.n_inst < sizeof(M.inst)) {
			M.inst[M.n_inst] = b;
		}
		M.n_inst++;
		if (M.n_inst == 1 && b == 0x3B) {
			if (!M.enabled || !M.addr_init) {
				bad("write data before init address and write enable");
			}
			if (M.idle < 3) {
				bad("instruction without clocks with CS high before it");
			}
			M.writing = true;
			M.n_data = 0;
		}
		if (in && M.n_inst > 4) {        /* 32 bits after a 4-byte read instruction */
			uint32_t v = M.inst[0] == 0x11 ? GW5A_25_ID : status();

			in[i] = (uint8_t)(v >> (8 * (7 - (M.n_inst - 1))));
		} else if (in) {
			in[i] = 0xFF;
		}
	}
	if (!hold) {
		finish();
		M.n_inst = 0;
		M.idle = 0;
	}
	return 0;
}

static const struct w1_gowin_ops ops = {NULL, xfer, idle, sl};

static void load(struct w1_gowin *g, const uint8_t *bit, size_t n)
{
	M.woke = false;
	M.log[0] = 0;
	CHECK(w1_gowin_begin(g, &ops) == 0);
	for (size_t o = 0; o < n; o += 100) {
		CHECK(w1_gowin_data(g, bit + o, n - o < 100 ? n - o : 100) == 0);
	}
	CHECK(w1_gowin_end(g, true) == 0);
}

int main(void)
{
	struct w1_gowin g;
	uint8_t bit[1000];

	for (int i = 0; i < 1000; i++) {
		bit[i] = (uint8_t)(i * 37 + 5);
	}
	/* a fresh FPGA (after power-up and the MSPI attempt: SSPI mode) */
	memset(&M, 0, sizeof(M));
	load(&g, bit, sizeof(bit));
	CHECK(g.id == GW5A_25_ID && (g.status & W1_GW_ST_SSPI_MODE));
	CHECK(M.woke && M.n_data == 1000 && memcmp(M.data, bit, 1000) == 0);
	CHECK(strcmp(M.log, "id status addr enable data disable ") == 0);
	printf("fresh FPGA: %s\n", M.log);

	/* already configured (a second image without a power cycle): erase */
	load(&g, bit, 600);
	CHECK(M.woke && M.n_data == 600);
	CHECK(strcmp(M.log, "id status erase addr enable data disable ") == 0);
	printf("configured FPGA: %s\n", M.log);

	/* after an error: reinit first */
	M.configured = false;
	M.error = true;
	load(&g, bit, 300);
	CHECK(M.woke && !M.error);
	CHECK(strcmp(M.log, "id status reinit addr enable data disable ") == 0);
	printf("FPGA in error: %s\n", M.log);

	CHECK(M.violations == 0);
	printf("gowin: %d checks, %d failed\n", checks, fails);
	if (fails == 0) {
		printf("test_gowin: TEST PASSED\n");
	}
	return fails != 0;
}
