/*
 * Watch 1 SoC Zephyr self-test: timer interrupts (k_msleep, k_timer),
 * thread switching through a semaphore and, with the v2 core, code and data
 * in the ITCM / DTCM (include/w1/tcm.h). Prints "W1 ZEPHYR PASS" or
 * "W1 ZEPHYR FAIL <reason>".
 * SPDX-License-Identifier: Apache-2.0
 */
#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <w1/tcm.h>

/* ITCM code over DTCM data (with TCMs; otherwise ordinary RAM) */
static uint32_t tcm_sq[64] W1_DTCM_BSS;
static uint32_t tcm_k[4] W1_DTCM = {3, 5, 7, 11};
W1_ITCM_FUNC static uint32_t tcm_work(void)
{
	uint32_t s = 0;

	for (uint32_t i = 0; i < 64; i++) {
		tcm_sq[i] = i * i + tcm_k[i & 3];
	}
	for (uint32_t i = 0; i < 64; i++) {
		s += tcm_sq[i] ^ (s >> 3);
	}
	return s;
}

static volatile int timer_hits;
static void on_timer(struct k_timer *t)
{
	ARG_UNUSED(t);
	timer_hits++;
}
K_TIMER_DEFINE(tick_timer, on_timer, NULL);

K_SEM_DEFINE(ping, 0, 1);
K_SEM_DEFINE(pong, 0, 1);
static volatile int rounds;

static void worker(void *a, void *b, void *c)
{
	ARG_UNUSED(a); ARG_UNUSED(b); ARG_UNUSED(c);
	for (;;) {
		k_sem_take(&ping, K_FOREVER);
		rounds++;
		k_sem_give(&pong);
	}
}
K_THREAD_DEFINE(worker_tid, 1024, worker, NULL, NULL, NULL, 5, 0, 0);

static int fail(const char *why)
{
	printk("W1 ZEPHYR FAIL %s\n", why);
	return 0;
}

int main(void)
{
	printk("W1 selftest on %s\n", CONFIG_BOARD);

	/* 1: sleeping needs CLINT timer interrupts (1 kHz tick: 5 ms -> 5..7 ms) */
	int64_t slept[4];
	for (int i = 0; i < 4; i++) {
		int64_t t0 = k_uptime_get();
		k_msleep(5);
		slept[i] = k_uptime_get() - t0;
	}
	for (int i = 0; i < 4; i++) {
		printk("sleep %d: %lld ms\n", i, slept[i]);
		if (slept[i] < 5 || slept[i] > 7) {
			return fail("sleep time");
		}
	}

	/* 2: periodic kernel timer */
	k_timer_start(&tick_timer, K_MSEC(2), K_MSEC(2));
	k_msleep(11);
	k_timer_stop(&tick_timer);
	printk("timer callbacks: %d\n", timer_hits);
	if (timer_hits < 4 || timer_hits > 6) {
		return fail("k_timer");
	}

	/* 3: context switches through semaphores */
	for (int i = 0; i < 20; i++) {
		k_sem_give(&ping);
		if (k_sem_take(&pong, K_MSEC(10)) != 0) {
			return fail("semaphore");
		}
	}
	printk("thread rounds: %d\n", rounds);
	if (rounds != 20) {
		return fail("thread rounds");
	}

	/* 4: TCMs: the result as computed in C, and the addresses */
	uint32_t want = 0;
	for (uint32_t i = 0; i < 64; i++) {
		want += (i * i + (uint32_t[]){3, 5, 7, 11}[i & 3]) ^ (want >> 3);
	}
	uint32_t got = tcm_work();
	printk("tcm: work 0x%08x at %p, data %p\n", got, (void *)tcm_work, (void *)tcm_sq);
	if (got != want) {
		return fail("tcm result");
	}
#if W1_HAVE_TCM
	if ((uintptr_t)tcm_work >> 14 != 0x20000 >> 14 || (uintptr_t)tcm_sq >> 14 != 0x30000 >> 14 ||
	    (uintptr_t)tcm_k >> 14 != 0x30000 >> 14) {
		return fail("tcm placement");
	}
#endif

	printk("W1 ZEPHYR PASS\n");
	return 0;
}
