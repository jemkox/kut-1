// doomgeneric port for the W1 SoC on a board (Tang Primer 25K + Dock), loaded
// by the boot loader (`make doom_board`, docs/watch1/BRINGUP.md). There is no
// display yet, so the picture goes to the PC over UART0, where
// tools/w1view.py shows it in a browser and sends the keys back.
//
// Board -> PC: text (printf) as is, and packets framed as gbc_dev.sv's:
// 'W' '1', type, length (2), payload, CRC-16 (CCITT-FALSE) of type..payload.
//   'P' 768 bytes: the palette, R G B
//   'L' y, step, pixels: line y of the picture (step 2: every other pixel of
//       every other line, 160 x 100), PackBits (n < 128: n + 1 bytes follow;
//       n >= 128: the next byte n - 126 times)
//   'F' frame (2), fps x 10 (2): the lines since the last 'F' finish a frame
// PC -> board: 'k' key pressed (3 bytes, Doom key codes), 'z' y0 y1 (send
// lines y0..y1 again: the PC lost a packet), 's' step (1: 320 x 200, 2:
// 160 x 100, from the next frame), 'q' (stop: the viewer is closing),
// anything else as a keep-alive: the picture stops after 0.5 s
// without a byte.
//
// A frame is copied once the last one is nearly out, its lines unchanged
// since they were last sent left out, and queued for the UART interrupt, so
// the game runs at the CPU's speed and the picture at the link's. -DW1_TIMEDEMO runs `-timedemo demo1` without the
// picture: the CPU's own frame rate.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "doomgeneric.h"
#include "i_video.h"
#ifdef W1_TCM
#define W1_HAVE_TCM 1
#endif
#include "w1/tcm.h"

#define UART0        0x10000000u
#define REG(o)       (*(volatile uint32_t *)(UART0 + (o)))
#define MTIME_LO     (*(volatile uint32_t *)0x0200BFF8u)
#define MTIME_HI     (*(volatile uint32_t *)0x0200BFFCu)   /* 1 MHz */
#ifndef STREAM_STEP
#define STREAM_STEP  2                   /* at start; the viewer switches it ('s') */
#endif
#ifndef STREAM_LOW
#define STREAM_LOW   2048                /* a new frame once the ring is down to this */
#endif
#ifndef STREAM_RATE
#define STREAM_RATE  48                  /* bytes a millisecond queued for the picture: */
#endif                                   /* 0 bad packets at 40 and 50, 21 % at ~80 */
#define SW           320
#define SH           200
static int step = STREAM_STEP;            /* 1: 320 x 200, 2: 160 x 100 */
static volatile int new_step = STREAM_STEP;   /* from the viewer, in the interrupt */
#define LW           (SW / step)
#define LH           (SH / step)

extern byte *I_VideoBuffer;
extern struct color colors[256];

// a boot ROM that jumps to 0x8000_0000 (the watch's, the testbench's) lands
// here: doom/ram_tcm.ld puts this first, ahead of the TCM images; the boot
// loader jumps to the ELF's entry point instead
__asm__(".section .text.w1entry, \"ax\"\n j _start\n .previous");

// ---- UART0: interrupt driven ----
// Output goes into a ring that the UART's "TX FIFO empty" interrupt drains
// 16 bytes at a time, so the CPU renders while the picture goes out; input
// is taken in the same interrupt (PLIC source 1), so no key is lost while
// the CPU is busy.
#define PLIC         0x0C000000u
#define PREG(o)      (*(volatile uint32_t *)(PLIC + (o)))
#define RING         65536u
static uint8_t ring[RING];
static volatile uint32_t ring_w, ring_r;
static int irq_on;

static void rx_byte(uint8_t b);

static unsigned ring_used(void) { return ring_w - ring_r; }

static void tx_fill(void)
{
    for (int k = 0; k < 16 && ring_r != ring_w; k++)
        REG(0x00) = ring[ring_r++ % RING];
}

static void __attribute__((interrupt("machine"))) trap(void)
{
    uint32_t id = PREG(0x200004);        /* claim */
    if (id == 1) {
        while (REG(0x14) & 1)            /* LSR.DR */
            rx_byte((uint8_t)REG(0x00));
        if (REG(0x14) & 0x20)            /* LSR.THRE */
            tx_fill();
        if (ring_r == ring_w)
            REG(0x04) = 1;               /* IER: received data only */
    }
    if (id)
        PREG(0x200004) = id;             /* complete */
}

static void irq_init(void)
{
    /* keep the divisor the boot loader set; none (a boot ROM that sets none,
       as the testbench's): divisor 1 */
    REG(0x0C) = 0x83;                    /* LCR: DLAB, 8N1 */
    if ((REG(0x00) & 0xFF) == 0 && (REG(0x04) & 0xFF) == 0)
        REG(0x00) = 1;
    REG(0x0C) = 0x03;
    __asm__ volatile("csrw mtvec, %0" :: "r"(trap));
    PREG(0x000004) = 1;                  /* priority of source 1 (UART0) */
    PREG(0x002000) = 1u << 1;            /* enable it for context 0 */
    PREG(0x200000) = 0;                  /* threshold */
    REG(0x04) = 1;                       /* IER: received data */
    __asm__ volatile("csrs mie, %0" :: "r"(1u << 11));      /* MEIE */
    __asm__ volatile("csrs mstatus, %0" :: "r"(1u << 3));   /* MIE */
    irq_on = 1;
}

void w1_uart_putc(int c)
{
    if (!irq_on) {                       /* before irq_init: straight out */
        while (!(REG(0x14) & 0x20))
            ;
        REG(0x00) = (uint8_t)c;
        return;
    }
    while (ring_used() >= RING - 1)
        ;                                /* full: the interrupt drains it */
    ring[ring_w % RING] = (uint8_t)c;
    __asm__ volatile("" ::: "memory");   /* the byte is in before the interrupt can see it */
    ring_w++;
    __asm__ volatile("csrc mstatus, %0" :: "r"(1u << 3));
    REG(0x04) = 3;                       /* IER: received data, TX empty */
    __asm__ volatile("csrs mstatus, %0" :: "r"(1u << 3));
}

// ---- keys and resend requests from the PC ----
static uint8_t kq[64][2];
static volatile unsigned kq_w;
static unsigned kq_r;
static volatile uint8_t line_ok[SH];     /* 0: send this line on the next pass */

static volatile uint32_t rx_ms;          /* when the PC last sent anything */
uint32_t DG_GetTicksMs(void);

static void rx_byte(uint8_t b)
{
    static uint8_t st, m[2];

    rx_ms = DG_GetTicksMs();
    switch (st) {
    case 0:
        if (b == 'q')                    /* the viewer is closing: stop now */
            rx_ms -= 100000;
        st = b == 'k' ? 1 : b == 'z' ? 3 : b == 's' ? 5 : 0;
        break;
    case 1: m[0] = b; st = 2; break;
    case 2:
        if (kq_w - kq_r < 64) { kq[kq_w % 64][0] = m[0]; kq[kq_w % 64][1] = b; kq_w++; }
        st = 0; break;
    case 3: m[0] = b; st = 4; break;
    case 4:
        for (unsigned y = m[0]; y <= b && y < (unsigned)LH; y++)
            line_ok[y] = 0;
        st = 0; break;
    case 5:                              /* resolution: taken at the next frame */
        if (b == 1 || b == 2)
            new_step = b;
        st = 0; break;
    }
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    if (kq_r == kq_w)
        return 0;
    *key = kq[kq_r % 64][0];
    *pressed = kq[kq_r % 64][1];
    kq_r++;
    return 1;
}

// ---- time ----
static uint64_t mtime(void)
{
    uint32_t hi, lo;
    do {
        hi = MTIME_HI;
        lo = MTIME_LO;
    } while (hi != MTIME_HI);
    return (uint64_t)hi << 32 | lo;
}

uint32_t DG_GetTicksMs(void) { return (uint32_t)(mtime() / 1000u); }

void DG_SleepMs(uint32_t ms)
{
    uint64_t end = mtime() + (uint64_t)ms * 1000u;
    while (mtime() < end)
        ;
}

void DG_Init(void) {}
void DG_SetWindowTitle(const char *title) { (void)title; }

// ---- packets ----
static uint16_t crc_tab[256];

static void crc_init(void)
{
    for (int i = 0; i < 256; i++) {
        uint16_t c = (uint16_t)(i << 8);
        for (int k = 0; k < 8; k++)
            c = (uint16_t)(c & 0x8000 ? c << 1 ^ 0x1021 : c << 1);
        crc_tab[i] = c;
    }
}

static uint16_t crc_add(uint16_t c, const uint8_t *p, unsigned n)
{
    while (n--)
        c = (uint16_t)(c << 8 ^ crc_tab[(c >> 8 ^ *p++) & 0xFF]);
    return c;
}

static void put_n(const uint8_t *p, unsigned n)
{
    while (n--)
        w1_uart_putc(*p++);
}

static void packet(uint8_t type, const uint8_t *body, unsigned n)
{
    uint8_t h[5] = { 'W', '1', type, (uint8_t)n, (uint8_t)(n >> 8) };
    uint16_t c = crc_add(crc_add(0xFFFF, h + 2, 3), body, n);
    uint8_t t[2] = { (uint8_t)c, (uint8_t)(c >> 8) };
    put_n(h, 5);
    put_n(body, n);
    put_n(t, 2);
}

// ---- the picture ----
static uint8_t snap[SH][SW];             /* the frame being sent */
static uint32_t sent_hash[SH];
static uint8_t pal[768], sent_pal[768];
static uint8_t lbuf[2 + SW + SW / 64 + 8];
static int have_snap, cur_y, refresh_y;
static uint16_t nframe, fps10;
static uint32_t frames_drawn, fps_t0;

static uint32_t hash(const uint8_t *p, unsigned n)
{
    uint32_t h = 2166136261u;
    while (n--)
        h = (h ^ *p++) * 16777619u;
    return h | 1;                        /* never 0: 0 is "not sent" */
}

static unsigned packbits(const uint8_t *in, unsigned n, uint8_t *out)
{
    unsigned i = 0, o = 0;
    while (i < n) {
        unsigned r = 1;
        while (i + r < n && r < 129 && in[i + r] == in[i])
            r++;
        if (r >= 2) {
            out[o++] = (uint8_t)(r + 126);
            out[o++] = in[i];
            i += r;
        } else {
            unsigned s = i, k = 0;
            while (i < n && k < 128 && !(i + 1 < n && in[i + 1] == in[i])) {
                i++; k++;
            }
            if (!k) { i++; k = 1; }
            out[o++] = (uint8_t)(k - 1);
            memcpy(out + o, in + s, k);
            o += k;
        }
    }
    return o;
}

static void take_snapshot(void)
{
    for (int y = 0; y < LH; y++) {
        const uint8_t *src = I_VideoBuffer + y * step * SW;
        if (step == 1)
            memcpy(snap[y], src, SW);
        else
            for (int x = 0; x < LW; x++)
                snap[y][x] = src[x * step];
    }
    for (int i = 0; i < 256; i++) {
        pal[3 * i] = colors[i].r;
        pal[3 * i + 1] = colors[i].g;
        pal[3 * i + 2] = colors[i].b;
    }
    have_snap = 1;
    cur_y = 0;
}

static void stream_slice(void)
{
    /* the viewer sends a byte every 0.1 s and 'q' when it closes: with nobody
       reading for 0.5 s, stop (the Dock's USB chip locks up once its buffer
       is full; 2 s at 50 KB/s was already too much) */
    if (DG_GetTicksMs() - rx_ms > 500)
        return;
    if (!have_snap) {
        if (ring_used() > STREAM_LOW)    /* the last frame is still going out */
            return;
        if (new_step != step) {          /* a new resolution: every line again */
            step = new_step;
            for (int y = 0; y < SH; y++)
                line_ok[y] = 0;
            refresh_y = 0;
        }
        take_snapshot();
    }
    if (cur_y == 0 && memcmp(pal, sent_pal, 768)) {
        packet('P', pal, 768);
        memcpy(sent_pal, pal, 768);
    }
    /* the Dock's USB chip drops bytes once the picture goes past about 60 KB/s
       (21 % of lines lost at 80 KB/s, 2026-11-20): a token bucket keeps it
       under STREAM_RATE */
    static uint32_t tok_ms;
    static int tokens;
    uint32_t now = DG_GetTicksMs();
    tokens += (int)(now - tok_ms) * STREAM_RATE;
    if (tokens > 4096)
        tokens = 4096;
    tok_ms = now;
    while (cur_y < LH && tokens > 0 && ring_used() < RING - 2 * sizeof lbuf) {
        int y = cur_y++;
        uint32_t h = hash(snap[y], LW);
        if (line_ok[y] && h == sent_hash[y] && y != refresh_y)
            continue;
        lbuf[0] = (uint8_t)y;
        lbuf[1] = (uint8_t)step;
        unsigned n = 2 + packbits(snap[y], LW, lbuf + 2);
        packet('L', lbuf, n);
        tokens -= (int)n + 7;
        sent_hash[y] = h;
        line_ok[y] = 1;
    }
    if (cur_y == LH) {
        uint8_t f[4] = { (uint8_t)nframe, (uint8_t)(nframe >> 8), (uint8_t)fps10, (uint8_t)(fps10 >> 8) };
        packet('F', f, 4);
        nframe++;
        refresh_y = (refresh_y + 1) % LH;
        have_snap = 0;
    }
}

#ifdef W1_WATCH
// ---- the watch: the full 320 x 200 picture on the 466 x 466 panel ----
// DISP_QSPI (w1_fbq, contract §5.6) streams a window of an RGB565
// framebuffer in RAM to the CO5300 panel. Doom's 8-bit frame goes through
// the palette into the back one of two framebuffers while the front one is
// sent; 320 x 200 sits unscaled in the middle (its diagonal, 377 pixels,
// fits the round panel's 466), and the rest of the screen stays black.
#define FBQ          0x10007000u
#define FREG(o)      (*(volatile uint32_t *)(FBQ + (o)))
#define PW           466
#define WX0          72                  /* even, as the window must start */
#define WY0          132
static uint32_t fbuf[2][SH * SW / 2];    /* two pixels a word, the left one low */
static uint32_t black_line[PW / 2 + 1];
static int fb_back, fb_sent;

static void fbq_cmd(uint32_t c, uint32_t n, uint32_t p)
{
    while (FREG(0x008) & 1)
        ;
    FREG(0x054) = p;
    FREG(0x050) = c | (n << 8);
    while (FREG(0x008) & 1)
        ;
}

static void fbq_frame(int x0, int x1, int y0, int y1, const void *fb, uint32_t stride)
{
    if (fb_sent)                         /* the last frame must be out first */
        while (!(FREG(0x008) & 2))
            ;
    FREG(0x008) = 0x12;                  /* clear DONE, BUS_ERR */
    FREG(0x00C) = (uint32_t)x0 | ((uint32_t)x1 << 16);
    FREG(0x010) = (uint32_t)y0 | ((uint32_t)y1 << 16);
    FREG(0x018) = (uint32_t)(uintptr_t)fb;
    FREG(0x01C) = stride;
    FREG(0x004) = 1;
    fb_sent = 1;
}

static void watch_init(void)
{
    /* the panel maker's QSPI init, as bench/soc/fbq_test.c sends it */
    static const uint8_t init[][3] = {
        {0xFE, 1, 0x20}, {0x19, 1, 0x10}, {0x1C, 1, 0xA0}, {0xFE, 1, 0x00},
        {0xC4, 1, 0x80}, {0x3A, 1, 0x55}, {0x35, 1, 0x00}, {0x53, 1, 0x20},
        {0x51, 1, 0xFF}, {0x63, 1, 0xFF}, {0x11, 0, 0}, {0x29, 0, 0},
    };
    for (unsigned i = 0; i < sizeof init / sizeof init[0]; i++)
        fbq_cmd(init[i][0], init[i][1], init[i][2]);
    FREG(0x02C) = 6;                     /* PANEL_OFS: column 6 */
    FREG(0x000) = 0x3;                   /* EN, TE_SYNC */
    fbq_frame(0, PW - 1, 0, PW - 1, black_line, 0);   /* stride 0: one black line, every row */
}

static void watch_present(void)
{
    uint16_t lut[256];
    const uint32_t *in = (const uint32_t *)I_VideoBuffer;
    uint32_t *out = fbuf[fb_back];

    for (int i = 0; i < 256; i++)
        lut[i] = (uint16_t)((colors[i].r >> 3) << 11 | (colors[i].g >> 2) << 5 | colors[i].b >> 3);
    for (int i = 0; i < SH * SW / 4; i++) {
        uint32_t p = in[i];
        out[2 * i] = lut[p & 0xFF] | (uint32_t)lut[p >> 8 & 0xFF] << 16;
        out[2 * i + 1] = lut[p >> 16 & 0xFF] | (uint32_t)lut[p >> 24] << 16;
    }
    fbq_frame(WX0, WX0 + SW - 1, WY0, WY0 + SH - 1, out, SW * 2);
    fb_back ^= 1;
}
#endif

void DG_DrawFrame(void)
{
    uint32_t now = DG_GetTicksMs();

    frames_drawn++;
    if (now - fps_t0 >= 2000) {
        fps10 = (uint16_t)(frames_drawn * 10000u / (now - fps_t0));
        frames_drawn = 0;
        fps_t0 = now;
    }
#if defined(W1_WATCH)
    watch_present();
#ifdef W1_WATCH_TEST
    printf("#WFRAME %u\n", (unsigned)++nframe);
#endif
#elif !defined(W1_TIMEDEMO)
    stream_slice();
#endif
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
#ifdef W1_TIMEDEMO
    static char *args[] = { "doom", "-iwad", "doom1.wad", "-timedemo", "demo1", 0 };
    int n = 5;
#elif defined(W1_WATCH_TEST)
    /* the simulation check: straight into E1M1 */
    static char *args[] = { "doom", "-iwad", "doom1.wad", "-warp", "1", "1", 0 };
    int n = 6;
#else
    static char *args[] = { "doom", "-iwad", "doom1.wad", 0 };
    int n = 3;
#endif
#if W1_HAVE_TCM
    w1_tcm_init();                       /* doom/itcm_board.ld's functions */
#endif
    crc_init();
    irq_init();
#ifdef W1_WATCH
    watch_init();
    printf("\nW1 DOOM on the watch: 320 x 200 on the panel\n");
#else
    printf("\nW1 DOOM on the board: %s\n", n == 5 ? "timedemo demo1" : "play (tools/w1view.py)");
#endif
    fps_t0 = DG_GetTicksMs();
    doomgeneric_Create(n, args);
    for (;;)
        doomgeneric_Tick();
    return 0;
}
