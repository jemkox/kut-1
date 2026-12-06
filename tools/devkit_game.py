#!/usr/bin/env python3
"""devkit_game.py - a sandbox game for a slot in the ESP32's flash (esp32/src/
devkit_game.c; slot 0 at 0x400000, slot 1 at 0x600000): "W1DK", the FPGA
design's length, its .fs checksum, the game's length and its kind
(little-endian words: 0 the Balatro port's loader packet, 1 a Game Boy ROM
for the devkit console), a 32-byte title, the design at +4 KB as raw bytes
(the .fs bits in order, as tools/fs2bin.py), the game after it at the next
4 KB.

    tools/devkit_game.py [--kind bal|gb] [--title T] DESIGN.fs GAME OUT.bin

A Game Boy game's title comes from its header unless given.
"""
import argparse
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import gowin_checksum  # noqa: E402


def fs_bytes(path):
    """the design as bytes, and the checksum the FPGA wants after it: the
    one openFPGALoader computes (tools/gowin_checksum.py), not the header's
    //CheckSum line (with that one the design reaches DONE but never wakes)"""
    bits = []
    for line in open(path):
        line = line.strip()
        if not line or line.startswith("//"):
            continue
        if set(line) - {"0", "1"} or len(line) % 8:
            sys.exit("%s: not a .fs line: %r" % (path, line[:40]))
        bits.append(line)
    s = "".join(bits)
    return int(s, 2).to_bytes(len(s) // 8, "big"), gowin_checksum.checksum(path)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--kind", choices=("bal", "gb"), default="bal")
    ap.add_argument("--title")
    ap.add_argument("design")
    ap.add_argument("game")
    ap.add_argument("out")
    a = ap.parse_args()
    design, checksum = fs_bytes(a.design)
    pkt = open(a.game, "rb").read()
    title = a.title
    if not title:
        title = (pkt[0x134:0x144].split(b"\0")[0].decode("ascii", "replace").strip().title()
                 if a.kind == "gb" else "Balatro") or "Game"
    pad = lambda b: b + b"\xff" * (-len(b) % 4096)
    head = struct.pack("<5I", 0x4B443157, len(design), checksum, len(pkt), 1 if a.kind == "gb" else 0)
    blob = pad(head + title.encode()[:31].ljust(32, b"\0")) + pad(design) + pkt
    open(a.out, "wb").write(blob)
    print("%s: %s, design %d bytes (checksum %04X), game %d bytes, %d in all" % (
        a.out, title, len(design), checksum, len(pkt), len(blob)))


if __name__ == "__main__":
    main()
