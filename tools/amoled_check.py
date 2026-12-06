#!/usr/bin/env python3
# amoled_check.py — the panel model's frame after make amoled_test must be
# the full-screen gradient with the 100 x 50 window at (120, 200), pixel for
# pixel (the patterns of tb/amoled_drv.c).
#   amoled_check.py DUMP
import sys
W = 466
d = [int(l, 16) for l in open(sys.argv[1])]
bad = 0
for y in range(W):
    for x in range(W):
        if 120 <= x < 220 and 200 <= y < 250:
            wx, wy = x - 120, y - 200
            want = (0xF800 ^ (wx * 0x0841) ^ (wy << 5)) & 0xFFFF
        else:
            want = (x * 31 // 465) << 11 | (y * 63 // 465) << 5 | ((x + y) & 31)
        bad += d[y * W + x] != want
print(f'amoled: {W * W - bad} of {W * W} pixels right')
sys.exit(1 if bad else 0)
