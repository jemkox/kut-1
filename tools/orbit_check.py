#!/usr/bin/env python3
# orbit_check.py — check the panel model's frame dump of the Orbit demo
# (zephyr/apps/w1_orbit) against tools/gfx_ref.py rendering the scene state
# that tools/orbit_host prints, pixel for pixel, and write the frame as PNG.
#   orbit_check.py SCENE.json DUMP OUT.png
import json, os, struct, sys, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gfx_ref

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

sc = json.load(open(sys.argv[1]))
dump = [int(l, 16) for l in open(sys.argv[2])]
img = gfx_ref.render(sc)
bad, first = 0, None
for y in range(sc['y0'], sc['y1'] + 1):
    for x in range(sc['x0'], sc['x1'] + 1):
        g, d = img[y - sc['y0']][x - sc['x0']], dump[y * 466 + x]
        if g != d:
            bad += 1
            first = first or (x, y, d, g)
png(sys.argv[3], 466, 466, dump)
n = (sc['x1'] - sc['x0'] + 1) * (sc['y1'] - sc['y0'] + 1)
print('orbit: %d of %d pixels differ from the reference%s' % (
    bad, n, '' if first is None else '; first at (%d,%d): panel %04x, reference %04x' % first))
sys.exit(0 if bad == 0 else 1)
