#!/usr/bin/env python3
# fbq_check.py — the panel model's picture after bench/soc/fbq_test.c: pattern
# 1 over the whole 466 x 466 screen, pattern 2 inside the window
# (100..299, 50..249). Same formulas as the C program.
#   fbq_check.py DUMP
import sys
W = 466
p1 = lambda x, y: ((x * 7) ^ (y * 13) ^ ((x * y) >> 4)) & 0xFFFF
p2 = lambda x, y: (0xF800 | ((x + y * 3) & 0x7FF)) & 0xFFFF
dump = [int(l, 16) for l in open(sys.argv[1])]
bad, first = 0, None
for y in range(W):
    for x in range(W):
        want = p2(x, y) if 100 <= x <= 299 and 50 <= y <= 249 else p1(x, y)
        if dump[y * W + x] != want:
            bad += 1
            first = first or (x, y, dump[y * W + x], want)
print('fbq: %d of %d pixels differ%s' % (bad, W * W, '' if first is None else
      '; first at (%d,%d): panel %04x, expected %04x' % first))
sys.exit(0 if bad == 0 else 1)
