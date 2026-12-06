#!/usr/bin/env python3
# zb_check.py — checks the ISS's Zba/Zbb (iss.py --zb) against spike.
# Generates a program that runs every Zba/Zbb instruction on edge-case and
# random operands, runs it on spike (rv32im_zba_zbb) and on the ISS, and
# compares every register write in order.
#   usage: zb_check.py WORKDIR [N_RANDOM]
import os, random, re, subprocess, sys

OPS_RR = ['sh1add', 'sh2add', 'sh3add', 'andn', 'orn', 'xnor', 'min', 'minu',
          'max', 'maxu', 'rol', 'ror']
OPS_R = ['clz', 'ctz', 'cpop', 'sext.b', 'sext.h', 'zext.h', 'orc.b', 'rev8']
EDGE = [0, 1, 0xFFFFFFFF, 0x80000000, 0x7FFFFFFF, 0x00FF00FF, 0x0000FF80,
        0x00008000, 0x80, 0x1F, 0x20, 0x21, 0x12345678]

def main():
    wd = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 300
    os.makedirs(wd, exist_ok=True)
    rnd = random.Random(1)
    vals = EDGE + [rnd.getrandbits(32) for _ in range(n)]
    lines = ['.option norvc', '.globl _start', '_start:']
    for k, x in enumerate(vals):
        y = vals[(k * 7 + 3) % len(vals)]
        lines += [f'li a0, {x:#x}', f'li a1, {y:#x}']
        lines += [f'{op} a2, a0, a1' for op in OPS_RR]
        lines += [f'{op} a3, a0' for op in OPS_R]
        lines += [f'rori a4, a0, {k % 32}']
    lines += ['1: j 1b']
    src = os.path.join(wd, 'zb.S'); open(src, 'w').write('\n'.join(lines) + '\n')
    gcc = ['riscv64-unknown-elf-gcc', '-march=rv32im_zba_zbb', '-mabi=ilp32', '-Wl,-N',
           '-nostdlib', '-static']
    elf0 = os.path.join(wd, 'zb0.elf'); elf8 = os.path.join(wd, 'zb8.elf')
    binf = os.path.join(wd, 'zb.bin')
    subprocess.run(gcc + ['-Wl,-Ttext=0', '-o', elf0, src], check=True)
    subprocess.run(gcc + ['-Wl,-Ttext=0x80000000', '-o', elf8, src], check=True)
    subprocess.run(['riscv64-unknown-elf-objcopy', '-O', 'binary', elf0, binf], check=True)
    ninsn = os.path.getsize(binf) // 4
    # spike: commit log on stderr; only writes from the program (pc >= 0x8000_0000)
    sp = subprocess.run(['spike', '--isa=rv32im_zba_zbb', f'--instructions={ninsn + 20}',
                         '-l', '--log-commits', elf8], capture_output=True, text=True)
    sw = []
    for ln in sp.stderr.splitlines():
        m = re.match(r'core\s+0: 3 0x([0-9a-f]+) \(0x[0-9a-f]+\) x\s*(\d+) 0x([0-9a-f]+)', ln)
        if m and int(m.group(1), 16) >= 0x80000000 and int(m.group(1), 16) < 0x80000000 + 4 * (ninsn - 1):
            sw.append((int(m.group(2)), int(m.group(3), 16)))
    log = os.path.join(wd, 'zb.iss.log')
    subprocess.run([sys.executable, 'iss/iss.py', '--quiet', '--zb', '--log', log, binf],
                   capture_output=True)
    iw = []
    for ln in open(log):
        f = ln.split()
        if len(f) >= 4 and int(f[0], 16) < 4 * (ninsn - 1):
            rd = int(f[2]) if not f[2].startswith('x') else int(f[2][1:])
            if rd: iw.append((rd, int(f[3], 16)))
    bad = sum(1 for a, b in zip(sw, iw) if a != b) + abs(len(sw) - len(iw))
    for i, (a, b) in enumerate(zip(sw, iw)):
        if a != b:
            print(f'write {i}: spike x{a[0]}={a[1]:#010x}  iss x{b[0]}={b[1]:#010x}'); break
    print(f'ZB CHECK: {"PASS" if bad == 0 and sw else "FAIL"} ({len(sw)} spike writes, {len(iw)} ISS writes, {bad} differ)')
    return 0 if bad == 0 and sw else 1

sys.exit(main())
