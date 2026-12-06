/*
 * port_timer.c — the GBA's four timers for the PC port, advanced once per
 * display line (1232 cycles): prescalers, count-up cascades, reloads and
 * overflow interrupts. CNT_L is plain RAM, so the game's writes are taken as
 * the reload and the running counter is written back after each line.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), from a
 * spec; a stopped timer's CNT_L left alone in review.
 * SPDX-License-Identifier: Apache-2.0
 */
#include <stdint.h>
#include "port_addr.h"

extern void Port_RaiseIrq(uint16_t bit);

static uint16_t timer_counter[4];
static uint16_t timer_reload[4];
static uint32_t timer_frac[4];
static int timer_was_enabled[4];
static uint16_t timer_last_written[4];

static uint32_t timer_advance(uint16_t *counter, uint16_t reload, uint32_t ticks)
{
    if (ticks == 0u)
        return 0u;

    uint32_t cur = (uint32_t)*counter;
    uint32_t need = 0x10000u - cur;

    if (ticks < need) {
        *counter = (uint16_t)(cur + ticks);
        return 0u;
    }

    uint32_t period = 0x10000u - (uint32_t)reload;
    uint32_t rem = ticks - need;
    uint32_t over = 1u + (rem / period);

    rem %= period;
    *counter = (uint16_t)((uint32_t)reload + rem);
    return over;
}

void Port_TimersLine(void)
{
    uint32_t overflows[4] = {0u, 0u, 0u, 0u};

    for (int n = 0; n < 4; ++n) {
        volatile uint16_t *lreg =
            (volatile uint16_t *)(uintptr_t)(PA_IO + 0x100u + 4u * (uint32_t)n);
        volatile uint16_t *hreg =
            (volatile uint16_t *)(uintptr_t)(PA_IO + 0x102u + 4u * (uint32_t)n);

        uint16_t h = *hreg;
        uint16_t l = *lreg;

        if (l != timer_last_written[n])
            timer_reload[n] = l;

        int enabled = (h & 0x80u) != 0;

        if (enabled && timer_was_enabled[n] == 0) {
            timer_counter[n] = timer_reload[n];
            timer_frac[n] = 0u;
        }

        timer_was_enabled[n] = enabled;

        if (enabled) {
            uint32_t ticks;

            if ((h & 0x04u) && n > 0) {
                ticks = overflows[n - 1];
            } else {
                uint32_t shift;

                switch (h & 3u) {
                    case 0u: shift = 0u;  break;
                    case 1u: shift = 6u;  break;
                    case 2u: shift = 8u;  break;
                    default: shift = 10u; break;
                }

                timer_frac[n] += 1232u;
                ticks = timer_frac[n] >> shift;
                timer_frac[n] &= (1u << shift) - 1u;
            }

            overflows[n] = timer_advance(&timer_counter[n], timer_reload[n], ticks);

            if (overflows[n] && (h & 0x40u))
                Port_RaiseIrq((uint16_t)(0x8u << n));
        }

        /* a stopped timer leaves CNT_L to the game: what it writes there is the reload */
        if (enabled)
            *lreg = timer_counter[n];
        timer_last_written[n] = *lreg;
    }
}
