#!/usr/bin/env python3
# w1_assets.py — the `assets` partition (contract §9.2, D-8 format v1:
# common/w1assets/w1_assets.h): the index on logical page 0, then each asset
# from its own 256 KB block, laid out skip-bad-block.
#   w1_assets.py -o OUT [--bad 3,7] [--base 0x9000000 --into]
#                --game ID:FILE[:NAME] [--game ...] [--esp-game ID:FILE[:NAME]]
# --game: a Game Boy / Game Boy Color ROM for the GBC1 console image; the name
#   defaults to the ROM header's title (0134h-0143h). --esp-game: a game the
#   ESP32 runs itself (no console image). IDs are numbers, unique, not 0.
# OUT is the partition as the NAND holds it, from 0x0900_0000 (tb/spinand_model:
# +nand_img=OUT +nand_at=150994944); --bad lists absolute block numbers left
# FFh (bad). --base / --into as in w1_image.py: OUT starts at NAND byte BASE,
# the partition goes in at 0x0900_0000 - BASE of an existing OUT.
# Game ROMs are never part of the repository: this packs your own dumps.
import argparse, struct, zlib

PAGE, BLOCK, PART = 4096, 64 * 4096, 0x09000000
KIND_GB, KIND_ESP = 1, 2

ap = argparse.ArgumentParser()
ap.add_argument('-o', required=True)
ap.add_argument('--game', action='append', default=[])
ap.add_argument('--esp-game', action='append', default=[])
ap.add_argument('--bad', default='')
ap.add_argument('--base', type=lambda v: int(v, 0), default=None)
ap.add_argument('--into', action='store_true')
a = ap.parse_args()

def parse(spec, kind):
    parts = spec.split(':', 2)
    aid, data = int(parts[0], 0), open(parts[1], 'rb').read()
    name = parts[2] if len(parts) > 2 else ''
    if not name and kind == KIND_GB and len(data) >= 0x150:
        name = data[0x134:0x144].split(b'\0')[0].decode('ascii', 'replace').strip().title()
    assert aid != 0, 'asset id 0 is not allowed'
    return aid, kind, data, name or ('game %d' % aid)

assets = [parse(g, KIND_GB) for g in a.game] + [parse(g, KIND_ESP) for g in a.esp_game]
assert len({x[0] for x in assets}) == len(assets), 'asset ids must be unique'
assert len(assets) <= 63, 'at most 63 assets'

# logical layout: the index in block 0, each asset from the next free block
entries, body, lblock = b'', bytearray(), 1
for aid, kind, data, name in assets:
    image_id = int.from_bytes(b'GBC1', 'little') if kind == KIND_GB else 0
    entries += struct.pack('<IBBHIIII40s', aid, kind, 0, 0, image_id, lblock * BLOCK, len(data),
                           zlib.crc32(data) & 0xFFFFFFFF, name.encode()[:40])
    pad = (-len(data)) % BLOCK
    body += data + b'\xff' * pad
    lblock += (len(data) + pad) // BLOCK
hdr = struct.pack('<IHHIIIIIIII20x', 0x4D493157, 1, 3, len(entries),
                  zlib.crc32(entries) & 0xFFFFFFFF, 1, 0x01000000, 0, 0, 0,
                  int.from_bytes(b'AIDX', 'little'))
hdr += struct.pack('<I', zlib.crc32(hdr) & 0xFFFFFFFF)
index = hdr + entries
logical = index + b'\xff' * (BLOCK - len(index)) + body

bad = {int(b) for b in a.bad.split(',') if b}
out, blk, rest = bytearray(), PART // BLOCK, logical
while rest:
    if blk in bad:
        out += b'\xff' * BLOCK
    else:
        out += rest[:BLOCK]
        rest = rest[BLOCK:]
    blk += 1

if a.base is None:
    open(a.o, 'wb').write(out)
else:
    region = bytearray(open(a.o, 'rb').read()) if a.into else bytearray()
    at = PART - a.base
    if len(region) < at + len(out):
        region += b'\xff' * (at + len(out) - len(region))
    region[at:at + len(out)] = out
    open(a.o, 'wb').write(region)
for aid, kind, data, name in assets:
    print('asset %d: %s, %d bytes (%s)' % (aid, name, len(data), 'GBC1' if kind == KIND_GB else 'ESP32'))
