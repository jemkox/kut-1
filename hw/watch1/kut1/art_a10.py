#!/usr/bin/env python3
"""art_a10.py — the Turkic silkscreen art on the A10 boards (kut1/dfm/P129 main board, kut1/flex back flex).

    python3 hw/watch1/kut1/art_a10.py main
    python3 hw/watch1/kut1/art_a10.py flex
    python3 hw/watch1/kut1/art_a10.py          # both, one process each (pcbnew: one LoadBoard per process)

The motifs and the drawing code are gen/art.py's (the donor boards' art). The A10 boards place their
parts differently, so instead of fixed spots each motif is fitted into the free silkscreen
space of the board it goes on: pads and part bodies (courtyard or Fab outline; with 0.2 mm around them), existing silkscreen, the board edge
(art stays inside r 18.5 mm on the main board, clear of the clamped rim) and, on the flex, the outline,
the optical mask ring and the tail fold. Motifs are placed largest first, each at the free position
nearest the spot it prefers, turned by whichever of 0/90/180/270 degrees fits. Long lines of runes
are straight (the donor board set them along the rim).
"""
import math
import os
import sys

import numpy as np
import pcbnew
from PIL import Image, ImageDraw
from scipy import ndimage
from scipy.signal import fftconvolve

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "gen"))
import art  # noqa: E402

MAIN = os.environ.get("ART_MAIN") or os.path.join(HERE, "dfm", "P129", "watch1.kicad_pcb")
FLEX = os.environ.get("ART_FLEX") or os.path.join(HERE, "flex", "backflex.kicad_pcb")
GPX = 20                    # occupancy grid, pixels per mm
MARGIN = 0.2                # mm kept clear around pads and silkscreen
MM = pcbnew.FromMM
RIM = 18.5                  # main board: no art beyond this radius
WX, WY = 0.70, -1.60        # optical window centre on the flex


def text_img(chars, height):
    """a line of runes as a bitmap (art.word's canvas), first rune at the right"""
    imgs = [art.glyph(ch, height) for ch in chars]
    gap = 0.12
    w = sum(im.size[0] for im in imgs) / art.PX + gap * (len(imgs) - 1)
    hgt = max(im.size[1] for im in imgs)
    canvas = Image.new("L", (int(w * art.PX) + 2, hgt), 0)
    x = canvas.width
    for im in imgs:
        x -= im.size[0]
        canvas.paste(im, (x, hgt - im.size[1]))
        x -= int(gap * art.PX)
    return canvas


def stack(*imgs, gap_mm=0.5):
    """bitmaps one under the other, centred"""
    w = max(i.size[0] for i in imgs)
    h = sum(i.size[1] for i in imgs) + int(gap_mm * art.PX) * (len(imgs) - 1)
    out = Image.new("L", (w, h), 0)
    y = 0
    for i in imgs:
        out.paste(i, ((w - i.size[0]) // 2, y))
        y += i.size[1] + int(gap_mm * art.PX)
    return out


class Grid:
    """occupancy of one board side, board mm from its centre (x right, y down), GPX per mm"""

    def __init__(self, x0, y0, x1, y1):
        self.x0, self.y0 = x0, y0
        self.w, self.h = int((x1 - x0) * GPX), int((y1 - y0) * GPX)
        self.occ = np.zeros((self.h, self.w), bool)

    def px(self, x, y):
        return ((x - self.x0) * GPX, (y - self.y0) * GPX)

    def polygon(self, pts, fill=True):
        im = Image.new("L", (self.w, self.h), 0)
        ImageDraw.Draw(im).polygon([self.px(x, y) for x, y in pts], fill=255)
        m = np.array(im) > 0
        return m

    def block(self, mask):
        self.occ |= mask

    def finish(self):
        """dilate by MARGIN"""
        self.occ = ndimage.distance_transform_edt(~self.occ) < MARGIN * GPX


def collect(board, side, grid):
    """block pads, silkscreen and texts of one side (F or B). Call before adding art"""
    cu = pcbnew.F_Cu if side == "F" else pcbnew.B_Cu
    silk = pcbnew.F_SilkS if side == "F" else pcbnew.B_SilkS
    for fp in board.GetFootprints():
        for pad in fp.Pads():
            if not pad.IsOnLayer(cu):
                continue
            ol = pad.GetEffectivePolygon(cu, pcbnew.ERROR_OUTSIDE).Outline(0)
            pts = [(ol.CPoint(i).x / 1e6 - 100, ol.CPoint(i).y / 1e6 - 100) for i in range(ol.PointCount())]
            if pad.GetAttribute() == pcbnew.PAD_ATTRIB_NPTH or pad.GetDrillSizeX() > 0:
                pass
            grid.block(grid.polygon(pts))
        for g in fp.GraphicalItems():
            if g.GetLayer() == silk:
                bb = g.GetBoundingBox()
                x0, y0, x1, y1 = (bb.GetLeft() / 1e6 - 100, bb.GetTop() / 1e6 - 100,
                                  bb.GetRight() / 1e6 - 100, bb.GetBottom() / 1e6 - 100)
                if g.GetClass() == "PCB_TEXT" and not g.IsVisible():
                    continue
                grid.block(grid.polygon([(x0, y0), (x1, y0), (x1, y1), (x0, y1)]))
        for t in (fp.Reference(), fp.Value()):
            if t.GetLayer() == silk and t.IsVisible():
                bb = t.GetBoundingBox()
                grid.block(grid.polygon([(bb.GetLeft() / 1e6 - 100, bb.GetTop() / 1e6 - 100),
                                         (bb.GetRight() / 1e6 - 100, bb.GetTop() / 1e6 - 100),
                                         (bb.GetRight() / 1e6 - 100, bb.GetBottom() / 1e6 - 100),
                                         (bb.GetLeft() / 1e6 - 100, bb.GetBottom() / 1e6 - 100)]))
    # the parts' bodies: art under a package (a BGA above all) lifts it and hides in the solder
    # joints, and nobody sees it anyway. Courtyard if the footprint has one, else its Fab outline.
    crt = pcbnew.F_CrtYd if side == "F" else pcbnew.B_CrtYd
    fab = pcbnew.F_Fab if side == "F" else pcbnew.B_Fab
    for fp in board.GetFootprints():
        if not any(p.IsOnLayer(cu) for p in fp.Pads()) or fp.GetLayer() != cu:
            continue
        cy = fp.GetCourtyard(crt)
        if cy.OutlineCount():
            for i in range(cy.OutlineCount()):
                ol = cy.Outline(i)
                grid.block(grid.polygon([(ol.CPoint(j).x / 1e6 - 100, ol.CPoint(j).y / 1e6 - 100)
                                         for j in range(ol.PointCount())]))
            continue
        xs, ys = [], []
        for g in fp.GraphicalItems():
            if g.GetLayer() == fab:
                bb = g.GetBoundingBox()
                xs += [bb.GetLeft() / 1e6 - 100, bb.GetRight() / 1e6 - 100]
                ys += [bb.GetTop() / 1e6 - 100, bb.GetBottom() / 1e6 - 100]
        if xs:
            grid.block(grid.polygon([(min(xs), min(ys)), (max(xs), min(ys)), (max(xs), max(ys)), (min(xs), max(ys))]))
    for d in board.GetDrawings():
        grp = d.GetParentGroup()
        if grp is not None and grp.GetName() == art.GROUP:
            continue            # the old art is replaced, so it does not count as occupied
        if d.GetLayer() == silk:
            bb = d.GetBoundingBox()
            grid.block(grid.polygon([(bb.GetLeft() / 1e6 - 100, bb.GetTop() / 1e6 - 100),
                                     (bb.GetRight() / 1e6 - 100, bb.GetTop() / 1e6 - 100),
                                     (bb.GetRight() / 1e6 - 100, bb.GetBottom() / 1e6 - 100),
                                     (bb.GetLeft() / 1e6 - 100, bb.GetBottom() / 1e6 - 100)]))


def mask_of(img, rot, mirror):
    """the motif's ink as it will lie on the grid (rotated by rot like art.at, mirrored for the B side)"""
    im = img.rotate(-rot, expand=True, resample=Image.NEAREST)
    if mirror:
        im = im.transpose(Image.FLIP_LEFT_RIGHT)
    w, h = max(1, round(im.size[0] * GPX / art.PX)), max(1, round(im.size[1] * GPX / art.PX))
    small = im.resize((w, h), Image.BOX)
    return np.array(small) > 6


def fit(grid, img, mirror, anchor, rots=(0, 90, 180, 270)):
    """best free centre (mm) and rotation for a motif, nearest the anchor; None if it does not fit"""
    best = None
    occ = grid.occ.astype(np.float32)
    ys, xs = np.mgrid[0:grid.h, 0:grid.w]
    for rot in rots:
        m = mask_of(img, rot, mirror)
        if m.shape[0] >= grid.h or m.shape[1] >= grid.w:
            continue
        # a hit count of 0 at every offset where the motif's ink touches nothing
        hits = fftconvolve(occ, m[::-1, ::-1].astype(np.float32), mode="valid")
        ok = hits < 0.5
        if not ok.any():
            continue
        iy, ix = np.nonzero(ok)
        cx = grid.x0 + (ix + m.shape[1] / 2) / GPX
        cy = grid.y0 + (iy + m.shape[0] / 2) / GPX
        d = np.hypot(cx - anchor[0], cy - anchor[1])
        k = int(np.argmin(d))
        if best is None or d[k] < best[0]:
            best = (float(d[k]), float(cx[k]), float(cy[k]), rot, m, int(iy[k]), int(ix[k]))
    return best


def place(board, group, grid, img, layer, anchor, name, rots=(0, 90, 180, 270)):
    mirror = layer == pcbnew.B_SilkS
    r = fit(grid, img, mirror, anchor, rots)
    if r is None:
        print(f"  {name}: NO FREE SPOT")
        return False
    _, cx, cy, rot, m, iy, ix = r
    art.add(board, group, art.outline(img, art.at(cx, cy, mirror, rot)), layer)
    # keep later motifs clear of this one
    g = int(0.4 * GPX)
    mm = ndimage.binary_dilation(np.pad(m, g), iterations=g)       # pad first: without it the mask was cut off and shifted
    h, w = mm.shape
    y0, x0 = max(0, iy - g), max(0, ix - g)
    mm = mm[y0 - iy + g:, x0 - ix + g:]; h, w = mm.shape
    sub = grid.occ[y0:y0 + h, x0:x0 + w]
    grid.occ[y0:y0 + h, x0:x0 + w] = sub | mm[:sub.shape[0], :sub.shape[1]]
    print(f"  {name}: at ({cx:.2f}, {cy:.2f}) mm, turned {rot} deg, {'back' if mirror else 'front'}")
    return True


def clear_art(board):
    art.clear(board)


def main_board():
    board = pcbnew.LoadBoard(MAIN)
    F, B = pcbnew.F_SilkS, pcbnew.B_SilkS
    grids = {}
    for side in ("F", "B"):
        g = Grid(-20, -20, 20, 20)
        collect(board, side, g)
        yy, xx = np.mgrid[0:g.h, 0:g.w]
        r = np.hypot(g.x0 + xx / GPX, g.y0 + yy / GPX)
        g.block(r > RIM)
        g.finish()
        grids[side] = g
        print(f"{side} side: {100 * (~g.occ).mean() / (math.pi * RIM ** 2 / 1600):.0f} % of the disc free for silkscreen")
    clear_art(board)
    group = art.new_group(board)
    # display side (F), largest first
    f = grids["F"]
    # the Kül Tigin opening in its two halves: "üze kök teŋri" (above, the blue sky) and "asra yagız yer" (below, the brown earth)
    place(board, group, f, text_img(art.line("uze", "kok", "tengri"), 0.72), F, (-8, 16), "Kül Tigin: üze kök teŋri")
    place(board, group, f, text_img(art.line("asra", "yagiz", "yer"), 0.72), F, (-8, 14), "Kül Tigin: asra yagız yer")
    later = []                  # motifs with no room on the crowded display side go to the battery side
    if not place(board, group, f, text_img(art.line("kut", "umay", "otuken"), 0.72), F, (10, 14), "kut : Umay : Ötüken"):
        later.append((text_img(art.line("kut", "umay", "otuken"), 0.72), (8, 14), "kut : Umay : Ötüken"))
    place(board, group, f, art.wolf(3.2), F, (0, -8), "Bozkurt")
    if not place(board, group, f, stack(art.sun_and_sky(2.4, 0), text_img(art.W["tengri"], 0.76)), F, (-9, -9), "Kün over teŋri"):
        later.append((stack(art.sun_and_sky(2.4, 0), text_img(art.W["tengri"], 0.76)), (-9, 6), "Kün over teŋri"))
    # battery side (B, read from below)
    b = grids["B"]
    place(board, group, b, art.world_tree(9.0), B, (-2, -2), "world tree", rots=(0,))
    place(board, group, b, art.wolf(6.5), B, (10, 8), "Bozkurt (large)", rots=(0,))
    place(board, group, b, text_img(art.W["tengri"], 0.72), B, (12, 6), "teŋri")
    place(board, group, b, text_img(art.W["bori"], 0.72), B, (-6, 16), "böri")
    place(board, group, b, text_img(art.W["otuken"], 0.72), B, (-12, -10), "Ötüken")
    for img, anchor, name in later:
        place(board, group, b, img, B, anchor, name + " (moved to the battery side)")
    pcbnew.SaveBoard(MAIN, board)
    print(f"main board: {art.ADDED[0]} silkscreen outlines")


def flex_board():
    board = pcbnew.LoadBoard(FLEX)
    F, B = pcbnew.F_SilkS, pcbnew.B_SilkS
    outline = None
    for d in board.GetDrawings():
        if d.GetLayer() == pcbnew.Edge_Cuts:
            outline = d.GetPolyShape().Outline(0)
    pts = [(outline.CPoint(i).x / 1e6 - 100, outline.CPoint(i).y / 1e6 - 100) for i in range(outline.PointCount())]
    xs, ys = [p[0] for p in pts], [p[1] for p in pts]
    grids = {}
    for side in ("F", "B"):
        g = Grid(min(xs) - 1, min(ys) - 1, max(xs) + 1, max(ys) + 1)
        collect(board, side, g)
        inside = g.polygon(pts)
        g.block(ndimage.distance_transform_edt(inside) < 0.45 * GPX)      # 0.45 mm in from the cut edge, and outside it
        g.finish()
        grids[side] = g
    # skin side (B, seen through the window): keep off the optical mask ring around the sensor
    yy, xx = np.mgrid[0:grids["B"].h, 0:grids["B"].w]
    X = grids["B"].x0 + xx / GPX
    Y = grids["B"].y0 + yy / GPX
    grids["B"].block((np.abs(X - WX) < 2.2) & (np.abs(Y - WY) < 2.9))
    grids["B"].block(np.hypot(X - WX, Y - WY) > 7.3)                   # only the disc the window shows
    clear_art(board)
    group = art.new_group(board)
    print("skin side (B):")
    b = grids["B"]
    place(board, group, b, art.wolf(4.2), B, (WX + 3.0, WY + 5.0), "Bozkurt")
    place(board, group, b, text_img(art.W["umay"], 0.9), B, (WX - 3.0, WY + 5.5), "Umay")
    place(board, group, b, text_img(art.W["tengri"], 0.9), B, (WX + 4.5, WY - 4.5), "teŋri")
    print("battery side (F):")
    f = grids["F"]
    place(board, group, f, text_img(art.W["kut"], 1.25), F, (0.0, -12.0), "kut")
    pcbnew.SaveBoard(FLEX, board)
    print(f"flex: {art.ADDED[0]} silkscreen outlines")


if __name__ == "__main__":
    if sys.argv[1:] == ["main"]:
        main_board()
        os._exit(0)
    elif sys.argv[1:] == ["flex"]:
        flex_board()
        os._exit(0)
    else:
        import subprocess
        for which in ("main", "flex"):
            subprocess.run([sys.executable, __file__, which], check=True)
