/* orbit_host.c — the Orbit demo's scene (zephyr/apps/w1_orbit) on a PC:
 * prints, as JSON, what the watch has in VRAM, the palette and the layer
 * registers when frame N is drawn. tools/orbit_check.py renders it.
 *   orbit_host N */
#include <stdio.h>
#include <stdlib.h>
#include "orbit_scene.h"

int main(int argc, char **argv)
{
	static uint32_t vram[2048];
	static uint16_t pal[256];
	struct orbit_frame f;
	uint32_t n = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 0;

	orbit_tiles(&vram[ORBIT_TILES]);
	orbit_maps(&vram[ORBIT_MAP0], &vram[ORBIT_MAP1]);
	orbit_palette(pal);
	orbit_frame(n, &f);
	for (int i = 0; i < 2 * ORBIT_NSPR; i++)
		vram[ORBIT_OAM + i] = f.oam[i];
	printf("{\"x0\":%d,\"x1\":%d,\"y0\":%d,\"y1\":%d,\"key\":%d,\"backdrop\":%d,\n",
	       ORBIT_X0, ORBIT_X1, ORBIT_Y0, ORBIT_Y1, ORBIT_KEY, ORBIT_BACKDROP);
	printf("\"bg0\":{\"map\":%d,\"sx\":%d,\"sy\":%d},\"bg1\":{\"map\":%d,\"sx\":%d,\"sy\":%d},\n",
	       ORBIT_MAP0, f.bg0_sx, f.bg0_sy, ORBIT_MAP1, f.bg1_sx, f.bg1_sy);
	printf("\"spr\":{\"oam\":%d,\"count\":%d},\n\"pal\":[", ORBIT_OAM, ORBIT_NSPR);
	for (int i = 0; i < 256; i++)
		printf("%s%u", i ? "," : "", pal[i]);
	printf("],\n\"vram\":[");
	for (int i = 0; i < 2048; i++)
		printf("%s%u", i ? "," : "", vram[i]);
	printf("]}\n");
	return 0;
}
