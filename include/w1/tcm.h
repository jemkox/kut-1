/* tcm.h — placing code and data in the Watch 1 TCMs (contract §4).
 *
 *   W1_ITCM_FUNC  a function in the ITCM: fetched in one cycle, never misses
 *   W1_DTCM       initialised data in the DTCM: loads and stores in one cycle
 *   W1_DTCM_BSS   zero-initialised data in the DTCM
 *
 *   W1_ITCM_FUNC static void step_physics(void) { ... }
 *   static uint32_t pos[256] W1_DTCM_BSS;
 *
 * The section names are Zephyr's (.itcm, .dtcm_data, .dtcm_bss): with the
 * zephyr,itcm / zephyr,dtcm chosen nodes the linker places them and the SoC
 * copies them in at boot. Bare-metal programs get the same sections from
 * their linker script and copy them with w1_tcm_init(); without TCMs (no
 * W1_HAVE_TCM) the macros place nothing.
 * Notes: 8 KB each. Code written into the ITCM needs FENCE.I before it runs;
 * the DMA cannot see the DTCM (framebuffers stay in RAM).
 */
#ifndef W1_TCM_H
#define W1_TCM_H

#if !defined(W1_HAVE_TCM)
#if defined(__ZEPHYR__)
#include <zephyr/devicetree.h>
#define W1_HAVE_TCM (DT_NODE_HAS_STATUS_OKAY(DT_CHOSEN(zephyr_itcm)) && \
		     DT_NODE_HAS_STATUS_OKAY(DT_CHOSEN(zephyr_dtcm)))
#else
#define W1_HAVE_TCM 0
#endif
#endif

#if W1_HAVE_TCM
#define W1_ITCM_FUNC __attribute__((section(".itcm"), noinline))
#define W1_DTCM      __attribute__((section(".dtcm_data")))
#define W1_DTCM_BSS  __attribute__((section(".dtcm_bss")))
#else
#define W1_ITCM_FUNC
#define W1_DTCM
#define W1_DTCM_BSS
#endif

#if W1_HAVE_TCM && !defined(__ZEPHYR__)
#include <stdint.h>
/* bare metal: copy .itcm / .dtcm_data from their load addresses and clear
 * .dtcm_bss (symbols from the linker script), before anything uses them */
extern uint32_t __itcm_start[], __itcm_end[], __itcm_load_start[];
extern uint32_t __dtcm_data_start[], __dtcm_data_end[], __dtcm_data_load_start[];
extern uint32_t __dtcm_bss_start[], __dtcm_bss_end[];
static inline void w1_tcm_init(void)
{
	for (uint32_t *d = __itcm_start, *s = __itcm_load_start; d < __itcm_end;)
		*d++ = *s++;
	for (uint32_t *d = __dtcm_data_start, *s = __dtcm_data_load_start; d < __dtcm_data_end;)
		*d++ = *s++;
	for (uint32_t *d = __dtcm_bss_start; d < __dtcm_bss_end;)
		*d++ = 0;
	__asm__ volatile(".insn i 0x0F, 1, x0, x0, 0" ::: "memory");   /* fence.i */
}
#endif

#endif /* W1_TCM_H */
