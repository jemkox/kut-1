#!/usr/bin/env python3
"""fs2bin.py - a Gowin .fs bitstream (text: lines of 0 and 1, comments
"//") as the raw bytes the FPGA takes over SSPI or JTAG, every line's bits
in order, MSB first, the way openFPGALoader's FsParser reads it.

    tools/fs2bin.py IN.fs OUT.bin
"""
import sys


def main():
    src, dst = sys.argv[1:3]
    bits = []
    for line in open(src):
        line = line.strip()
        if not line or line.startswith("//"):
            continue
        if set(line) - {"0", "1"}:
            sys.exit("%s: not a .fs line: %r" % (src, line[:40]))
        if len(line) % 8:
            sys.exit("%s: a line of %d bits" % (src, len(line)))
        bits.append(line)
    s = "".join(bits)
    data = int(s, 2).to_bytes(len(s) // 8, "big")
    open(dst, "wb").write(data)
    print("%s: %d bytes" % (dst, len(data)))


if __name__ == "__main__":
    main()
