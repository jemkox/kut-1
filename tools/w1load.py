#!/usr/bin/env python3
"""w1load.py — send a program to the Watch 1 boot loader (tests/soc/boot_loader.S)
over a serial port and show what it prints.

  w1load.py PROGRAM.elf --port /dev/ttyUSB1          load, run, print until Ctrl-C
  w1load.py PROGRAM.elf --port ... --until "PASS"    stop once PASS appears (exit 0)
  w1load.py PROGRAM.elf --out packet.bin             write the packet to a file
                                                     instead (for the testbench)

PROGRAM is an ELF (its loadable segments and entry point are used) or a raw
binary with --addr and --entry. Packet, all words little-endian:
"W1LD", load address, length, entry, the bytes, CRC-32 of the bytes.
Only the Python standard library is used.
"""
import argparse, os, select, struct, sys, termios, time, zlib


def elf_image(data):
    """(load address, bytes, entry) from an ELF32 little-endian file's PT_LOAD
    segments (gaps between segments are zero-filled; .bss is not sent)."""
    if data[:4] != b'\x7fELF' or data[4] != 1 or data[5] != 1:
        sys.exit('not a 32-bit little-endian ELF')
    entry, phoff = struct.unpack_from('<II', data, 0x18)
    phentsize, phnum = struct.unpack_from('<HH', data, 0x2A)
    segs = []
    for i in range(phnum):
        typ, off, vaddr, paddr, filesz = struct.unpack_from('<IIIII', data, phoff + i * phentsize)
        if typ == 1 and filesz:
            segs.append((paddr, data[off:off + filesz]))
    if not segs:
        sys.exit('no loadable segments')
    lo = min(a for a, _ in segs)
    hi = max(a + len(b) for a, b in segs)
    img = bytearray(hi - lo)
    for a, b in segs:
        img[a - lo:a - lo + len(b)] = b
    return lo, bytes(img), entry


def packet(addr, img, entry):
    return (b'W1LD' + struct.pack('<III', addr, len(img), entry) + img +
            struct.pack('<I', zlib.crc32(img) & 0xFFFFFFFF))


def set_any_baud(fd, baud):
    """a rate with no B constant (2343750: 75 MHz / 32), through Linux's
    termios2 and BOTHER; the USB chip's driver picks its nearest rate"""
    import array, fcntl
    TCGETS2, TCSETS2, CBAUD, BOTHER = 0x802C542A, 0x402C542B, 0o010017, 0o010000
    buf = array.array('I', [0] * 11)                # struct termios2: 44 bytes
    fcntl.ioctl(fd, TCGETS2, buf)
    buf[2] = (buf[2] & ~CBAUD) | BOTHER             # c_cflag
    buf[9] = buf[10] = baud                         # c_ispeed, c_ospeed
    fcntl.ioctl(fd, TCSETS2, buf)


def open_serial(port, baud):
    rate = getattr(termios, 'B%d' % baud, None)
    fd = os.open(port, os.O_RDWR | os.O_NOCTTY)
    a = termios.tcgetattr(fd)
    a[0] = 0                                          # iflag: raw
    a[1] = 0                                          # oflag
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    a[3] = 0                                          # lflag: no echo, no canonical
    a[4] = a[5] = rate if rate is not None else termios.B38400
    a[6][termios.VMIN] = 0
    a[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSANOW, a)
    if rate is None:
        set_any_baud(fd, baud)
    termios.tcflush(fd, termios.TCIOFLUSH)
    return fd


def read_some(fd, timeout):
    r, _, _ = select.select([fd], [], [], timeout)
    return os.read(fd, 4096) if r else b''


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument('program')
    ap.add_argument('--port', help='serial port, e.g. /dev/ttyUSB1')
    ap.add_argument('--baud', type=int, default=115200)
    ap.add_argument('--addr', type=lambda x: int(x, 0), help='load address (raw binary)')
    ap.add_argument('--entry', type=lambda x: int(x, 0), help='entry point (raw binary)')
    ap.add_argument('--out', help='write the packet to this file instead of a port')
    ap.add_argument('--until', help='exit 0 once this text has been printed')
    ap.add_argument('--timeout', type=float, default=0, help='give up after this many seconds (0: never)')
    ap.add_argument('--wait', type=float, default=10, help='seconds to wait for the loader prompt')
    a = ap.parse_args()

    data = open(a.program, 'rb').read()
    if data[:4] == b'\x7fELF':
        addr, img, entry = elf_image(data)
    else:
        if a.addr is None:
            sys.exit('a raw binary needs --addr (and --entry, default the load address)')
        addr, img = a.addr, data
        entry = a.entry if a.entry is not None else a.addr
    pkt = packet(addr, img, entry)
    print('image: %d bytes at 0x%08X, entry 0x%08X, CRC-32 %08X' %
          (len(img), addr, entry, zlib.crc32(img) & 0xFFFFFFFF), file=sys.stderr)
    if a.out:
        open(a.out, 'wb').write(pkt)
        return 0
    if not a.port:
        sys.exit('give --port or --out')

    fd = open_serial(a.port, a.baud)
    print('waiting for the loader (press the board\'s reset button S2 if nothing happens)',
          file=sys.stderr)
    seen, t0 = b'', time.time()
    while b'ready' not in seen:
        seen = (seen + read_some(fd, 0.2))[-256:]
        if time.time() - t0 > a.wait:
            print('no prompt seen; sending anyway', file=sys.stderr)
            break
    sent = 0
    while sent < len(pkt):                            # the UART has no flow control:
        sent += os.write(fd, pkt[sent:sent + 64])     # small writes, let the port drain
        termios.tcdrain(fd)
    t0 = time.time()
    buf = b''
    try:
        while True:
            chunk = read_some(fd, 0.2)
            if chunk:
                sys.stdout.write(chunk.decode('latin-1'))
                sys.stdout.flush()
                buf = (buf + chunk)[-4096:]
                if b'BAD ' in buf and len(buf) < 64:
                    print('\nthe loader rejected the packet', file=sys.stderr)
                    return 1
                if a.until and a.until.encode() in buf:
                    return 0
            if a.timeout and time.time() - t0 > a.timeout:
                print('\ntimed out', file=sys.stderr)
                return 1
    except KeyboardInterrupt:
        return 0
    finally:
        os.close(fd)


if __name__ == '__main__':
    sys.exit(main())
