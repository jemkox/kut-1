#!/usr/bin/env python3
# w1_image.py — a Watch 1 NAND image (contract §9.4): the 64-byte header on
# its own page, the payload from the next page on.
#   w1_image.py IN.bin -o OUT [--type 2] [--load 0x80000000] [--entry ADDR]
#               [--gen N] [--version 0x01000000] [--id HOME]
#               [--part 0xD00000 --bad 53,60] [--corrupt N]
#               [--base 0x500000 --into]
# With --part, OUT is the partition as the NAND holds it, laid out skip-bad-
# block style (§9.2): a block in --bad (absolute block numbers, 256 KB each)
# is left as FFh and the image continues in the next block. tb/spinand_model
# loads it with +nand_img=OUT +nand_at=PART (and +bad=N for the marks).
# With --base B, OUT is a NAND region starting at byte B and the partition
# goes in at PART - B; --into writes it into an existing OUT (several
# partitions in one file, loaded with +nand_at=B), padding with FFh.
# --corrupt N flips one payload byte at offset N after the CRC is taken (to
# test the boot ROM's check).
import argparse, struct, zlib

ap = argparse.ArgumentParser()
ap.add_argument('bin')
ap.add_argument('-o', required=True)
ap.add_argument('--type', type=int, default=2)
ap.add_argument('--load', type=lambda v: int(v, 0), default=0x80000000)
ap.add_argument('--entry', type=lambda v: int(v, 0), default=None)
ap.add_argument('--gen', type=int, default=1)
ap.add_argument('--version', type=lambda v: int(v, 0), default=0x01000000)
ap.add_argument('--id', default='')
ap.add_argument('--part', type=lambda v: int(v, 0), default=None)
ap.add_argument('--bad', default='')
ap.add_argument('--corrupt', type=int, default=None)
ap.add_argument('--base', type=lambda v: int(v, 0), default=None)
ap.add_argument('--into', action='store_true')
a = ap.parse_args()

PAGE, BLOCK = 4096, 64 * 4096
payload = bytearray(open(a.bin, 'rb').read())
fw = a.type == 2
image_id = int.from_bytes(a.id.encode().ljust(4, b'\0')[:4], 'little') if a.id else 0
hdr = struct.pack('<IHHIIIIIIII20x', 0x4D493157, 1, a.type, len(payload),
                  zlib.crc32(payload) & 0xFFFFFFFF, a.gen, a.version, 0,
                  a.load if fw else 0, (a.entry if a.entry is not None else a.load) if fw else 0,
                  image_id)
hdr += struct.pack('<I', zlib.crc32(hdr) & 0xFFFFFFFF)
assert len(hdr) == 64
if a.corrupt is not None:
    payload[a.corrupt] ^= 0x01
img = hdr + b'\xff' * (PAGE - 64) + payload

if a.part is None:
    open(a.o, 'wb').write(img)
else:
    bad = {int(b) for b in a.bad.split(',') if b}
    out, blk, rest = bytearray(), a.part // BLOCK, img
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
        whole = bytearray(open(a.o, 'rb').read()) if a.into else bytearray()
        at = a.part - a.base
        if len(whole) < at + len(out):
            whole += b'\xff' * (at + len(out) - len(whole))
        whole[at:at + len(out)] = out
        open(a.o, 'wb').write(whole)
print(f'{a.o}: {len(payload)} payload bytes, crc32 {zlib.crc32(bytes(payload)) & 0xFFFFFFFF:08x}'
      + (f', partition at {a.part:#x}, bad blocks {sorted(bad)}' if a.part is not None else ''))
