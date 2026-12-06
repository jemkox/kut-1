#!/usr/bin/env python3
# gfx_ref.py — reference renderer for the GFX engine (contract §5.7),
# written from the contract text, independently of the RTL. render(scene)
# returns the window's RGB565 pixels as rows (y0..y1) of columns (x0..x1).
#
# scene: dict with vram (list of 2048 words), pal (256 RGB565), x0 x1 y0 y1,
# backdrop, key, bg0 / bg1: None or dict(map, sx, sy), spr: None or
# dict(oam, count). Maps sit on 512-word boundaries, the sprite table on a
# 128-word one; tile numbers are VRAM slots (32 words).

def _tile_px(vram, tile, row, col):
    # a tile number is its VRAM slot of 32 words
    w = vram[(tile * 32 + row * 2 + (col >> 3)) % len(vram)]
    return (w >> (4 * (col & 7))) & 15

def _bg_px(sc, layer, x, y):
    L = sc[layer]
    wx, wy = (x + L['sx']) & 511, (y + L['sy']) & 511
    tc, tr = wx >> 4, wy >> 4
    word = sc['vram'][(L['map'] + tr * 16 + (tc >> 1)) % len(sc['vram'])]
    ent = (word >> 16) if tc & 1 else word & 0xFFFF
    tile, pal, hf, vf = ent & 0x1FF, (ent >> 9) & 15, (ent >> 13) & 1, (ent >> 14) & 1
    fx, fy = wx & 15, wy & 15
    col = 15 - fx if hf else fx
    row = 15 - fy if vf else fy
    return pal, _tile_px(sc['vram'], tile, row, col)

def _s10(v):
    v &= 0x3FF
    return v - 1024 if v & 0x200 else v

def render(sc):
    vram, pal, key = sc['vram'], sc['pal'], sc['key']
    sprites = []
    if sc.get('spr'):
        S = sc['spr']
        for k in range(min(S['count'], 64)):
            w0, w1 = vram[S['oam'] + 2 * k], vram[S['oam'] + 2 * k + 1]
            if not (w1 >> 15) & 1:
                continue
            sprites.append((_s10(w0), _s10(w0 >> 16), w1 & 0x1FF, (w1 >> 9) & 15,
                            (w1 >> 13) & 1, (w1 >> 14) & 1))
    img = []
    for y in range(sc['y0'], sc['y1'] + 1):
        row = []
        for x in range(sc['x0'], sc['x1'] + 1):
            c = sc['backdrop']
            if sc.get('bg0'):
                p, n = _bg_px(sc, 'bg0', x, y)
                if n != key:
                    c = pal[p * 16 + n]
            if sc.get('bg1'):
                p, n = _bg_px(sc, 'bg1', x, y)
                if n != key:
                    c = pal[p * 16 + n]
            for (sx, sy, tile, p, hf, vf) in sprites:
                if 0 <= x - sx <= 15 and 0 <= y - sy <= 15:
                    col, r = x - sx, y - sy
                    col = 15 - col if hf else col
                    r = 15 - r if vf else r
                    n = _tile_px(vram, tile, r, col)
                    if n != key:
                        c = pal[p * 16 + n]
            row.append(c)
        img.append(row)
    return img
