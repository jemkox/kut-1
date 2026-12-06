#!/usr/bin/env python3
# gfx_check.py — compare the panel model's frame memory (dump, 466 x 466, one
# RGB565 a line) over the window with the golden image of tools/gfx_scene.py.
#   gfx_check.py DUMP GOLDEN X0 X1 Y0 Y1
import sys

dump = [int(l, 16) for l in open(sys.argv[1])]
gold = [int(l, 16) for l in open(sys.argv[2])]
x0, x1, y0, y1 = map(int, sys.argv[3:7])
w = x1 - x0 + 1
bad, first = 0, None
for y in range(y0, y1 + 1):
    for x in range(x0, x1 + 1):
        g = gold[(y - y0) * w + (x - x0)]
        d = dump[y * 466 + x]
        if d != g:
            bad += 1
            if first is None:
                first = (x, y, d, g)
# outside the window the panel must not have been written
outside = sum(1 for y in range(466) for x in range(466)
              if not (x0 <= x <= x1 and y0 <= y <= y1) and dump[y * 466 + x] != 0)
print('golden: %d of %d window pixels differ, %d written outside the window%s' % (
    bad, w * (y1 - y0 + 1), outside,
    '' if first is None else '; first at (%d,%d): panel %04x, golden %04x' % first))
sys.exit(0 if bad == 0 and outside == 0 else 1)
