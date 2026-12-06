#!/usr/bin/env python3
# clock_check.py — the panel model's picture after zephyr/apps/w1_clock:
# saves it as a PNG and checks the face's broad shape (LVGL's anti-aliased
# rendering is not reproduced pixel for pixel here): black corners, the
# seconds ring's track all round and its green fill at 12 o'clock, white
# digits in the middle.
#   clock_check.py DUMP OUT.png
import struct, sys, zlib
W = 466

def png(path, w, h, rgb565):
    raw = b''
    for y in range(h):
        raw += b'\0'
        for x in range(w):
            c = rgb565[y * w + x]
            r, g, b = (c >> 11) & 31, (c >> 5) & 63, c & 31
            raw += bytes(((r * 255 + 15) // 31, (g * 255 + 31) // 63, (b * 255 + 15) // 31))
    def chunk(t, d):
        return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
                           + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))

d = [int(l, 16) for l in open(sys.argv[1])]
png(sys.argv[2], W, W, d)
px = lambda x, y: d[y * W + x]
rgb = lambda c: ((c >> 11) * 255 // 31, ((c >> 5) & 63) * 255 // 63, (c & 31) * 255 // 31)
fails = []
for x, y in ((2, 2), (463, 2), (2, 463), (463, 463)):
    if px(x, y) != 0:
        fails.append(f'corner ({x},{y}) not black: {px(x, y):04x}')
# the ring is 14 px wide at radius 223 - 7 from the centre (233, 233);
# at 12 o'clock it is filled (green), and its track shows at 6 o'clock
top = [rgb(px(233, y)) for y in range(13, 24)]
if not any(g > 150 and g > r + 60 and g > b + 20 for r, g, b in top):
    fails.append(f'no green ring fill at 12 o\'clock: {top[5]}')
bottom = [px(233, y) for y in range(443, 453)]
if not any(c != 0 for c in bottom):
    fails.append('no ring track at 6 o\'clock')
white = sum(1 for y in range(190, 250) for x in range(130, 340) if px(x, y) == 0xFFFF)
if white < 300:
    fails.append(f'only {white} white pixels where the time is')
print(f'clock: {white} white pixels in the time, picture in {sys.argv[2]}'
      + ('' if not fails else '; ' + '; '.join(fails)))
sys.exit(1 if fails else 0)
