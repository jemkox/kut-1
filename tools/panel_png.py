#!/usr/bin/env python3
# panel_png.py — the CO5300 panel model's frame memory (tb/co5300_model.sv's
# dump: 466 x 466 RGB565, one hex pixel a line) as a PNG.
#   panel_png.py DUMP OUT.png
import struct, sys, zlib
W = 466
px = [int(l, 16) for l in open(sys.argv[1]) if l.strip()]
rows = []
for y in range(W):
    r = bytearray(b'\0')
    for v in px[y * W:(y + 1) * W]:
        r += bytes((v >> 11 << 3 | v >> 13, (v >> 5 & 63) << 2 | (v >> 9 & 3), (v & 31) << 3 | (v >> 2 & 7)))
    rows.append(bytes(r))
def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
open(sys.argv[2], 'wb').write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', W, W, 8, 2, 0, 0, 0)) +
                              chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) + chunk(b'IEND', b''))
print('panel_png: %s' % sys.argv[2])
