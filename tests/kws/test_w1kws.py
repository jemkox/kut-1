#!/usr/bin/env python3
# test_w1kws.py — common/w1kws/w1_kws.c (built with a model from
# tools/kws_c_model.py) against the int8 network in numpy, computed the way
# tools/kws_train.py does: every score of every clip must be equal.
#   test_w1kws.py MODEL.bin MAIN_BINARY X.npy Y.npy
import subprocess, sys, tempfile
import numpy as np

mb, main, xf, yf = sys.argv[1:5]
b = open(mb, 'rb').read()
o = 8
if b[5] == 2:
    n_out = int(np.frombuffer(b, np.int32, 1, o)[0]); o += 4 + 256
else:
    n_out = 12
o += 4
sh = np.frombuffer(b, np.int32, 3, o); o += 12
W = []
for n_in, n_o in ((496, 256), (256, 256), (256, n_out)):
    w = np.frombuffer(b, np.int8, n_in * n_o, o).reshape(n_o, n_in).astype(np.int64); o += n_in * n_o
    bb = np.frombuffer(b, np.int32, n_o, o).astype(np.int64); o += 4 * n_o
    W.append((w, bb))
x = np.load(xf).astype(np.int8)
y = np.load(yf)
h = x.astype(np.int64)
for k in range(3):
    s = h @ W[k][0].T + W[k][1]
    h = np.clip(np.maximum(s >> sh[k], 0), -128, 127) if k < 2 else s
ref = h
with tempfile.NamedTemporaryFile(suffix='.bin') as t:
    t.write(np.array([len(x)], np.int32).tobytes()); t.write(x.tobytes()); t.flush()
    out = subprocess.run([main, t.name], capture_output=True, text=True, check=True).stdout.split('\n')
got = np.array([[int(v) for v in l.split()] for l in out if l.strip()])
same = (got[:, 1:] == ref).all() and (got[:, 0] == ref.argmax(1)).all()
acc = (got[:, 0] == y).mean() * 100
print(f'w1_kws: {len(x)} clips, {n_out} classes, every score {"equal" if same else "DIFFERENT"}; '
      f'{acc:.2f} % right')
if same:
    print('kws_lib_test: TEST PASSED')
sys.exit(0 if same else 1)
