/* soc_bench.h — benchmarks on the Watch 1 SoC (code and data in SDRAM behind
 * the caches), optionally with the GFX engine rendering the test scene of
 * tools/gfx_scene.py continuously, TE-locked, while they run.
 *   -DW1_SOC: console on UART0; -DGFX_LOAD=1: load the GFX scene first;
 *   -DGFX_RUN=1: and render it while the benchmark runs (the same program
 *   either way, so cache layout does not differ between the two runs). */
#ifndef SOC_BENCH_H
#define SOC_BENCH_H
#include <stdint.h>

void soc_putc(char c);
void soc_puts(const char *s);
void soc_putu(uint32_t v);
/* cycles, from the CLINT's mtime (this core's mcycle counts retired
 * instructions, like the ISS it is checked against); SOC_TICK_DIV is the
 * SoC's TICK_DIV (8 in the testbench) */
#ifndef SOC_TICK_DIV
#define SOC_TICK_DIV 8
#endif
static inline uint32_t soc_cycles(void)
{
	return *(volatile uint32_t *)0x0200BFF8u * SOC_TICK_DIV;
}
/* load and start the scene (GFX_LOAD=1), print what was checked */
void soc_bench_begin(void);
/* print "<name> cycles=... frames=..." and the end marker */
void soc_bench_end(const char *name, uint32_t cycles, uint32_t result);
#endif
