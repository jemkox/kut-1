#!/usr/bin/env python3
# kws_export.py — the trained int8 voice model (tools/kws_train.py's
# kws_model.bin) as a C header for bench/ai/kws.c, with N_CLIPS test clips
# for the core (two of each class), and the whole test split as a binary
# for the PC build of the same C code.
#   kws_export.py MODEL_DIR OUT_DIR [--clips X.npy Y.npy]
# (--clips: the core's clips as given, and no full test split)
import os, sys
import numpy as np

src, out = sys.argv[1], sys.argv[2]
clips = sys.argv[sys.argv.index('--clips') + 1:][:2] if '--clips' in sys.argv else None
N_IN, N_H, N_OUT = 496, 256, 12
b = open(os.path.join(src, 'kws_model.bin'), 'rb').read()
assert b[:6] == b'W1KWS\x01'
o = 8
s_in = np.frombuffer(b, np.float32, 1, o)[0]; o += 4
sh = np.frombuffer(b, np.int32, 3, o); o += 12
lay = []
for n_in, n_out in ((N_IN, N_H), (N_H, N_H), (N_H, N_OUT)):
    w = np.frombuffer(b, np.int8, n_in * n_out, o).reshape(n_out, n_in); o += n_in * n_out
    bias = np.frombuffer(b, np.int32, n_out, o); o += 4 * n_out
    lay.append((w, bias))
assert o == len(b)

if clips:
    tx, ty = np.load(clips[0]), np.load(clips[1])
    pick = list(range(len(ty)))
else:
    tx = np.load(os.path.join(src, 'test_x.npy'))
    ty = np.load(os.path.join(src, 'test_y.npy'))
    pick = []
    for c in range(N_OUT):
        pick += list(np.nonzero(ty == c)[0][:2])

def arr(name, a, ctype, per=24):
    flat = a.reshape(-1)
    lines = [', '.join(str(int(v)) for v in flat[i:i + per]) for i in range(0, len(flat), per)]
    return f'static const {ctype} {name} __attribute__((aligned(4))) = {{\n\t' + ',\n\t'.join(lines) + '\n};\n'

os.makedirs(out, exist_ok=True)
with open(os.path.join(out, 'kws_model.h'), 'w') as f:
    f.write('/* kws_model.h: the trained int8 voice model and test clips, made by\n'
            ' * tools/kws_export.py from tools/kws_train.py (Speech Commands v0.02,\n'
            f' * CC BY 4.0). Input scale {s_in:.6f} per MFCC unit. Do not edit. */\n')
    f.write(f'#define KWS_SH1 {sh[0]}\n#define KWS_SH2 {sh[1]}\n#define KWS_N_CLIPS {len(pick)}\n')
    f.write(arr('kws_w1[256 * 496]', lay[0][0], 'int8_t'))
    f.write(arr('kws_b1[256]', lay[0][1], 'int32_t'))
    f.write(arr('kws_w2[256 * 256]', lay[1][0], 'int8_t'))
    f.write(arr('kws_b2[256]', lay[1][1], 'int32_t'))
    f.write(arr('kws_w3[12 * 256]', lay[2][0], 'int8_t'))
    f.write(arr('kws_b3[12]', lay[2][1], 'int32_t'))
    f.write(arr(f'kws_clip_x[{len(pick)} * 496]', tx[pick], 'int8_t'))
    f.write(arr(f'kws_clip_y[{len(pick)}]', ty[pick], 'uint8_t'))
if not clips:
    with open(os.path.join(out, 'kws_test.bin'), 'wb') as f:
        f.write(np.array([len(ty)], np.int32).tobytes())
        f.write(tx.astype(np.int8).tobytes())
        f.write(ty.astype(np.uint8).tobytes())
print(f'{out}/kws_model.h: {len(pick)} clips; shifts {sh.tolist()}'
      + ('' if clips else f'; kws_test.bin: {len(ty)} clips'))
