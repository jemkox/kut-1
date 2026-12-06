#!/usr/bin/env python3
"""make_kut_logo.py — KUT-1's start-up screen as LVGL 9 images
(esp32/src/kut_logo.c), the whole 466 x 466 round panel:

- kut_ring (white): a ring of Göktürk runes around the edge between two
  rules, all the way round: kök türük budun (the Kök Türk people), teŋri,
  kut, böri, Umay, Ötüken, and the Kül Tigin inscription's opening, "üze
  kök teŋri asra yagız yer" (when the blue sky above and the brown earth
  below were made); and under the wolf the watch's name in runes only,
  "kut : bir" (KUT-1: Old Turkic writes numbers as words);
- kut_wolf (kök, the Göktürk flag's sky blue): Bozkurt howling at the sky (a public-domain
  silhouette, hw/watch1/art/README.md).

    python3 tools/make_kut_logo.py

Each is an A8 image (alpha only): LVGL draws it in its image_recolor
colour (lite.c), so the full screen costs one byte a pixel. The runes read
right to left, as on the stones; font: Noto Sans Old Turkic (free),
rendered here, so the watch needs none.
"""
import math
import os
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "hw", "watch1", "gen"))
from art import SEP, W, howl, line  # noqa: E402

OUT = os.path.join(HERE, "..", "esp32", "src", "kut_logo.c")
PREVIEW = os.path.join(HERE, "..", "hw", "watch1", "kut1_logo_screen.png")
RUNES = "/usr/share/fonts/truetype/noto/NotoSansOldTurkic-Regular.ttf"
N = 466                         # the panel
SS = 3                          # drawn big, then shrunk: smooth edges
KOK_BLUE = (0x5D, 0xB8, 0xEE)  # kök: the Göktürk flag's sky blue (Commons, Flag of the Göktürks Khaganate.svg)
WHITE = (0xFF, 0xFF, 0xFF)
WOLF_H = 236                    # the wolf's height on the panel, px
WOLF_Y = -22                    # its centre, px below the panel's centre
NAME_Y = 134                    # "kut : bir" (KUT-1 in runes), its centre below the panel's


def big(n):
    return Image.new("L", (n * SS, n * SS), 0)


def ring():
    img = big(N)
    d = ImageDraw.Draw(img)
    c = N * SS / 2
    r_out, r_in = 225 * SS, 187 * SS
    for r in (r_out, r_in):
        d.ellipse((c - r, c - r, c + r, c + r), outline=255, width=3 * SS)
    chars = line("kok", "turuk", "budun", "tengri", "kut", "bori", "umay", "otuken",
                 "uze", "kok", "tengri", "asra", "yagiz", "yer")
    font = ImageFont.truetype(RUNES, 30 * SS)
    glyphs = []
    for ch in chars:
        g = Image.new("L", (60 * SS, 60 * SS), 0)
        gd = ImageDraw.Draw(g)
        if ch == SEP:
            for dy in (-7, 7):
                y = 30 * SS + dy * SS
                gd.ellipse((27 * SS, y - 3 * SS, 33 * SS, y + 3 * SS), fill=255)
        else:
            gd.text((30 * SS, 30 * SS), ch, font=font, fill=255, anchor="mm")
        glyphs.append(g.crop(g.getbbox()))
    rr = (r_out + r_in) / 2
    total = sum(g.width for g in glyphs)
    span = 2 * math.pi * rr
    space = (span - total) / len(glyphs)                  # spread to fill the ring
    # tops outward; right to left, so from 12 o'clock the line runs
    # anticlockwise all the way round
    pos = space / 2
    start = 270.0                                         # degrees clockwise from 3 o'clock
    for g in glyphs:
        th = start - math.degrees((pos + g.width / 2) / rr)
        rot = g.rotate(-(th + 90), expand=True, resample=Image.BICUBIC)
        layer = big(N)
        layer.paste(rot, (int(c + rr * math.cos(math.radians(th)) - rot.width / 2),
                          int(c + rr * math.sin(math.radians(th)) - rot.height / 2)))
        img = ImageChops.lighter(img, layer)
        pos += g.width + space
    d = ImageDraw.Draw(img)
    # KUT-1 in runes only: kut : bir (Old Turkic writes numbers as words; bir, one,
    # is b-i-r), right to left, so drawn from the last rune leftwards
    chars = list(W["kut"]) + [SEP] + ["\U00010C0B", "\U00010C03", "\U00010C3C"]
    font = ImageFont.truetype(RUNES, 46 * SS)
    gap = 8 * SS
    widths = [14 * SS if ch == SEP else d.textbbox((0, 0), ch, font=font)[2] - d.textbbox((0, 0), ch, font=font)[0]
              for ch in chars]
    x = c + (sum(widths) + gap * (len(chars) - 1)) / 2
    y = c + NAME_Y * SS
    for ch, w in zip(chars, widths):
        x -= w
        if ch == SEP:
            for dy in (-10, 10):
                d.ellipse((x + w / 2 - 4 * SS, y + dy * SS - 4 * SS, x + w / 2 + 4 * SS, y + dy * SS + 4 * SS),
                          fill=255)
        else:
            d.text((x + w / 2, y), ch, font=font, fill=255, anchor="mm")
        x -= gap
    return img.resize((N, N), Image.LANCZOS)


def c_image(name, img):
    px = list(img.getdata())
    rows = [", ".join(f"0x{b:02x}" for b in px[i:i + 16]) for i in range(0, len(px), 16)]
    body = "\n".join("\t" + r + "," for r in rows)
    return f"""static const uint8_t {name}_px[] = {{
{body}
}};

const lv_image_dsc_t {name} = {{
	.header = {{
		.magic = LV_IMAGE_HEADER_MAGIC,
		.cf = LV_COLOR_FORMAT_A8,
		.w = {img.width},
		.h = {img.height},
		.stride = {img.width},
	}},
	.data_size = sizeof({name}_px),
	.data = {name}_px,
}};
"""


def main():
    imgs = {"kut_ring": ring(), "kut_wolf": howl(WOLF_H)}
    src = f"""/*
 * kut_logo.c — KUT-1's start-up screen (generated by tools/make_kut_logo.py:
 * edit that, not this file). Alpha-only images, coloured by lite.c: the
 * rune ring and the name in runes ({N} x {N}, white), Bozkurt howling (the
 * Göktürk flag's sky blue). The wolf: a CC0 silhouette (hw/watch1/art).
 * SPDX-License-Identifier: Apache-2.0
 */
#include <lvgl.h>

""" + "\n".join(c_image(k, v) for k, v in imgs.items())
    open(OUT, "w").write(src)
    prev = Image.new("RGB", (N, N), (0, 0, 0))     # a colour preview of the screen

    def put(img, colour, dx, dy):
        prev.paste(Image.new("RGB", img.size, colour),
                   ((N - img.width) // 2 + dx, (N - img.height) // 2 + dy), img)
    put(imgs["kut_ring"], WHITE, 0, 0)
    put(imgs["kut_wolf"], KOK_BLUE, 0, WOLF_Y)
    mask = Image.new("L", (N, N), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, N - 1, N - 1), fill=255)
    out = Image.new("RGB", (N, N), (40, 40, 40))
    out.paste(prev, (0, 0), mask)
    out.save(PREVIEW)
    size = sum(i.width * i.height for i in imgs.values())
    print(f"{OUT}: {', '.join(f'{k} {v.width}x{v.height}' for k, v in imgs.items())}; {size} bytes")


if __name__ == "__main__":
    main()
