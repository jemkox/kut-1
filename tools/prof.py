#!/usr/bin/env python3
# prof.py — where the cycles went: tb/w1_soc_tb.sv's -DW1_PROF dump
# ("pc cycles" lines) folded onto the functions of an ELF.
#   prof.py PROF ELF [N]     the top N functions (default 25)
import bisect, subprocess, sys

prof, elf = sys.argv[1], sys.argv[2]
top = int(sys.argv[3]) if len(sys.argv) > 3 else 25
syms = []
for l in subprocess.run(['riscv64-unknown-elf-nm', '-n', '-S', '-C', elf],
                        capture_output=True, text=True).stdout.splitlines():
    f = l.split()
    if len(f) >= 4 and f[2] in 'tTwW':
        syms.append((int(f[0], 16), int(f[1], 16), f[3]))
addrs = [a for a, _, _ in syms]
by, total = {}, 0
for l in open(prof):
    pc, n = l.split()
    pc, n = int(pc, 16), int(n)
    total += n
    i = bisect.bisect_right(addrs, pc) - 1
    name = syms[i][2] if i >= 0 and pc < syms[i][0] + max(syms[i][1], 4) else f'?{pc:08x}'
    by[name] = by.get(name, 0) + n
print(f'{total} awake cycles')
for name, n in sorted(by.items(), key=lambda x: -x[1])[:top]:
    print(f'{n * 100 / total:6.2f} %  {n:>10}  {name}')
