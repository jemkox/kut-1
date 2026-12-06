#!/usr/bin/env python3
# gbc_sst.py — turn the SingleStepTests sm83 JSON files into the plain-text
# vectors tb/gbc_cpu_tb.cpp reads (make gbc_cpu_test).
# Usage: gbc_sst.py <dir with v1/*.json> <out file>
# Per test: "T name", "I pc sp a b c d e f h l ime", "M n (addr val)*",
# "F pc sp a b c d e f h l ime", "R n (addr val)*", "C n (kind addr data)*"
# with kind 0 = no access, 1 = read, 2 = write. HALT (76) and STOP (10) are
# left out: the suite models them differently (the core handles them with
# the system's interrupt and wake lines).
import json, os, sys
src, out = sys.argv[1], sys.argv[2]
skip = {'76', '10'}
n = 0
with open(out, 'w') as o:
    for fn in sorted(os.listdir(src)):
        if not fn.endswith('.json') or fn[:-5] in skip:
            continue
        for t in json.load(open(os.path.join(src, fn))):
            i, f = t['initial'], t['final']
            regs = lambda s: ' '.join(str(s[k]) for k in ('pc', 'sp', 'a', 'b', 'c', 'd', 'e', 'f', 'h', 'l', 'ime'))
            o.write('T %s\nI %s\n' % (t['name'].replace(' ', '_'), regs(i)))
            o.write('M %d %s\n' % (len(i['ram']), ' '.join('%d %d' % (a, v) for a, v in i['ram'])))
            o.write('F %s\n' % regs(f))
            o.write('R %d %s\n' % (len(f['ram']), ' '.join('%d %d' % (a, v) for a, v in f['ram'])))
            cyc = []
            for c in t['cycles']:
                if c is None or c[2] is None or c[2][0] != 'r' and c[2][1] != 'w':
                    cyc.append('0 0 0')
                else:
                    cyc.append('%d %d %d' % (1 if c[2][0] == 'r' else 2, c[0], c[1] if c[1] is not None else 0))
            o.write('C %d %s\n' % (len(cyc), ' '.join(cyc)))
            n += 1
print('gbc_sst: %d tests' % n)
