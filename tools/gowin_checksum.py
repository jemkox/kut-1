#!/usr/bin/env python3
"""gowin_checksum.py - the checksum a GW5A wants after its SRAM is written
over JTAG (IR 0Ah, then this word, then 08h), as openFPGALoader computes it
(src/fsparser.cpp, FsParser::parse; Apache-2.0): not the .fs header's
"CheckSum" line. The configuration lines after the 3Bh header line (the
first ConfDataLength of them), each without its last 6 bytes (8 with CRC
on), concatenated and summed as 16-bit big-endian words, modulo 65536.
Compressed bitstreams are not handled (ours are not compressed).

Measured 2026-12-05 on the devkit: with the header's value the design
reached DONE but never woke (status 1602223A / 36022238: no Security Final,
no Wakeup Done); with this one it runs (76026238).

    tools/gowin_checksum.py DESIGN.fs      prints 0xNNNN
"""
import sys


def checksum(path):
    lines = [l.strip() for l in open(path) if l.strip() and not l.startswith("/")]
    end = conf = crc = None
    for i, l in enumerate(lines):
        key = int(l[:8], 2) & 0x7F
        val = int(l, 2)
        if key == 0x10 and len(l) == 64 and (val >> 13) & 1:
            sys.exit("%s: compressed bitstreams are not handled" % path)
        if key == 0x3B and len(l) == 32:
            end, conf, crc = i, val & 0xFFFF, (val >> 23) & 1
            break
    if end is None:
        sys.exit("%s: no 3Bh header line" % path)
    drop = 6 * 8 + (2 * 8 if crc else 0)
    bits = "".join(l[:len(l) - drop] for l in lines[end + 1:end + 1 + conf])
    if len(bits) % 16:
        sys.exit("%s: data not a whole number of 16-bit words" % path)
    return sum(int(bits[p:p + 16], 2) for p in range(0, len(bits), 16)) & 0xFFFF


if __name__ == "__main__":
    print("0x%04X" % checksum(sys.argv[1]))
