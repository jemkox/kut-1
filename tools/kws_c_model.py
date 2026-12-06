#!/usr/bin/env python3
# kws_c_model.py — a trained voice model (tools/kws_train.py's kws_model.bin,
# version 1: 12 classes, or 2: the class count and names inside) as C for
# common/w1kws/w1_kws.c: `const struct w1_kws_model NAME`, and with --clips
# also its test clips (`NAME_clip_x`, `NAME_clip_y`, `NAME_n_clips`) for a
# self-test on the target. Plain Python (the firmware builds run it).
#   kws_c_model.py MODEL.bin OUT.c NAME [--clips CLIPS.bin]
# CLIPS.bin: int32 n, n x 496 int8 features, n uint8 classes.
import struct
import sys

src, out, name = sys.argv[1:4]
clips = sys.argv[sys.argv.index('--clips') + 1] if '--clips' in sys.argv else None
N_IN, N_H = 496, 256
b = open(src, 'rb').read()
assert b[:5] == b'W1KWS'
o = 8
if b[5] == 1:
    n_out = 12
    names = ['_silence_', '_unknown_', 'yes', 'no', 'up', 'down', 'left', 'right', 'on', 'off', 'stop', 'go']
else:
    assert b[5] == 2
    n_out = struct.unpack_from('<i', b, o)[0]; o += 4
    names = b[o:o + 256].rstrip(b'\0').decode().split(','); o += 256
assert len(names) == n_out
o += 4                                                       # the input scale (float)
sh = struct.unpack_from('<3i', b, o); o += 12
lay = []
for n_in, n_o in ((N_IN, N_H), (N_H, N_H), (N_H, n_out)):
    w = struct.unpack_from('<%db' % (n_in * n_o), b, o); o += n_in * n_o
    bias = struct.unpack_from('<%di' % n_o, b, o); o += 4 * n_o
    lay.append((w, bias))
assert o == len(b), (o, len(b))


def arr(cname, vals, ctype, per=32):
    lines = [','.join(str(v) for v in vals[i:i + per]) for i in range(0, len(vals), per)]
    return f'static const {ctype} {cname}[{len(vals)}] __attribute__((aligned(4))) = {{\n' + ',\n'.join(lines) + '\n};\n'


with open(out, 'w') as f:
    f.write(f'/* made by tools/kws_c_model.py from {src}; do not edit.\n'
            f' * Speech Commands v0.02 (CC BY 4.0); {n_out} classes. */\n#include <stdint.h>\n#include "w1_kws.h"\n')
    for k, (w, bias) in enumerate(lay, 1):
        f.write(arr(f'{name}_w{k}', w, 'int8_t'))
        f.write(arr(f'{name}_b{k}', bias, 'int32_t'))
    f.write(f'static const char *const {name}_names[] = {{' + ', '.join(f'"{s}"' for s in names) + '};\n')
    f.write(f'const struct w1_kws_model {name} = {{{n_out}, {sh[0]}, {sh[1]}, '
            f'{name}_w1, {name}_w2, {name}_w3, {name}_b1, {name}_b2, {name}_b3, {name}_names}};\n')
    n = 0
    if clips:
        c = open(clips, 'rb').read()
        n = struct.unpack_from('<i', c, 0)[0]
        x = struct.unpack_from('<%db' % (n * N_IN), c, 4)
        y = list(c[4 + n * N_IN:4 + n * N_IN + n])
        f.write(arr(f'{name}_clip_x_', x, 'int8_t'))
        f.write(arr(f'{name}_clip_y_', y, 'uint8_t'))
        f.write(f'const int8_t *const {name}_clip_x = {name}_clip_x_;\n'
                f'const uint8_t *const {name}_clip_y = {name}_clip_y_;\n'
                f'const int {name}_n_clips = {n};\n')
print(f'{out}: {name}, {n_out} classes, {n} clips')
