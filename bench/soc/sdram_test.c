/* sdram_test.c — bring-up step 5: write and read back the SoC's RAM.
 *
 * Tests the RAM between the end of this program and the stack area of
 * bench/soc/ram.ld (0x81E0_0000), about 30 MB of the 32 MB module; the code
 * and stack themselves prove the rest. Passes, each over the whole range:
 *   1. every word holds its own address    (address lines, aliasing)
 *   2. every word holds its inverted address (each data bit both ways)
 *   3. a pseudo-random sequence              (data-dependent faults)
 *   4. bytes and halfwords at every lane, on a 64 KB block (byte enables)
 * The D$ is write-through and 8 KB, so the read-back comes from the SDRAM.
 * Prints "SDRAM PASS <n> KB" or "SDRAM FAIL ..." (address, wrote, read).
 * -DSDRAM_TEST_KB=n limits the range (simulation). */
#include <stdint.h>
#include "soc_bench.h"

#ifndef SDRAM_TEST_KB
#define SDRAM_TEST_KB 0                          /* 0: up to the stack area */
#endif
#define RAM_TOP 0x81E00000u
extern char __heap_start__[];

static uint32_t fails;

static void hex(uint32_t v)
{
	for (int i = 28; i >= 0; i -= 4)
		soc_putc("0123456789ABCDEF"[(v >> i) & 15]);
}

static void fail(const char *what, uint32_t a, uint32_t want, uint32_t got)
{
	if (fails++ < 8) {
		soc_puts("SDRAM FAIL ");
		soc_puts(what);
		soc_puts(" at 0x");
		hex(a);
		soc_puts(" wrote 0x");
		hex(want);
		soc_puts(" read 0x");
		hex(got);
		soc_putc('\n');
	}
}

static inline uint32_t lfsr(uint32_t x)          /* xorshift32 */
{
	x ^= x << 13;
	x ^= x >> 17;
	x ^= x << 5;
	return x;
}

int main(void)
{
	uint32_t lo = ((uint32_t)(uintptr_t)__heap_start__ + 0xFFFFu) & ~0xFFFFu;
	uint32_t hi = SDRAM_TEST_KB ? lo + SDRAM_TEST_KB * 1024u : RAM_TOP;
	volatile uint32_t *w;
	uint32_t t0 = soc_cycles();

	soc_puts("SDRAM test 0x");
	hex(lo);
	soc_puts("..0x");
	hex(hi);
	soc_putc('\n');

	soc_puts("1 address  ");
	for (w = (volatile uint32_t *)lo; (uint32_t)(uintptr_t)w < hi; w++)
		*w = (uint32_t)(uintptr_t)w;
	for (w = (volatile uint32_t *)lo; (uint32_t)(uintptr_t)w < hi; w++)
		if (*w != (uint32_t)(uintptr_t)w)
			fail("address", (uint32_t)(uintptr_t)w, (uint32_t)(uintptr_t)w, *w);
	soc_puts(fails ? "fail\n" : "ok\n");

	soc_puts("2 inverted ");
	for (w = (volatile uint32_t *)lo; (uint32_t)(uintptr_t)w < hi; w++)
		*w = ~(uint32_t)(uintptr_t)w;
	for (w = (volatile uint32_t *)lo; (uint32_t)(uintptr_t)w < hi; w++)
		if (*w != ~(uint32_t)(uintptr_t)w)
			fail("inverted", (uint32_t)(uintptr_t)w, ~(uint32_t)(uintptr_t)w, *w);
	soc_puts(fails ? "fail\n" : "ok\n");

	soc_puts("3 random   ");
	uint32_t x = 0x1234ABCDu;
	for (w = (volatile uint32_t *)lo; (uint32_t)(uintptr_t)w < hi; w++)
		*w = x = lfsr(x);
	x = 0x1234ABCDu;
	for (w = (volatile uint32_t *)lo; (uint32_t)(uintptr_t)w < hi; w++) {
		x = lfsr(x);
		if (*w != x)
			fail("random", (uint32_t)(uintptr_t)w, x, *w);
	}
	soc_puts(fails ? "fail\n" : "ok\n");

	soc_puts("4 lanes    ");
	uint32_t blk = hi - lo < 65536u ? hi - lo : 65536u;
	volatile uint8_t *b = (volatile uint8_t *)lo;
	volatile uint16_t *h = (volatile uint16_t *)lo;
	for (uint32_t i = 0; i < blk; i++)
		b[i] = (uint8_t)(i * 7 + 3);
	for (uint32_t i = 0; i < blk; i++)
		if (b[i] != (uint8_t)(i * 7 + 3))
			fail("byte", lo + i, (uint8_t)(i * 7 + 3), b[i]);
	for (uint32_t i = 0; i < blk / 2; i++)
		h[i] = (uint16_t)(i * 40503u);
	for (uint32_t i = 0; i < blk / 2; i++)
		if (h[i] != (uint16_t)(i * 40503u))
			fail("halfword", lo + 2 * i, (uint16_t)(i * 40503u), h[i]);
	soc_puts(fails ? "fail\n" : "ok\n");

	uint32_t dt = soc_cycles() - t0;
	if (fails) {
		soc_puts("SDRAM FAIL: ");
		soc_putu(fails);
		soc_puts(" errors\n");
	} else {
		soc_puts("SDRAM PASS ");
		soc_putu((hi - lo) / 1024u);
		soc_puts(" KB in ");
		soc_putu(dt / 1000000u);
		soc_puts(" M cycles\n");
	}
	for (;;)
		;
}
