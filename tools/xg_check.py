#!/usr/bin/env python3
# xg_check.py — checks the ISS's Xw1game (iss.py --xg) against the C reference
# model in include/w1/custom_isa.h (compiled for the host).
# Generates a program running every Xw1game instruction on edge-case and
# random packed operands, with results used right away by the next custom
# instruction (forwarding / stalls on the RTL), runs it on the ISS, and
# compares every custom-instruction result with the C model.
#   usage: xg_check.py WORKDIR [N_RANDOM]
# WORKDIR/xg.bin is left for the RTL run (make CPU=v2 xg_test).
import os, random, subprocess, sys

EDGE16 = [0, 1, -1, 2, -2, 0x7FFF, -0x8000, 0x100, -0x100, 0x1234, -0x1234, 181, -181]

def main():
    wd = sys.argv[1]; n = int(sys.argv[2]) if len(sys.argv) > 2 else 200
    os.makedirs(wd, exist_ok=True)
    rnd = random.Random(7)
    def pk(x, y): return (x & 0xFFFF) | ((y & 0xFFFF) << 16)
    pairs = []
    for x in EDGE16:
        for y in (EDGE16[0], EDGE16[5], EDGE16[6], EDGE16[2]):
            pairs.append((pk(x, y), pk(y, -x)))
    pairs += [(rnd.getrandbits(32), rnd.getrandbits(32)) for _ in range(n)]
    # program: a0, a1 operands; a2 PADD, a3 PSUB, a4 PMUL(sh), a5 DIST,
    # then dependent: a6 = DIST(a4, a2), a7 = PADD(a6, a4); Xw1ai: t0 = DOT4(a0, a1),
    # t1 = DOT4(t0, a7) (uses the DOT4 result at once)
    asm = ['.option norvc', '.globl _start', '_start:']
    ops = []                                   # (kind, sh) per custom result, in order
    for k, (a, b) in enumerate(pairs):
        sh = k % 16
        asm += [f'li a0, {a:#x}', f'li a1, {b:#x}',
                '.insn r 0x0B, 0, 0, a2, a0, a1',
                '.insn r 0x0B, 1, 0, a3, a0, a1',
                f'.insn r 0x0B, 2, {sh}, a4, a0, a1',
                '.insn r 0x0B, 3, 0, a5, a0, a1',
                '.insn r 0x0B, 3, 0, a6, a4, a2',
                '.insn r 0x0B, 0, 0, a7, a6, a4',
                '.insn r 0x0B, 4, 0, t0, a0, a1',
                '.insn r 0x0B, 4, 0, t1, t0, a7']
        ops.append((a, b, sh))
    asm += ['1: j 1b']
    src = os.path.join(wd, 'xg.S'); open(src, 'w').write('\n'.join(asm) + '\n')
    elf = os.path.join(wd, 'xg.elf'); binf = os.path.join(wd, 'xg.bin')
    subprocess.run(['riscv64-unknown-elf-gcc', '-march=rv32im', '-mabi=ilp32', '-nostdlib',
                    '-static', '-Wl,-N', '-Wl,-Ttext=0', '-o', elf, src], check=True)
    subprocess.run(['riscv64-unknown-elf-objcopy', '-O', 'binary', elf, binf], check=True)
    ninsn = os.path.getsize(binf) // 4
    # C reference model on the host
    csrc = os.path.join(wd, 'xg_ref.c'); cexe = os.path.join(wd, 'xg_ref')
    open(csrc, 'w').write(r'''
#include <stdio.h>
#include "w1/custom_isa.h"
int main(void) {
    unsigned a, b, sh;
    while (scanf("%x %x %u", &a, &b, &sh) == 3) {
        uint32_t padd = w1_ref_padd16(a, b), psub = w1_ref_psub16(a, b);
        uint32_t pmul = w1_ref_pmul16_shr(a, b, sh), dist = w1_ref_dist_approx(a, b);
        uint32_t d2 = w1_ref_dist_approx(pmul, padd), p2 = w1_ref_padd16(d2, pmul);
        uint32_t t0 = (uint32_t)w1_ref_dot4(a, b), t1 = (uint32_t)w1_ref_dot4(t0, p2);
        printf("%08x\n%08x\n%08x\n%08x\n%08x\n%08x\n%08x\n%08x\n", padd, psub, pmul, dist, d2, p2,
               t0, t1);
    }
    return 0;
}
''')
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    subprocess.run(['gcc', '-O2', '-std=c11', '-Wall', '-I', os.path.join(root, 'include'),
                    '-o', cexe, csrc], check=True)
    ref = subprocess.run([cexe], input=''.join(f'{a:x} {b:x} {sh}\n' for a, b, sh in ops),
                         capture_output=True, text=True, check=True).stdout.split()
    exp = [int(v, 16) for v in ref]
    log = os.path.join(wd, 'xg.iss.log')
    subprocess.run([sys.executable, 'iss/iss.py', '--quiet', '--xg', '--log', log, binf],
                   capture_output=True)
    got = []
    for ln in open(log):
        f = ln.split()
        if len(f) >= 4 and int(f[0], 16) < 4 * (ninsn - 1) and int(f[1], 16) & 0x7F == 0x0B:
            got.append(int(f[3], 16))
    bad = sum(1 for g, e in zip(got, exp) if g != e) + abs(len(got) - len(exp))
    for i, (g, e) in enumerate(zip(got, exp)):
        if g != e:
            a, b, sh = ops[i // 8]
            print(f'result {i} (op {i % 8}, a={a:#010x} b={b:#010x} sh={sh}): '
                  f'ISS {g:#010x}  C model {e:#010x}')
            break
    ok = bad == 0 and len(exp) > 0
    print(f'XG CHECK: {"PASS" if ok else "FAIL"} ({len(exp)} C-model results, '
          f'{len(got)} ISS results, {bad} differ)')
    return 0 if ok else 1

sys.exit(main())
