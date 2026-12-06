#!/usr/bin/env python3
# test_mfcc.py — the watch's C front end (common/w1kws/w1_mfcc.c) against
# the numpy features the model was trained on (tools/kws_features.py), on
# N clips of the test split: how many int8 features differ, and whether the
# trained int8 network (bench/ai/model/kws_model.bin) gives a different
# answer on any clip.
#   test_mfcc.py DATASET_DIR MFCC_MAIN [N]
import os, subprocess, sys
import numpy as np

here = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(here, '..', '..', 'tools'))
from kws_features import mfcc, load   # noqa: E402

data, prog = sys.argv[1], sys.argv[2]
n = int(sys.argv[3]) if len(sys.argv) > 3 else 600
WORDS = ['yes', 'no', 'up', 'down', 'left', 'right', 'on', 'off', 'stop', 'go']

b = open(os.path.join(here, '..', '..', 'bench', 'ai', 'model', 'kws_model.bin'), 'rb').read()
s_in = float(np.frombuffer(b, np.float32, 1, 8)[0])
sh = np.frombuffer(b, np.int32, 3, 12)
o, lay = 24, []
for ni, no in ((496, 256), (256, 256), (256, 12)):
    w = np.frombuffer(b, np.int8, ni * no, o).reshape(no, ni).astype(np.int64); o += ni * no
    bb = np.frombuffer(b, np.int32, no, o).astype(np.int64); o += 4 * no
    lay.append((w, bb))

def classify(x):
    h = x.astype(np.int64)
    for k, (w, bb) in enumerate(lay):
        h = h @ w.T + bb
        if k < 2:
            h = np.clip(np.maximum(h >> sh[k], 0), -128, 127)
    return h.argmax(1)

# every k-th clip of the test split, spoken words and others alike
files = open(os.path.join(data, 'testing_list.txt')).read().split()
files = files[::max(1, len(files) // n)][:n]
audio = np.stack([load(os.path.join(data, f)) for f in files])
pcm = np.clip(np.round(audio * 32768), -32768, 32767).astype(np.int16)
# numpy, on exactly the samples the C code gets
ref = np.clip(np.round(mfcc(pcm.astype(np.float32) / 32768) / s_in), -128, 127)
ref = np.pad(ref, ((0, 0), (0, 6))).astype(np.int8)
out = subprocess.run([prog, repr(s_in)], input=pcm.tobytes(), capture_output=True, check=True).stdout
c = np.frombuffer(out, np.int8).reshape(len(files), 496)

d = np.abs(c.astype(int) - ref.astype(int))
same = classify(c) == classify(ref)
print(f'{len(files)} clips: {np.mean(d == 0) * 100:.3f} % of int8 features identical, '
      f'{np.mean(d == 1) * 100:.3f} % off by one, largest difference {d.max()}')
print(f'network answer the same on {same.sum()} of {len(files)} clips')
ok = d.max() <= 1 and np.mean(d == 0) > 0.99 and same.mean() >= 0.995
print('test_mfcc: TEST PASSED' if ok else 'test_mfcc: TEST FAILED')
sys.exit(0 if ok else 1)
