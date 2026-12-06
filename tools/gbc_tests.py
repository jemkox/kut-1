#!/usr/bin/env python3
# gbc_tests.py — runs the public Game Boy test ROMs on Watch 1's GBC core
# (build/gbc/vsys/gbc_sys_tb) and prints one line per test plus a summary.
#   Blargg: cpu_instrs, instr_timing, mem_timing (serial "Passed"), halt_bug and
#           interrupt_time (on screen: the screenshot must be the Passed screen)
#   Matt Currie's cgb-acid2 / dmg-acid2: the screenshot must equal the
#           reference image pixel for pixel (5 bits a channel)
#   Mooneye acceptance and MBC tests for every model, or a CGB: the Fibonacci
#           register signature
#   our own ROMs given after the out dir (tools/gbc_ei_halt_rom.py): the same
#           signature
# Usage: gbc_tests.py <deps/gbtests> <gbc_sys_tb> <out dir> [own.gb ...]
# Exit 0 when every test outside KNOWN_FAIL passes.
import os, subprocess, sys, zlib, struct
from concurrent.futures import ThreadPoolExecutor

deps, tb, out, own = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
os.makedirs(out, exist_ok=True)

# not passing yet, with the reason (docs/watch1/GBC.md); empty since 2026-11-14
KNOWN_FAIL = {}

# Blargg's halt_bug and interrupt_time only show their result on screen: the
# screenshot must be the "Passed" screen, byte for byte (SHA-256 of the PPM)
SCREEN_PASS = {
    'halt_bug.gb': 'a146db694dd65bd4fd8e2347424cf9436b32c58e07da54d5f8a15edab3cb835b',
    'interrupt_time.gb': '014f5c35cc007a11e10849498c068f5ae2411b1bcc9669c9b76473411dad0a3c',
}

def png(fn):
    d = open(fn, 'rb').read(); i = 8; idat = b''; plte = None
    while i < len(d):
        n, t = struct.unpack('>I4s', d[i:i+8]); b = d[i+8:i+8+n]; i += 12 + n
        if t == b'IHDR': w, h, bd, ct = struct.unpack('>IIBB', b[:10])
        elif t == b'PLTE': plte = b
        elif t == b'IDAT': idat += b
    raw = zlib.decompress(idat)
    ch = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[ct]; bpp = max(1, ch * bd // 8); stride = (w * ch * bd + 7) // 8
    px = []; prev = bytearray(stride); p = 0
    for _ in range(h):
        f = raw[p]; line = bytearray(raw[p+1:p+1+stride]); p += 1 + stride
        for x in range(stride):
            a = line[x-bpp] if x >= bpp else 0; b = prev[x]; c = prev[x-bpp] if x >= bpp else 0
            if f == 1: line[x] = (line[x] + a) & 255
            elif f == 2: line[x] = (line[x] + b) & 255
            elif f == 3: line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                pa, pb, pc = abs(b - c), abs(a - c), abs(a + b - 2 * c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        prev = line
        for x in range(w):
            if ct == 3:
                per = 8 // bd; k = line[x] if bd == 8 else (line[x // per] >> (8 - bd * (x % per + 1))) & ((1 << bd) - 1)
                px.append(tuple(plte[k*3:k*3+3]))
            elif ct == 0: px.append((line[x],) * 3)
            else: px.append(tuple(line[x*ch:x*ch+3]))
    return px

def ppm(fn):
    d = open(fn, 'rb').read(); i = d.index(b'255\n') + 4
    return [tuple(d[i+k*3:i+k*3+3]) for k in range(160 * 144)]

def run(t):
    name, rom, kind, arg = t
    shot = os.path.join(out, os.path.basename(rom) + '.ppm')
    cmd = [tb, os.path.join(deps, rom), '--quiet', '--ppm', shot]
    if kind in ('screen', 'acid'): cmd += ['--frames', str(arg)]
    else: cmd += ['--frames', '600'] if kind == 'mooneye' else []
    try:
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=1800)
        last = (r.stdout.strip().splitlines() or [''])[-1]
    except subprocess.TimeoutExpired:
        return name, False, 'wall-clock timeout'
    if kind == 'acid':
        want, got = png(os.path.join(deps, arg[1])), ppm(shot)
        bad = sum(1 for a, b in zip(want, got) if tuple(v >> 3 for v in a) != tuple(v >> 3 for v in b))
        return name, bad == 0, '%d pixels differ' % bad
    if kind == 'screen':
        import hashlib
        got = hashlib.sha256(open(shot, 'rb').read()).hexdigest()
        return name, got == SCREEN_PASS[os.path.basename(rom)], 'screen differs from the Passed screen: ' + shot
    if kind == 'mooneye':
        return name, ': PASS (mooneye)' in last, last
    return name, ': PASS (serial)' in last, last

tests = []
B = 'blargg'
for f in sorted(os.listdir(os.path.join(deps, B, 'cpu_instrs', 'individual'))):
    tests.append(('blargg/cpu_instrs/' + f, os.path.join(B, 'cpu_instrs', 'individual', f), 'serial', None))
tests.append(('blargg/instr_timing', os.path.join(B, 'instr_timing', 'instr_timing.gb'), 'serial', None))
for f in sorted(os.listdir(os.path.join(deps, B, 'mem_timing', 'individual'))):
    tests.append(('blargg/mem_timing/' + f, os.path.join(B, 'mem_timing', 'individual', f), 'serial', None))
tests.append(('blargg/halt_bug (screen)', os.path.join(B, 'halt_bug.gb'), 'screen', 300))
tests.append(('blargg/interrupt_time (screen)', os.path.join(B, 'interrupt_time', 'interrupt_time.gb'), 'screen', 300))
tests.append(('cgb-acid2', 'cgb-acid2.gbc', 'acid', (30, 'cgb-acid2-reference.png')))
tests.append(('dmg-acid2 (on a CGB)', 'dmg-acid2.gb', 'acid', (30, 'dmg-acid2-reference-cgb.png')))
skip = ('-dmg0', '-dmgABC', '-dmgABCmgb', '-mgb', '-sgb', '-sgb2', '-S', '-GS', '-A')
mts = os.path.join(deps, 'mooneye')
for sub in ('acceptance', 'emulator-only'):
    for root, _, files in os.walk(os.path.join(mts, sub)):
        for f in sorted(files):
            if f.endswith('.gb') and not f[:-3].endswith(skip):
                rel = os.path.relpath(os.path.join(root, f), deps)
                tests.append((rel, rel, 'mooneye', None))
for rom in own:
    tests.append(('own/' + os.path.basename(rom), os.path.abspath(rom), 'mooneye', None))

with ThreadPoolExecutor(max_workers=os.cpu_count()) as ex:
    res = list(ex.map(run, tests))
npass = nknown = nbad = 0
for name, ok, why in sorted(res):
    if ok:
        npass += 1; tag = 'pass'
        if name in KNOWN_FAIL: tag = 'pass (was a known failure: take it off the list)'
    elif name in KNOWN_FAIL:
        nknown += 1; tag = 'known: ' + KNOWN_FAIL[name]
    else:
        nbad += 1; tag = 'FAIL ' + why
    print('%-58s %s' % (name, tag))
print('gbc_tests: %d of %d pass, %d known failures, %d new failures' % (npass, len(res), nknown, nbad))
sys.exit(1 if nbad else 0)
