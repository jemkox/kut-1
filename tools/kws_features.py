#!/usr/bin/env python3
# kws_features.py — the voice model's input: 1 s of 16 kHz audio as 49
# frames of 10 MFCC (40 ms Hann frames every 20 ms, 1024-point FFT, 40 mel
# bands from 20 Hz to 4 kHz, log, DCT-II). tools/kws_train.py trains on it;
# common/w1kws/w1_mfcc.c is the same in C for the watch, and
# tests/kws/test_mfcc.py checks the two agree.
import wave
import numpy as np

SR, LEN = 16000, 16000
FRAME, STRIDE, NFFT, NMEL, NMFCC = 640, 320, 1024, 40, 10
NFR = 1 + (LEN - FRAME) // STRIDE            # 49

def mel_bank():
    hz2mel = lambda f: 1127 * np.log(1 + f / 700)
    mel2hz = lambda m: 700 * (np.exp(m / 1127) - 1)
    pts = mel2hz(np.linspace(hz2mel(20), hz2mel(4000), NMEL + 2))
    bins = np.fft.rfftfreq(NFFT, 1 / SR)
    fb = np.zeros((NMEL, len(bins)))
    for m in range(NMEL):
        lo, c, hi = pts[m], pts[m + 1], pts[m + 2]
        fb[m] = np.clip(np.minimum((bins - lo) / (c - lo), (hi - bins) / (hi - c)), 0, None)
    return fb

FB = mel_bank()
DCT = np.array([[np.cos(np.pi * k * (2 * n + 1) / (2 * NMEL)) for n in range(NMEL)]
                for k in range(NMFCC)]) * np.sqrt(2 / NMEL)
WIN = np.hanning(FRAME + 1)[:-1]

def mfcc(audio):
    """audio: (B, 16000) float in -1..1 -> (B, 490) MFCC, frame-major"""
    idx = np.arange(FRAME)[None, :] + STRIDE * np.arange(NFR)[:, None]
    fr = audio[:, idx] * WIN                                  # (B, 49, 640)
    pw = np.abs(np.fft.rfft(fr, NFFT)) ** 2
    lm = np.log(pw @ FB.T + 1e-6)                             # (B, 49, 40)
    return (lm @ DCT.T).reshape(len(audio), NFR * NMFCC)

def load(path):
    """a WAV file as float -1..1, cut or padded to 1 s"""
    with wave.open(path) as w:
        x = np.frombuffer(w.readframes(w.getnframes()), np.int16).astype(np.float32) / 32768
    return np.pad(x, (0, max(0, LEN - len(x))))[:LEN]

