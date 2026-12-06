/*
 * port_rv.c — w1_soc Gen 3 port layer for pokeemerald RV32 build.
 * Written by the big brother, Strata (Qwen3.8-Flash-Next coder), from a spec;
 * in review: the interrupt dispatch rewritten to the spec (it named a
 * variable "if", raised into IF, and ignored the priority order) and every
 * MMIO pointer made volatile.
 * SPDX-License-Identifier: Apache-2.0
 */

#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>

#ifndef PORT_RV
#define PORT_RV 1
#endif

#include "port_addr.h"

#ifndef PORT_FRAMES
#define PORT_FRAMES 0
#endif

/* GBA/AgbMain hooks. */
extern void AgbMain(void);
extern void (*gIntrTable[14])(void);
void Port_DmaTimed(int timing);
void Port_TimersLine(void);
void RegisterRamReset(uint32_t flags);

/* Input script table. */
extern const struct {
    uint32_t frame;
    uint16_t held;
} gPortInput[];
extern const int gPortInputCount;

/* Hardware bases. */
#define PORT_UART       0x10000000u
#define PORT_PLIC       0x0C000000u
#define PORT_DISP_QSPI  0x10007000u

/* GBA I/O offsets inside PA_IO. */
#define GBA_KEYINPUT    0x130
#define GBA_IE          0x200
#define GBA_IF          0x202
#define GBA_IME         0x208

/* AGB2D offsets. */
#define AGB2D_DISPSTAT  0x004
#define AGB2D_VCOUNT    0x006
#define AGB2D_RUN       0x3000
#define AGB2D_IRQ_PEND  0x3004

/* PLIC offsets. */
#define PLIC_PRIORITY   0x000000u
#define PLIC_ENABLE     0x002000u
#define PLIC_THRESHOLD  0x200000u
#define PLIC_CLAIM      0x200004u

/* DISP_QSPI offsets. */
#define QSPI_CTRL       0x000
#define QSPI_START      0x004
#define QSPI_STATUS     0x008
#define QSPI_PANEL_OFS  0x02C
#define QSPI_WIN_X      0x00C
#define QSPI_WIN_Y      0x010
#define QSPI_CMD        0x050
#define QSPI_CMD_P      0x054

static volatile uint16_t sPending;
static uint32_t frame_count;
static uint32_t input_index;
static uint32_t low_fault_count;

static volatile uint16_t *gba_ie(void)
{
    return (volatile uint16_t *)(PA_IO + GBA_IE);
}

static volatile uint16_t *gba_if(void)
{
    return (volatile uint16_t *)(PA_IO + GBA_IF);
}

static volatile uint16_t *gba_ime(void)
{
    return (volatile uint16_t *)(PA_IO + GBA_IME);
}

static volatile uint16_t *gba_keyinput(void)
{
    return (volatile uint16_t *)(PA_IO + GBA_KEYINPUT);
}

static volatile uint16_t *agb2d_dispstat(void)
{
    return (volatile uint16_t *)(PORT_AGB2D + AGB2D_DISPSTAT);
}

static volatile uint16_t *agb2d_vcount(void)
{
    return (volatile uint16_t *)(PORT_AGB2D + AGB2D_VCOUNT);
}

static volatile uint16_t *agb2d_irq_pend(void)
{
    return (volatile uint16_t *)(PORT_AGB2D + AGB2D_IRQ_PEND);
}

static volatile uint32_t *plic_priority(uint32_t id)
{
    return (volatile uint32_t *)(PORT_PLIC + PLIC_PRIORITY + 4u * id);
}

static volatile uint32_t *plic_enable(void)
{
    return (volatile uint32_t *)(PORT_PLIC + PLIC_ENABLE);
}

static volatile uint32_t *plic_threshold(void)
{
    return (volatile uint32_t *)(PORT_PLIC + PLIC_THRESHOLD);
}

static volatile uint32_t *plic_claim(void)
{
    return (volatile uint32_t *)(PORT_PLIC + PLIC_CLAIM);
}

static volatile uint32_t *qspi_ctrl(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_CTRL);
}

static volatile uint32_t *qspi_start(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_START);
}

static volatile uint32_t *qspi_status(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_STATUS);
}

static volatile uint32_t *qspi_panel_ofs(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_PANEL_OFS);
}

static volatile uint32_t *qspi_win_x(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_WIN_X);
}

static volatile uint32_t *qspi_win_y(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_WIN_Y);
}

static volatile uint32_t *qspi_cmd(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_CMD);
}

static volatile uint32_t *qspi_cmd_p(void)
{
    return (volatile uint32_t *)(PORT_DISP_QSPI + QSPI_CMD_P);
}

static void port_halt(void)
{
    uint32_t one = 1u;
    asm volatile("csrw 0x3ff, %0" :: "r"(one));
    for (;;) {
        asm volatile("");
    }
}

/* Console. */

void port_putc(char c)
{
    /* word accesses, as the SoC's UART takes them */
    volatile uint32_t *thr = (volatile uint32_t *)(PORT_UART + 0x00);
    volatile uint32_t *lsr = (volatile uint32_t *)(PORT_UART + 0x14);

    while ((*lsr & 0x20u) == 0u) {
    }
    *thr = (uint8_t)c;
}

int port_puts(const char *s)
{
    int n = 0;
    if (!s) return 0;
    while (*s) {
        port_putc(*s++);
        ++n;
    }
    return n;
}

int port_printf(const char *fmt, ...)
{
    char buf[128];
    int n;
    va_list ap;

    va_start(ap, fmt);
    n = vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);

    if (n < 0) return n;

    for (int i = 0; i < n && i < (int)sizeof buf - 1; ++i) {
        port_putc(buf[i]);
    }

    return n;
}

/* Interrupt dispatch. */

/* the game's handler table is in this order of priority */
static const uint16_t sIntrBit[14] = {
    0x0004, 0x0080, 0x0040, 0x0002, 0x0001, 0x0008, 0x0010,
    0x0020, 0x0100, 0x0200, 0x0400, 0x0800, 0x1000, 0x2000,
};

void Port_RaiseIrq(uint16_t bit)
{
    sPending |= bit;
}

static void dispatch(void)
{
    /* the game acknowledges by writing bits to IF, which here is plain RAM */
    sPending &= (uint16_t)~*gba_if();
    *gba_if() = 0;

    if ((*gba_ime() & 1u) == 0u) return;

    for (;;) {
        uint16_t live = sPending & *gba_ie();
        int i;
        for (i = 0; i < 14 && !(live & sIntrBit[i]); ++i)
            ;
        if (i == 14) break;
        sPending &= (uint16_t)~sIntrBit[i];
        if (gIntrTable[i])
            gIntrTable[i]();
    }
}

/* Input. */

static void apply_input(uint32_t frame)
{
    while (input_index < (uint32_t)gPortInputCount &&
           gPortInput[input_index].frame <= frame) {
        *gba_keyinput() = (uint16_t)(0x3FFu & ~gPortInput[input_index].held);
        ++input_index;
    }
}

/* ---- profile: the sound engine's and the interrupts' cycles a frame ---- */
static inline uint32_t mcycle(void)
{
    uint32_t v;
    asm volatile("csrr %0, mcycle" : "=r"(v));
    return v;
}
static uint32_t sSndCyc, sSndMax, sIrqCyc, sFrameStart, sFrameCyc;
static uint32_t sSndUs, sUsStart;
/* the CLINT's mtime, 1 MHz: real time (mcycle skips the cycles the core is stalled) */
static inline uint32_t mtime_us(void)
{
    return *(volatile uint32_t *)0x0200BFF8u;
}
void __real_SoundMain(void);
/* linked with --wrap=SoundMain: every call of the m4a engine, timed */
void __wrap_SoundMain(void)
{
    uint32_t t = mcycle(), u = mtime_us();
    __real_SoundMain();
    sSndUs += mtime_us() - u;
    t = mcycle() - t;
    sSndCyc += t;
    if (t > sSndMax)
        sSndMax = t;
}

/* the clock for save_rtc.c: seconds of game time, from the frames (59.73 a second) */
uint32_t port_seconds(void)
{
    return (uint32_t)((uint64_t)frame_count * 100u / 5973u);
}

/* End of frame. */

static void end_of_frame(void)
{
    ++frame_count;

    apply_input(frame_count);

    if ((frame_count % 60u) == 0u) {
        uint32_t now = mcycle();
        sFrameCyc = now - sFrameStart;
        sFrameStart = now;
        /* averages over the last 60 frames, and the longest sound call */
        uint32_t us = mtime_us() - sUsStart;
        sUsStart = mtime_us();
        /* real time: the frame rate and the sound's share of it (from mtime);
         * the counted cycles (mcycle) as before */
        port_printf("#FRAME %u fps %u.%u sound %u us/frame (%u.%u %%) | cycles/frame %u sound avg %u max %u irq avg %u\n",
                    frame_count, us ? 60000000u / us : 0, us ? (600000000u / us) % 10u : 0,
                    sSndUs / 60u, us ? sSndUs * 100u / us : 0, us ? (sSndUs * 1000u / us) % 10u : 0,
                    sFrameCyc / 60u, sSndCyc / 60u, sSndMax, sIrqCyc / 60u);
        sSndCyc = sSndMax = sIrqCyc = sSndUs = 0;
    }

    if (PORT_FRAMES != 0 && frame_count >= (uint32_t)PORT_FRAMES) {
        port_printf("#FRAME DONE %u\n", frame_count);
        port_halt();
    }

    *agb2d_dispstat() |= 0x18u;
}

/* PLIC / AGB2D interrupt handling. */

static void handle_agb2d_plic(void)
{
    volatile uint32_t *claim = plic_claim();

    for (;;) {
        uint32_t id = *claim;
        if (id == 0u) break;

        if (id == 5u) {
            uint16_t p = *agb2d_irq_pend();
            *agb2d_irq_pend() = p;

            if (p & 0x2u) {
                Port_TimersLine();
                if (*agb2d_vcount() < 160u) {
                    Port_DmaTimed(2);
                }
                Port_RaiseIrq(0x2u);
            }

            if (p & 0x4u) {
                Port_RaiseIrq(0x4u);
            }

            if (p & 0x1u) {
                Port_DmaTimed(1);
                Port_RaiseIrq(0x1u);
                end_of_frame();
            }

            dispatch();
        }

        *claim = id;
    }
}

/* CPU traps. */

static uint32_t read_mcause(void)
{
    uint32_t v;
    asm volatile("csrr %0, mcause" : "=r"(v));
    return v;
}

static uint32_t read_mepc(void)
{
    uint32_t v;
    asm volatile("csrr %0, mepc" : "=r"(v));
    return v;
}

static uint32_t read_mtval(void)
{
    uint32_t v;
    asm volatile("csrr %0, mtval" : "=r"(v));
    return v;
}

static void write_mepc(uint32_t v)
{
    asm volatile("csrw mepc, %0" :: "r"(v));
}

void port_trap(uint32_t *regs)
{
    uint32_t mcause = read_mcause();
    uint32_t mepc = read_mepc();
    uint32_t mtval = read_mtval();

    if ((mcause & 0x80000000u) != 0u && (mcause & 0x7FFFFFFFu) == 11u) {
        uint32_t t = mcycle();
        handle_agb2d_plic();
        sIrqCyc += mcycle() - t;            /* includes the sound, called from VBlank */
        return;
    }

    if ((mcause & 0x80000000u) == 0u &&
        (mcause == 5u || mcause == 7u) &&
        mtval < 0x80000000u) {

        if (low_fault_count < 20u) {
            ++low_fault_count;
            port_printf("low read/write %08x at %08x\n", mtval, mepc);
        }

        uint32_t insn = *(uint32_t *)mepc;
        uint32_t opcode = insn & 0x7Fu;

        if (opcode == 0x03u) {
            uint32_t rd = (insn >> 7) & 0x1Fu;
            if (rd != 0u) {
                regs[rd] = 0u;
            }
        } else if (opcode == 0x23u) {
            /* Nothing to return. */
        }

        write_mepc(mepc + 4u);
        return;
    }

    port_printf("TRAP mcause=%08x mepc=%08x mtval=%08x\n",
                mcause, mepc, mtval);
    port_halt();
}

/* VBlank wait. */

void VBlankIntrWait(void)
{
    volatile uint16_t *intr_check = (volatile uint16_t *)(PORT_IWRAM + 0x7FF8u);

    *intr_check &= (uint16_t)~1u;

    while ((*intr_check & 1u) == 0u) {
        asm volatile("wfi");
    }
}

/* IntrMain table copied by the game. */

const uint32_t IntrMain[0x200];

/* Soft reset. */

void Port_SoftReset(uint32_t flags)
{
    (void)flags;
    port_puts("soft reset\n");
    port_halt();
}

/* Panel bring-up. */

static void qspi_wait_not_busy(void)
{
    while ((*qspi_status() & 1u) != 0u) {
    }
}

static void qspi_send_cmd(uint8_t cmd, uint8_t n, uint32_t param)
{
    qspi_wait_not_busy();
    *qspi_cmd_p() = param;
    *qspi_cmd() = (uint32_t)cmd | ((uint32_t)n << 8);
    qspi_wait_not_busy();
}

static void panel_bringup(void)
{
    qspi_send_cmd(0xFEu, 1u, 0x20u);
    qspi_send_cmd(0x19u, 1u, 0x10u);
    qspi_send_cmd(0x1Cu, 1u, 0xA0u);
    qspi_send_cmd(0xFEu, 1u, 0x00u);
    qspi_send_cmd(0xC4u, 1u, 0x80u);
    qspi_send_cmd(0x3Au, 1u, 0x55u);
    qspi_send_cmd(0x35u, 1u, 0x00u);
    qspi_send_cmd(0x53u, 1u, 0x20u);
    qspi_send_cmd(0x51u, 1u, 0xFFu);
    qspi_send_cmd(0x63u, 1u, 0xFFu);
    qspi_send_cmd(0x11u, 0u, 0u);
    qspi_send_cmd(0x29u, 0u, 0u);

    *qspi_panel_ofs() = 6u;
    *qspi_win_x() = 52u | (411u << 16);
    *qspi_win_y() = 112u | (351u << 16);
    *qspi_ctrl() = 0x65u;
    *qspi_start() = 1u;
}

/* Main. */

int main(void)
{
    /* keep the UART divisor a boot loader set; none (the testbench's boot
     * ROM): divisor 1, or nothing would ever leave THR */
    {
        volatile uint32_t *u = (volatile uint32_t *)PORT_UART;
        u[0x0C / 4] = 0x83;                 /* LCR: DLAB, 8N1 */
        if ((u[0] & 0xFF) == 0 && (u[1] & 0xFF) == 0)
            u[0] = 1;
        u[0x0C / 4] = 0x03;
    }
    port_puts("W1 Gen 3: pokeemerald on w1_cpu\n");

    panel_bringup();

    RegisterRamReset(0xFFu);

    *gba_keyinput() = 0x3FFu;
    apply_input(0u);

    *agb2d_dispstat() |= 0x18u;

    *plic_priority(5u) = 1u;
    *plic_enable() |= (1u << 5);
    *plic_threshold() = 0u;

    uint32_t mie;
    asm volatile("csrr %0, mie" : "=r"(mie));
    mie |= (1u << 11);
    asm volatile("csrw mie, %0" :: "r"(mie));

    uint32_t mstatus;
    asm volatile("csrr %0, mstatus" : "=r"(mstatus));
    mstatus |= (1u << 3);
    asm volatile("csrw mstatus, %0" :: "r"(mstatus));

    *(volatile uint32_t *)(PORT_AGB2D + AGB2D_RUN) = 1u;

    AgbMain();

    port_halt();
    return 0;
}
