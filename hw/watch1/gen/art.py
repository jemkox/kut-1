#!/usr/bin/env python3
"""art.py — Turkic mythology on the silkscreen (watch1 generator; run last,
after finish.py, and again after any change that moves parts).

    python3 hw/watch1/gen/art.py

Everything goes where no part sits (the free spots found on the placed
board) and is drawn as filled outlines, so the Gerbers carry it without the
font. Strokes are thickened to JLCPCB's 0.15 mm silkscreen minimum.

Main board, display side:
- along the rim, 4 to 6 o'clock: the opening of the Kül Tigin inscription
  (Orkhon, 732), "üze kök teŋri asra yagız yer" — "when the blue sky above
  and the brown earth below were made";
- along the rim, 2 to 3 o'clock: kut : Umay : Ötüken — the blessing Tengri
  grants, the mother goddess who guards life and children, and the sacred
  forest-mountain of the Göktürk khagans;
- Kün, the eight-rayed sun of Göktürk art, over teŋri (the sky god);
- Bozkurt howling at the sky (a public-domain silhouette, art/README.md).
Main board, battery side:
- the world tree (Ulu Kayın, Bayterek): roots in the earth, crown in the
  sky, with the sun and the moon (Kün and Ay) in its branches, inside the
  antenna's keep-out (silkscreen is ink, not copper);
- along the rim: teŋri, böri (the wolf) and Ötüken.
Back flex, skin side (seen through the caseback window): Bozkurt howling
at the sky; Umay's name beside the heart-rate sensor, which keeps watch
over the wearer's life the way she does; teŋri between the sensors.

The runes read right to left, as cut in the stones; the words are split by
the inscriptions' two-dot separator. Font: Noto Sans Old Turkic (SIL OFL),
rendered here only.
"""
import math
import os
import sys

import pcbnew
from PIL import Image, ImageDraw, ImageFilter, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

MAIN = os.path.normpath(os.path.join(HERE, "..", "watch1.kicad_pcb"))
FLEX = os.path.normpath(os.path.join(HERE, "..", "backflex", "backflex.kicad_pcb"))
RUNES = "/usr/share/fonts/truetype/noto/NotoSansOldTurkic-Regular.ttf"
CX, CY = 100.0, 100.0
PX = 80                         # raster pixels per mm
STROKE = 0.16                   # thinnest line after thickening, mm
GROUP = "turkic art"
MM = pcbnew.FromMM
SEP = ":"                       # drawn as the stones' two dots, not a font glyph

# the words, in reading order (each string is a word's runes, first rune first)
W = {
    "uze": "\U00010C07\U00010C14\U00010C00",
    "kok": "\U00010C1A\U00010C07\U00010C1A",
    "tengri": "\U00010C45\U00010C2D\U00010C3C\U00010C03",
    "asra": "\U00010C00\U00010C3D\U00010C3A\U00010C00",
    "yagiz": "\U00010C16\U00010C0D\U00010C14",
    "yer": "\U00010C18\U00010C3C",
    "kut": "\U00010C38\U00010C06\U00010C43",
    "umay": "\U00010C06\U00010C22\U00010C16",
    "otuken": "\U00010C07\U00010C45\U00010C1C\U00010C24",
    "bori": "\U00010C0B\U00010C07\U00010C3C\U00010C03",
    "turuk": "\U00010C45\U00010C07\U00010C3C\U00010C1C",
    "budun": "\U00010C09\U00010C06\U00010C11\U00010C23",
}

# Bozkurt howling at the sky: a public-domain silhouette (art/README.md)
HOWL = os.path.normpath(os.path.join(HERE, "..", "art", "howling_wolf_cc0.png"))


def howl(height_px):
    """the howling wolf's alpha, cropped, height_px tall"""
    a = Image.open(HOWL).getchannel("A")
    a = a.crop(a.getbbox())
    w = round(a.width * height_px / a.height)
    return a.resize((w, height_px), Image.LANCZOS)


def line(*words):
    return [ch for i, w in enumerate(words) for ch in ((SEP,) if i else ()) + tuple(W[w])]


# ------------------------------------------------------------ raster to copper-free outlines

def thicken(img, size):
    """grow the strokes until the thinnest is STROKE wide (measured on the
    plain vertical stroke of the rune I at the same size)"""
    need = int(round(STROKE * PX))
    probe = Image.new("L", (size * 2, size * 2), 0)
    ImageDraw.Draw(probe).text((size // 2, size // 2), W["tengri"][3], font=FONT_CACHE[size], fill=255)
    x0, y0, x1, y1 = probe.getbbox()
    have = sum(probe.getpixel((x, (y0 + y1) // 2)) > 127 for x in range(x0, x1))
    grow = need - have
    if grow > 0:
        img = img.filter(ImageFilter.MaxFilter(2 * ((grow + 1) // 2) + 1))
    return img


FONT_CACHE = {}


def glyph(ch, height):
    """one rune (or the separator) as a bitmap, PX per mm; its ink box"""
    size = int(height * PX / 0.72)          # the runes stand ~0.72 em tall
    if size not in FONT_CACHE:
        FONT_CACHE[size] = ImageFont.truetype(RUNES, size)
    img = Image.new("L", (size * 2, size * 2), 0)
    d = ImageDraw.Draw(img)
    if ch == SEP:
        r = STROKE * PX * 0.7
        for y in (0.35, 0.75):
            cx, cy = size // 2, size // 2 + y * size * 0.7
            d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    else:
        d.text((size // 2, size // 2), ch, font=FONT_CACHE[size], fill=255)
        img = thicken(img, size)
    return img.point(lambda v: 255 if v > 127 else 0).crop(img.getbbox())


def runs(img):
    """the bitmap as rectangles (x0, y0, x1, y1) in pixels: runs per row,
    merged down the rows where they repeat"""
    w, h = img.size
    px = img.load()
    open_, out = {}, []
    for y in range(h + 1):
        row = set()
        if y < h:
            x = 0
            while x < w:
                if px[x, y]:
                    x0 = x
                    while x < w and px[x, y]:
                        x += 1
                    row.add((x0, x))
                x += 1
        for k in list(open_):
            if k not in row:
                out.append((k[0], open_.pop(k), k[1], y))
        for k in row:
            open_.setdefault(k, y)
    return out


def outline(img, place):
    """the bitmap's ink as one fractured polygon set; place(u, v) maps a
    point in mm (from the bitmap's centre, v down) to board mm"""
    ps = pcbnew.SHAPE_POLY_SET()
    w, h = img.size
    for x0, y0, x1, y1 in runs(img):
        ps.NewOutline()
        for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1)):
            bx, by = place((x - w / 2) / PX, (y - h / 2) / PX)
            ps.Append(MM(bx), MM(by))
    ps.Simplify()
    ps.Fracture()
    return ps


ADDED = [0]


def add(board, group, ps, layer):
    ADDED[0] += ps.OutlineCount()
    for i in range(ps.OutlineCount()):
        s = pcbnew.PCB_SHAPE(board, pcbnew.SHAPE_T_POLY)
        one = pcbnew.SHAPE_POLY_SET()
        one.AddOutline(ps.COutline(i))
        s.SetPolyShape(one)
        s.SetFilled(True)
        s.SetWidth(0)
        s.SetLayer(layer)
        board.Add(s)
        group.AddItem(s)


def at(cx, cy, mirror, rot=0.0):
    """maps bitmap mm to board mm: centred on (cx, cy) from the board centre,
    turned by rot degrees; mirrored for the battery side, which is read
    from below"""
    c, s = math.cos(math.radians(rot)), math.sin(math.radians(rot))

    def f(u, v):
        x, y = u * c - v * s, u * s + v * c
        return (CX + cx - x, CY + cy + y) if mirror else (CX + cx + x, CY + cy + y)
    return f


# ------------------------------------------------------------ the motifs

def ring(board, group, chars, a0, a1, r, height, layer):
    """runes along the rim between a0 and a1 (degrees clockwise from 3
    o'clock, as seen from the side they are printed on), tops outward,
    centred in the arc; right to left, so the first rune is clockwise-most"""
    mirror = layer == pcbnew.B_SilkS
    imgs = [glyph(ch, height) for ch in chars]
    gap = 0.12
    widths = [im.size[0] / PX for im in imgs]
    total = sum(widths) + gap * (len(imgs) - 1)
    span = math.radians(a1 - a0) * r
    if total > span:
        raise SystemExit(f"{total:.1f} mm of runes do not fit a {span:.1f} mm arc")
    pos = (span + total) / 2                       # from a0, along the arc, to the first rune's right edge
    for im, w in zip(imgs, widths):
        mid = pos - w / 2
        th = a0 + math.degrees(mid / r)
        x, y = r * math.cos(math.radians(th)), r * math.sin(math.radians(th))
        # (seen from below: the arc's point lies mirrored on the board)
        add(board, group, outline(im, at(-x if mirror else x, y, mirror, th + 90)), layer)
        pos -= w + gap


def word(board, group, chars, cx, cy, height, layer, rot=0.0):
    """a short line of runes, right to left, centred on (cx, cy)"""
    imgs = [glyph(ch, height) for ch in chars]
    gap = 0.12
    w = sum(im.size[0] for im in imgs) / PX + gap * (len(imgs) - 1)
    hgt = max(im.size[1] for im in imgs)
    canvas = Image.new("L", (int(w * PX) + 2, hgt), 0)
    x = canvas.width
    for im in imgs:                                # first rune at the right
        x -= im.size[0]
        canvas.paste(im, (x, hgt - im.size[1]))
        x -= int(gap * PX)
    add(board, group, outline(canvas, at(cx, cy, layer == pcbnew.B_SilkS, rot)), layer)


def sun(d, cx, cy, r, rays=8):
    """Kün: a disc with a ring and rays, in the bitmap's pixels"""
    t = STROKE * PX
    d.ellipse((cx - r * 0.45, cy - r * 0.45, cx + r * 0.45, cy + r * 0.45), fill=255)
    d.ellipse((cx - r * 0.65, cy - r * 0.65, cx + r * 0.65, cy + r * 0.65), outline=255, width=int(t))
    for k in range(rays):
        a = 2 * math.pi * k / rays
        d.line((cx + r * 0.78 * math.cos(a), cy + r * 0.78 * math.sin(a),
                cx + r * math.cos(a), cy + r * math.sin(a)), fill=255, width=int(t * 1.2))


def moon(d, cx, cy, r):
    """Ay: a crescent opening to the right"""
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=255)
    d.ellipse((cx - r * 0.45, cy - r * 1.05, cx + r * 1.5, cy + r * 0.95), fill=0)


def world_tree(size):
    """Ulu Kayın: trunk, three tiers of branches into the sky, roots into the
    earth below a ground line; the sun and the moon in its crown"""
    n = int(size * PX)
    img = Image.new("L", (n, n), 0)
    d = ImageDraw.Draw(img)
    t = int(STROKE * PX * 1.15)
    ground = n * 0.70
    top = n * 0.18
    d.line((n / 2, ground, n / 2, top), fill=255, width=int(t * 1.8))      # trunk

    def branch(x, y, ang, length, depth):
        if depth == 0 or length < STROKE * PX * 2:
            return
        x2, y2 = x + length * math.cos(ang), y - length * math.sin(ang)
        d.line((x, y, x2, y2), fill=255, width=max(t, int(t * (0.6 + depth * 0.25))))
        for da in (-0.5, 0.5):
            branch(x2, y2, ang + da, length * 0.62, depth - 1)

    for k, y in enumerate((0.56, 0.42, 0.28)):
        for side in (-1, 1):
            branch(n / 2, n * y, math.pi / 2 + side * (1.0 - 0.18 * k), n * (0.20 - 0.03 * k), 3)
    for side in (-1, 0, 1):                                                  # roots
        a = -math.pi / 2 + side * 0.75
        d.line((n / 2, ground, n / 2 + n * 0.16 * math.cos(a), ground - n * 0.16 * math.sin(a)),
               fill=255, width=t)
        for s2 in (-1, 1):
            x1, y1 = n / 2 + n * 0.16 * math.cos(a), ground - n * 0.16 * math.sin(a)
            d.line((x1, y1, x1 + n * 0.07 * math.cos(a + s2 * 0.6), y1 - n * 0.07 * math.sin(a + s2 * 0.6)),
                   fill=255, width=t)
    d.line((n * 0.12, ground, n * 0.88, ground), fill=255, width=t)        # the earth
    sun(d, n * 0.84, n * 0.13, n * 0.12)
    moon(d, n * 0.15, n * 0.13, n * 0.09)
    return img


def sun_and_sky(size, height):
    """Kün over teŋri"""
    n = int(size * PX)
    img = Image.new("L", (n, n), 0)
    sun(ImageDraw.Draw(img), n / 2, n * 0.36, n * 0.34, rays=8)
    return img


def wolf(size):
    """Bozkurt howling, size mm tall"""
    return howl(int(size * PX)).point(lambda v: 255 if v > 127 else 0)


# ------------------------------------------------------------ the boards

def clear(board):
    for g in list(board.Groups()):
        if g.GetName() == GROUP:
            for it in list(g.GetItems()):
                board.Remove(it)
            board.Remove(g)


def new_group(board):
    g = pcbnew.PCB_GROUP(board)
    g.SetName(GROUP)
    board.Add(g)
    return g


def main_board():
    board = pcbnew.LoadBoard(MAIN)
    clear(board)
    g = new_group(board)
    F, B = pcbnew.F_SilkS, pcbnew.B_SilkS
    # display side: the free rim arcs and the two free squares (place.py's
    # placement, 2026-12-06)
    ring(board, g, line("uze", "kok", "tengri", "asra", "yagiz", "yer"), 31.5, 104.5, 17.0, 0.75, F)
    ring(board, g, line("kut", "umay", "otuken"), -36.0, 26.0, 17.0, 0.75, F)
    add(board, g, outline(sun_and_sky(3.0, 0), at(-9.7, -11.5, False)), F)
    word(board, g, W["tengri"], -9.7, -9.4, 0.9, F)
    add(board, g, outline(wolf(3.4), at(4.4, -14.0, False)), F)
    # battery side (read from below): the world tree in the antenna's
    # keep-out, three names along the rim
    add(board, g, outline(world_tree(4.6), at(8.1, -11.3, True)), B)
    for words, a0, a1 in ((("tengri",), 9.0, 26.0), (("bori",), 70.0, 90.0), (("otuken",), 324.0, 351.0)):
        # the arcs were found in board angles; seen from below, angle a is 180 - a
        ring(board, g, line(*words), 180 - a1, 180 - a0, 17.0, 0.75, B)
    pcbnew.SaveBoard(MAIN, board)
    print(f"main board: {ADDED[0]} silkscreen outlines")


def flex_board():
    """the skin side, seen through the caseback window: Bozkurt howling,
    Umay right of the temperature sensor, teŋri between the sensors"""
    board = pcbnew.LoadBoard(FLEX)
    clear(board)
    g = new_group(board)
    word(board, g, W["umay"], 7.2, -0.6, 0.9, pcbnew.B_SilkS, 90)
    # Bozkurt howling on the tail's root, inside the window, and teŋri between
    # the two sensors, 1 mm clear of the PPG module's optics
    add(board, g, outline(wolf(4.6), at(0.0, -7.3, True)), pcbnew.B_SilkS)
    word(board, g, W["tengri"], 2.0, -2.0, 0.9, pcbnew.B_SilkS, 90)
    pcbnew.SaveBoard(FLEX, board)
    print("back flex: Umay beside the sensors (skin side)")


if __name__ == "__main__":
    # one board per process: a second LoadBoard in the same process hands
    # back a broken object
    if sys.argv[1:] == ["flex"]:
        flex_board()
    elif sys.argv[1:] == ["main"]:
        main_board()
    else:
        import subprocess
        for which in ("flex", "main"):
            subprocess.run([sys.executable, __file__, which], check=True)
