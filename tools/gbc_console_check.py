#!/usr/bin/env python3
# gbc_console_check.py — the panel model's picture after the GBC console bench
# (make gbc_console_test) against a reference screenshot: the 160 x 144 game
# at 2x in columns 72-391, rows 88-375 (contract §13.5), the rest black.
# Colours as RGB565 (the reference's 8-bit channels cut to 5-6-5).
#   gbc_console_check.py DUMP REFERENCE.png
import sys, zlib, struct
W = 466
def png(fn):
    d = open(fn, 'rb').read(); i = 8; idat = b''; plte = None
    while i < len(d):
        n, t = struct.unpack('>I4s', d[i:i+8]); b = d[i+8:i+8+n]; i += 12 + n
        if t == b'IHDR': w, h, bd, ct = struct.unpack('>IIBB', b[:10])
        elif t == b'PLTE': plte = b
        elif t == b'IDAT': idat += b
    raw = zlib.decompress(idat)
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ct]; bpp = max(1, ch * bd // 8); stride = (w * ch * bd + 7) // 8
    px = []; prev = bytearray(stride); p = 0
    for _ in range(h):
        f = raw[p]; line = bytearray(raw[p+1:p+1+stride]); p += 1 + stride
        for x in range(stride):
            a = line[x-bpp] if x >= bpp else 0; b = prev[x]; c = prev[x-bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        for x in range(w):
            if ct == 3:
                per = 8 // bd; k = line[x] if bd == 8 else (line[x // per] >> (8 - bd * (x % per + 1))) & ((1 << bd) - 1)
                px.append(tuple(plte[k*3:k*3+3]))
            elif ct == 0: px.append((line[x],) * 3)
            else: px.append(tuple(line[x*ch:x*ch+3]))
    return px


dump = [int(l, 16) for l in open(sys.argv[1])]
ref = png(sys.argv[2])
bad_game = bad_edge = 0
first = None
for y in range(W):
    for x in range(W):
        if 72 <= x <= 391 and 88 <= y <= 375:
            r, g, b = ref[((y - 88) // 2) * 160 + (x - 72) // 2]
            want = (r >> 3) << 11 | (g >> 2) << 5 | (b >> 3)
            # the core's 5-bit green, widened by repeating its top bit
            g5 = g >> 3
            want = (want & ~0x7E0) | ((g5 << 1) | (g5 >> 4)) << 5
            if dump[y * W + x] != want:
                bad_game += 1
                first = first or (x, y, dump[y * W + x], want)
        elif dump[y * W + x] != 0:
            bad_edge += 1
print('gbc_console: game area %d of %d pixels differ, %d border pixels not black%s' % (
    bad_game, 320 * 288, bad_edge, '' if first is None else
    '; first at (%d,%d): panel %04x, expected %04x' % first))
sys.exit(0 if bad_game == 0 and bad_edge == 0 else 1)
