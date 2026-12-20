#!/usr/bin/env python3
# w1_flash.py — write a NAND image into a KUT-1 board over the ESP32's
# serial console (STATUS B17), with the `img` shell commands in
# esp32/src/main.c.
#
#   w1_flash.py /dev/ttyUSB0 bit_a home.img
#   w1_flash.py /dev/ttyACM0 0x04400000 console3.img     (a block-aligned offset)
#   w1_flash.py --selftest
#
# The file is a logical image from tools/w1_image.py made WITHOUT --part
# (header page, then the payload): the watch lays it out skip-bad-block
# itself, and checks the read-back CRC at the end. The FPGA must be off.
# Board out of the case, wires on TP203/TP204 (UART0) or TP201/TP202 (USB),
# power on VBAT or J102.
import argparse, base64, sys, time, zlib

PIECE = 512                     # bytes per `img data` line (1024-char shell buffer)
PARTS = ('golden', 'bit_a', 'bit_b', 'fw_a', 'fw_b', 'assets')


class Link:
    """the watch's shell: send a line, wait for its `img ok` / `img err`"""

    def __init__(self, port, baud):
        import serial          # pyserial
        self.s = serial.Serial(port, baud, timeout=0.2)
        self.s.reset_input_buffer()

    def cmd(self, line, timeout):
        self.s.write(line.encode() + b'\r\n')
        end = time.time() + timeout
        buf = b''
        while time.time() < end:
            buf += self.s.read(256)
            for l in buf.split(b'\n'):
                l = l.strip().decode(errors='replace')
                if l.startswith('img ok') or l.startswith('img err'):
                    return l
        raise TimeoutError(f'no answer to: {line[:40]}')


def flash(link, part, data, log=print):
    crc = zlib.crc32(data) & 0xFFFFFFFF
    r = link.cmd(f'img begin {part} {len(data)} {crc:08x}', 5)
    if not r.startswith('img ok'):
        return r
    t0 = time.time()
    for i in range(0, len(data), PIECE):
        r = link.cmd('img data ' + base64.b64encode(data[i:i + PIECE]).decode(), 5)
        if not r.startswith('img ok'):
            return r
        if i // PIECE % 64 == 0:
            done = i + PIECE
            log(f'\r{min(done, len(data))}/{len(data)} bytes, '
                f'{done / max(time.time() - t0, 1e-3) / 1024:.1f} KB/s', end='')
    log('')
    return link.cmd('img end', 120)     # the read-back of a big image takes a while


class Fake:
    """the watch's side of the protocol, for --selftest"""

    def __init__(self):
        self.data = None

    def cmd(self, line, timeout):
        w = line.split()
        if w[:2] == ['img', 'begin']:
            self.size, self.crc, self.data = int(w[3]), int(w[4], 16), bytearray()
            return 'img ok 0'
        if w[:2] == ['img', 'data']:
            self.data += base64.b64decode(w[2])
            if len(self.data) > self.size:
                return 'img err more data than the image size'
            return f'img ok {len(self.data)}'
        if w[:2] == ['img', 'end']:
            ok = len(self.data) == self.size and zlib.crc32(self.data) == self.crc
            return 'img ok read back' if ok else 'img err CRC'
        return 'img err ?'


def selftest():
    for n in (1, PIECE - 1, PIECE, PIECE + 1, 3 * 4096 + 77):
        data = bytes((i * 7 + n) & 0xFF for i in range(n))
        f = Fake()
        r = flash(f, 'bit_a', data, log=lambda *a, **k: None)
        assert r.startswith('img ok') and bytes(f.data) == data, (n, r)
    print('w1_flash selftest: TEST PASSED')


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('port', nargs='?')
    ap.add_argument('part', nargs='?', help=' | '.join(PARTS) + ' | byte offset')
    ap.add_argument('image', nargs='?')
    ap.add_argument('--baud', type=int, default=115200)
    ap.add_argument('--selftest', action='store_true')
    a = ap.parse_args()
    if a.selftest:
        return selftest()
    if not (a.port and a.part and a.image):
        ap.error('port, part and image are needed')
    if a.part not in PARTS:
        int(a.part, 0)          # a byte offset, or this raises
    data = open(a.image, 'rb').read()
    r = flash(Link(a.port, a.baud), a.part, data)
    print(r)
    sys.exit(0 if r.startswith('img ok') else 1)


if __name__ == '__main__':
    main()
