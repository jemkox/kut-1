/* fbq_test.c — DISP_QSPI, the HOME image's framebuffer streamer (w1_fbq):
 * draws pattern 1 over a 466 x 466 RGB565 framebuffer in RAM and sends the
 * whole screen, then draws pattern 2 into a 200 x 200 window and sends only
 * that window (FB_ADDR at the window's first pixel, the framebuffer's
 * stride). tools/fbq_check.py compares the panel model's picture with the
 * same patterns. Prints "FBQ PASS" or "FBQ FAIL <what>". */
#include <stdint.h>
#include "soc_bench.h"

#define FBQ    0x10007000u
#define REG(o) (*(volatile uint32_t *)(FBQ + (o)))
#define W      466
#define FB     ((volatile uint16_t *)0x81000000u)
#define WX0    100
#define WX1    299
#define WY0    50
#define WY1    249

static uint16_t p1(int x, int y) { return (uint16_t)((x * 7) ^ (y * 13) ^ ((x * y) >> 4)); }
static uint16_t p2(int x, int y) { return (uint16_t)(0xF800 | ((x + y * 3) & 0x7FF)); }

static void cmd(uint32_t c, uint32_t n, uint32_t p)
{
	while (REG(0x008) & 1)
		;
	REG(0x054) = p;
	REG(0x050) = c | (n << 8);
	while (REG(0x008) & 1)
		;
}

static int frame(void)
{
	uint32_t t = 0;

	REG(0x008) = 0x12;                       /* clear DONE, BUS_ERR */
	REG(0x004) = 1;
	while (!(REG(0x008) & 2))
		if (++t > 50000000u)
			return 0;
	return !(REG(0x008) & 0x10);
}

int main(void)
{
	/* the panel maker's QSPI init (as the GFX driver sends it) */
	static const uint8_t init[][3] = {
		{0xFE, 1, 0x20}, {0x19, 1, 0x10}, {0x1C, 1, 0xA0}, {0xFE, 1, 0x00},
		{0xC4, 1, 0x80}, {0x3A, 1, 0x55}, {0x35, 1, 0x00}, {0x53, 1, 0x20},
		{0x51, 1, 0xFF}, {0x63, 1, 0xFF}, {0x11, 0, 0}, {0x29, 0, 0},
	};
	for (unsigned i = 0; i < sizeof init / sizeof init[0]; i++)
		cmd(init[i][0], init[i][1], init[i][2]);

	for (int y = 0; y < W; y++)
		for (int x = 0; x < W; x++)
			FB[y * W + x] = p1(x, y);
	REG(0x02C) = 6;                          /* PANEL_OFS: column 6 */
	REG(0x00C) = 0 | (465u << 16);
	REG(0x010) = 0 | (465u << 16);
	REG(0x018) = (uint32_t)(uintptr_t)FB;
	REG(0x01C) = W * 2;
	REG(0x000) = 0x3;                        /* EN, TE_SYNC */
	if (!frame()) {
		soc_puts("FBQ FAIL full frame\n");
		for (;;)
			;
	}
	for (int y = WY0; y <= WY1; y++)
		for (int x = WX0; x <= WX1; x++)
			FB[y * W + x] = p2(x, y);
	REG(0x00C) = WX0 | ((uint32_t)WX1 << 16);
	REG(0x010) = WY0 | ((uint32_t)WY1 << 16);
	REG(0x018) = (uint32_t)(uintptr_t)&FB[WY0 * W + WX0];
	if (!frame()) {
		soc_puts("FBQ FAIL window frame\n");
		for (;;)
			;
	}
	soc_puts("frames ");
	soc_putu(REG(0x034) & 0xFFFF);
	soc_puts("\nFBQ PASS\n");
	for (;;)
		;
}
