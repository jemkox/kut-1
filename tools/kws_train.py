#!/usr/bin/env python3
# kws_train.py — the watch's first trained voice model: Google's Speech
# Commands v0.02 (CC BY 4.0), the 10 standard words plus "silence" and
# "unknown", on the network bench/ai/kws.c runs (49 frames x 10 MFCC,
# padded to 496, then 496 -> 256 -> 256 -> 12, ReLU), trained in plain
# numpy and quantised to int8 the way the core computes: int8 weights and
# activations, int32 sums, each layer requantised by an arithmetic shift.
#
#   kws_train.py DATASET_DIR OUT_DIR [--epochs N] [--digits]
#
# --digits adds "zero" to "nine" (22 classes), for commands like a timer's
# minutes: the watch's screen gives the meaning, the voice the number.
#
# OUT_DIR gets kws_model.bin (the int8 network, read by tools/kws_export.py),
# test_x.npy / test_y.npy (the int8 features of the test split) and
# report.txt (float and int8 accuracy).
import argparse, os, sys, time, wave
import numpy as np

WORDS = ['yes', 'no', 'up', 'down', 'left', 'right', 'on', 'off', 'stop', 'go']
DIGITS = ['zero', 'one', 'two', 'three', 'four', 'five', 'six', 'seven', 'eight', 'nine']

ap = argparse.ArgumentParser()
ap.add_argument('data')
ap.add_argument('out')
ap.add_argument('--epochs', type=int, default=40)
ap.add_argument('--seed', type=int, default=1)
ap.add_argument('--digits', action='store_true', help='add zero to nine (22 classes)')
a = ap.parse_args()
if a.digits:
    WORDS = WORDS + DIGITS
CLASSES = ['_silence_', '_unknown_'] + WORDS
N_IN, N_H, N_OUT = 496, 256, len(CLASSES)
rng = np.random.default_rng(a.seed)
os.makedirs(a.out, exist_ok=True)

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from kws_features import SR, LEN, NFR, NMFCC, mfcc, load   # noqa: E402

# ---------------------------------------------------------------- dataset
def listing(name):
    return set(open(os.path.join(a.data, name)).read().split())

val_set, test_set = listing('validation_list.txt'), listing('testing_list.txt')
split = {'train': [], 'val': [], 'test': []}
for d in sorted(os.listdir(a.data)):
    p = os.path.join(a.data, d)
    if not os.path.isdir(p) or d.startswith('_'):
        continue
    label = CLASSES.index(d) if d in WORDS else 1
    for f in sorted(os.listdir(p)):
        rel = f'{d}/{f}'
        s = 'test' if rel in test_set else 'val' if rel in val_set else 'train'
        split[s].append((os.path.join(p, f), label))

noise = []
ndir = os.path.join(a.data, '_background_noise_')
for f in sorted(os.listdir(ndir)):
    if f.endswith('.wav'):
        with wave.open(os.path.join(ndir, f)) as w:
            noise.append(np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float32) / 32768)

def noise_clip(vol):
    n = noise[rng.integers(len(noise))]
    o = rng.integers(len(n) - LEN)
    return n[o:o + LEN] * vol

def shifted(x):
    sh = int(rng.integers(-1600, 1601))         # +-100 ms
    x = np.roll(x, sh)
    if sh > 0:
        x[:sh] = 0
    elif sh < 0:
        x[sh:] = 0
    return x

def build(items, augment, copies=1):
    """the clips of one split: "unknown" cut to the size of one word's class,
    and as many "silence" clips; with augment, shifted +-100 ms and noise
    mixed in. Features computed 2048 clips at a time."""
    known = [it for it in items if it[1] >= 2]
    unk = [it for it in items if it[1] == 1]
    per = len(known) // len(WORDS)
    rng.shuffle(unk)
    use = known + unk[:per] + [(None, 0)] * per
    xs, ys = [], []
    for c in range(copies):
        for b in range(0, len(use), 2048):
            chunk = use[b:b + 2048]
            audio = np.zeros((len(chunk), LEN), np.float32)
            for i, (path, _) in enumerate(chunk):
                if path is None:                    # silence: noise alone
                    audio[i] = noise_clip(rng.random() * (1.0 if augment else 0.5))
                    continue
                x = load(path)
                if augment:
                    x = shifted(x)
                    if rng.random() < 0.8:
                        x = x + noise_clip(rng.random() * 0.1)
                audio[i] = x
            xs.append(mfcc(np.clip(audio, -1, 1)).astype(np.float32))
            ys.append(np.array([l for _, l in chunk], np.int64))
    return np.concatenate(xs), np.concatenate(ys)

t0 = time.time()
Xtr, Ytr = build(split['train'], augment=True, copies=2)
Xva, Yva = build(split['val'], augment=False)
Xte, Yte = build(split['test'], augment=False)
print(f'features: train {len(Xtr)}, val {len(Xva)}, test {len(Xte)} ({time.time() - t0:.0f} s)',
      flush=True)

# normalise per feature, then the int8 input scale: the network's first
# layer folds the normalisation in, so the device feeds plain MFCC / S_IN
mu, sd = Xtr.mean(0), Xtr.std(0) + 1e-6
S_IN = float(np.percentile(np.abs(Xtr), 99.9)) / 127

def padin(x):
    return np.pad(x, ((0, 0), (0, N_IN - x.shape[1])))

# ---------------------------------------------------------------- training
def init(i, o):
    return (rng.standard_normal((o, i)) * np.sqrt(2 / i)).astype(np.float32), np.zeros(o, np.float32)

W = [init(N_IN, N_H), init(N_H, N_H), init(N_H, N_OUT)]

def forward(x, train=False):
    hs, h = [x], x
    for k, (w, b) in enumerate(W):
        z = h @ w.T + b
        if k < 2:
            h = np.maximum(z, 0)
            if train:
                m = (rng.random(h.shape) > 0.1) / 0.9
                h = h * m
                hs.append((h, m))
            else:
                hs.append((h, None))
        else:
            h = z
    return h, hs

def xnorm(x):
    return padin((x - mu) / sd).astype(np.float32)

m_ = [[np.zeros_like(w), np.zeros_like(b)] for w, b in W]
v_ = [[np.zeros_like(w), np.zeros_like(b)] for w, b in W]
step, lr0, bs = 0, 1e-3, 256
Xn = xnorm(Xtr)
for ep in range(a.epochs):
    lr = lr0 * (0.5 * (1 + np.cos(np.pi * ep / a.epochs)))
    order = rng.permutation(len(Xn))
    for s in range(0, len(order), bs):
        bi = order[s:s + bs]
        x, y = Xn[bi], Ytr[bi]
        logit, hs = forward(x, True)
        p = np.exp(logit - logit.max(1, keepdims=True))
        p /= p.sum(1, keepdims=True)
        g = p
        g[np.arange(len(y)), y] -= 1
        g /= len(y)
        grads = []
        for k in (2, 1, 0):
            hin = hs[k][0] if k > 0 else hs[0]
            gw = g.T @ hin + 1e-4 * W[k][0]
            gb = g.sum(0)
            grads.append((k, gw, gb))
            if k > 0:
                g = (g @ W[k][0]) * (hs[k][0] > 0) * (hs[k][1] if hs[k][1] is not None else 1)
        step += 1
        for k, gw, gb in grads:
            for j, gr in enumerate((gw, gb)):
                m_[k][j] = 0.9 * m_[k][j] + 0.1 * gr
                v_[k][j] = 0.999 * v_[k][j] + 0.001 * gr * gr
                mh = m_[k][j] / (1 - 0.9 ** step)
                vh = v_[k][j] / (1 - 0.999 ** step)
                upd = lr * mh / (np.sqrt(vh) + 1e-8)
                if j == 0:
                    W[k] = (W[k][0] - upd, W[k][1])
                else:
                    W[k] = (W[k][0], W[k][1] - upd)
    acc = (forward(xnorm(Xva))[0].argmax(1) == Yva).mean()
    print(f'epoch {ep + 1}: validation {acc * 100:.2f} %', flush=True)

float_acc = (forward(xnorm(Xte))[0].argmax(1) == Yte).mean()

# ---------------------------------------------------------------- int8
# fold the normalisation into layer 1: w' = w / sd, b' = b - w' . mu
w1 = W[0][0][:, :490] / sd
b1 = W[0][1] - w1 @ mu
Wf = [(np.pad(w1, ((0, 0), (0, 6))), b1), W[1], W[2]]

def calib(x):
    """activation ranges (99.99th percentile) of the two hidden layers"""
    h, r = x, []
    for k in range(2):
        h = np.maximum(h @ Wf[k][0].T + Wf[k][1], 0)
        r.append(float(np.percentile(h, 99.99)))
    return r

Xq_tr = np.clip(np.round(padin(Xtr) / S_IN), -128, 127)
rng_act = calib(Xq_tr[:20000] * S_IN)
qw, qb, shifts, s_in = [], [], [], S_IN
for k in range(3):
    w, b = Wf[k]
    s_w = np.abs(w).max() / 127
    if k < 2:
        s_out = rng_act[k] / 127
        sh = int(np.floor(np.log2(s_out / (s_in * s_w))))      # s_w' >= s_w: no clipping
        s_w = s_out / (s_in * 2 ** sh)
    else:
        sh, s_out = 0, None
    qw.append(np.clip(np.round(w / s_w), -127, 127).astype(np.int8))
    qb.append(np.round(b / (s_in * s_w)).astype(np.int64))
    shifts.append(sh)
    s_in = s_out

def int_forward(xq):
    """bit-exact with bench/ai/kws.c"""
    h = xq.astype(np.int64)
    for k in range(3):
        s = h @ qw[k].astype(np.int64).T + qb[k]
        if k < 2:
            s = np.clip(np.maximum(s >> shifts[k], 0), -128, 127)
        h = s
    return h

Xq_te = np.clip(np.round(padin(Xte) / S_IN), -128, 127).astype(np.int8)
int_acc = (int_forward(Xq_te).argmax(1) == Yte).mean()
conf = np.zeros((N_OUT, N_OUT), int)
for t, p in zip(Yte, int_forward(Xq_te).argmax(1)):
    conf[t, p] += 1

# ---------------------------------------------------------------- output
with open(os.path.join(a.out, 'kws_model.bin'), 'wb') as f:
    if N_OUT == 12:
        f.write(b'W1KWS\x01\x00\x00')            # version 1: the 12 classes, as before
    else:
        f.write(b'W1KWS\x02\x00\x00')            # version 2: the class count and names follow
        f.write(np.array([N_OUT], np.int32).tobytes())
        f.write(','.join(CLASSES).encode().ljust(256, b'\0'))
    f.write(np.array([S_IN], np.float32).tobytes())
    f.write(np.array(shifts, np.int32).tobytes())
    for k in range(3):
        f.write(qw[k].tobytes())
        f.write(qb[k].astype(np.int32).tobytes())
np.save(os.path.join(a.out, 'test_x.npy'), Xq_te)
np.save(os.path.join(a.out, 'test_y.npy'), Yte)
rep = [f'test clips: {len(Yte)} (per class: {np.bincount(Yte, minlength=N_OUT).tolist()})',
       f'float accuracy: {float_acc * 100:.2f} %',
       f'int8 accuracy:  {int_acc * 100:.2f} %',
       f'input scale {S_IN:.5f}, shifts {shifts}',
       'per class (int8): ' + ', '.join(f'{c} {conf[i, i] / conf[i].sum() * 100:.0f} %'
                                        for i, c in enumerate(CLASSES))]
open(os.path.join(a.out, 'report.txt'), 'w').write('\n'.join(rep) + '\n')
print('\n'.join(rep))
