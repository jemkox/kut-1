/* soc_bench.c — see soc_bench.h. */
#include "soc_bench.h"
#if GFX_LOAD
#include "gfx_scene.h"
#endif

#define UART0      0x10000000u
#define GFX        0x10006000u
#define VRAM       0x11000000u
#define REG(b, o)  (*(volatile uint32_t *)((b) + (o)))
#ifndef GFX_SKIP
#define GFX_SKIP   0                       /* 1: CTRL.SKIP, frames only on change */
#endif

void soc_putc(char c)
{
	static int ready;

	if (!ready) {
		/* keep a divisor the boot loader set (115200 baud on a board);
		 * none set: divisor 1, 16 cycles a bit (simulation) */
		REG(UART0, 0x0C) = 0x83;           /* LCR: DLAB, 8N1 */
		if ((REG(UART0, 0x00) & 0xFF) == 0 && (REG(UART0, 0x04) & 0xFF) == 0) {
			REG(UART0, 0x00) = 1;      /* DLL */
			REG(UART0, 0x04) = 0;      /* DLM */
		}
		REG(UART0, 0x0C) = 0x03;
		ready = 1;
	}
	while (!(REG(UART0, 0x14) & 0x20))     /* LSR.THRE */
		;
	REG(UART0, 0) = (uint8_t)c;
}

void soc_puts(const char *s)
{
	while (*s)
		soc_putc(*s++);
}

void soc_putu(uint32_t v)
{
	char b[12];
	int n = 0;

	do {
		b[n++] = (char)('0' + v % 10);
		v /= 10;
	} while (v);
	while (n)
		soc_putc(b[--n]);
}

#if GFX_LOAD
static uint32_t gfx_errors;

static void gfx_load(void)
{
	/* palette through the registers, maps and sprites by CPU stores */
	for (int i = 0; i < 256; i++)
		REG(GFX, 0x400 + 4 * i) = sc_pal[i];
	for (int i = 0; i < 1024; i++)
		REG(VRAM, 4 * (SC_MAP0 + i)) = sc_maps[i];
	for (int i = 0; i < 2 * SC_NSPR; i++)
		REG(VRAM, 4 * (SC_OAM + i)) = sc_oam[i];
	/* read some back through the slave's read port */
	for (int i = 0; i < 1024; i += 37)
		if (REG(VRAM, 4 * (SC_MAP0 + i)) != sc_maps[i])
			gfx_errors++;
	/* the tile sheet by the VRAM DMA, from RAM */
	REG(GFX, 0x040) = (uint32_t)(uintptr_t)sc_tiles;
	REG(GFX, 0x044) = SC_TILES;
	REG(GFX, 0x048) = sizeof(sc_tiles) / 4;
	while (!(REG(GFX, 0x008) & 0x08))       /* DMA_DONE */
		;
	if (REG(GFX, 0x008) & 0x10)             /* DMA_ERR */
		gfx_errors++;
	REG(GFX, 0x008) = 0x18;
	for (unsigned i = 0; i < sizeof(sc_tiles) / 4; i += 29)
		if (REG(VRAM, 4 * (SC_TILES + i)) != sc_tiles[i])
			gfx_errors++;
	/* window, layers, sprites; the unpopulated VRAM gives a bus error, which
	   this program does not try */
	REG(GFX, 0x00C) = SC_X0 | (SC_X1 << 16);
	REG(GFX, 0x010) = SC_Y0 | (SC_Y1 << 16);
	REG(GFX, 0x014) = SC_BACKDROP;
	REG(GFX, 0x018) = SC_MAP0;               /* map bases: 512-word boundaries */
	REG(GFX, 0x01C) = SC_BG0_SCROLL;
	REG(GFX, 0x020) = SC_MAP1;
	REG(GFX, 0x024) = SC_BG1_SCROLL;
	REG(GFX, 0x028) = SC_OAM | (SC_NSPR << 16);   /* sprite table: a 128-word boundary */
	REG(GFX, 0x030) = SC_KEY;
	REG(GFX, 0x038) = SC_DIV;               /* SCLK = sys / (2 (DIV + 1)) */
	/* a panel command too (sleep out, no parameters) */
	REG(GFX, 0x050) = 0x11;
	while (REG(GFX, 0x008) & 1)
		;
#if GFX_RUN
	/* the scene's CTRL (scene a: EN, TE_SYNC, CONT, SPR, BG0, BG1) */
	REG(GFX, 0x000) = SC_CTRL | (GFX_SKIP ? 0x80u : 0u);
	if (!GFX_SKIP)                          /* SKIP: the dirty picture starts it */
		REG(GFX, 0x004) = 1;
#endif
}
#endif

void soc_bench_begin(void)
{
#if GFX_LOAD
	gfx_load();
	soc_puts(GFX_RUN ? "gfx: scene loaded, rendering; checks failed: "
	                 : "gfx: scene loaded, not rendering; checks failed: ");
	soc_putu(gfx_errors);
	soc_putc('\n');
#endif
}

void soc_bench_end(const char *name, uint32_t cycles, uint32_t result)
{
	soc_puts(name);
	soc_puts(" cycles=");
	soc_putu(cycles);
	soc_puts(" result=");
	soc_putu(result);
	soc_puts(" gfx_frames=");
	soc_putu(REG(GFX, 0x034));
	soc_putc('\n');
#if GFX_SKIP
	/* nothing was written while the benchmark ran, so only the first frame
	 * went out; rewriting one VRAM word with its own value marks the
	 * picture dirty, and exactly one more frame follows */
	{
		uint32_t f = REG(GFX, 0x034);
		REG(VRAM, 0) = REG(VRAM, 0);
		while (REG(GFX, 0x034) == f)
			;
	}
#endif
#if GFX_LOAD
	/* let the frame in flight finish, then stop */
	REG(GFX, 0x000) = SC_CTRL & ~4u;        /* CONT off */
	while (REG(GFX, 0x008) & 1)
		;
	soc_puts("gfx: frames=");
	soc_putu(REG(GFX, 0x034));
	soc_puts(" checks failed: ");
	soc_putu(gfx_errors);
	soc_putc('\n');
#endif
	soc_puts("GFXBENCH DONE\n");
}
