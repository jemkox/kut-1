/*
 * Watch 1 SoC: early init.
 * The image is loaded into RAM (no XIP), so Zephyr's own copy of the ITCM /
 * DTCM sections (kernel/xip.c) is not built: copy them here. .dtcm_bss is
 * cleared by the kernel's BSS clear.
 *
 * And the platform check: the CPU's platform ID (CSR 0xFC0) must match, as
 * in every boot ROM (tests/soc/platform.inc).
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/devicetree.h>
#include <zephyr/linker/linker-defs.h>
#include <zephyr/init.h>
#include <zephyr/sys/printk.h>
#include <string.h>

void soc_early_init_hook(void)
{
#if !defined(CONFIG_XIP)
#if DT_NODE_HAS_STATUS_OKAY(DT_CHOSEN(zephyr_itcm))
	memcpy(&__itcm_start, &__itcm_load_start, (size_t)&__itcm_size);
	__asm__ volatile("fence.i" ::: "memory");
#endif
#if DT_NODE_HAS_STATUS_OKAY(DT_CHOSEN(zephyr_dtcm))
	memcpy(&__dtcm_data_start, &__dtcm_data_load_start,
	       (size_t)(__dtcm_data_end - __dtcm_data_start));
#endif
#endif
}

static int platform_check(void)
{
	uint32_t id;

	__asm__ volatile("csrr %0, 0xfc0" : "=r"(id));
	if (id != 0x5EA15EA1u) {
		printk("W1: platform check failed\n\n"
		       "      .--------.\n"
		       "     /  ;    ;  \\\n"
		       "    |     ..     |\n"
		       "    |    .--.    |\n"
		       "     \\__________/\n");
		(void)arch_irq_lock();
		for (;;) {
			__asm__ volatile("wfi");
		}
	}
	return 0;
}

/* right after the console is up, before any driver or application */
SYS_INIT(platform_check, PRE_KERNEL_2, 0);

