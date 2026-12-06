#!/usr/bin/env python3
# coremark_score.py LOG -- checks a CoreMark run log and prints CoreMark/MHz.
# CoreMark/MHz = iterations / (cycles / 1e6); it does not depend on the
# CPU_HZ the port reports seconds with. The cycles are the harness's whole-run
# count (#BENCH cycles=, start-up included, so slightly pessimistic): the
# core's mcycle counts retired instructions, like the ISS it is checked
# against, so CoreMark's own "Total ticks" are instructions, not cycles.
# Exits 1 unless CoreMark validated its CRCs.
import re
import sys

log = open(sys.argv[1]).read()
it = re.search(r'^Iterations\s*:\s*(\d+)', log, re.M)
ticks = re.search(r'^Total ticks\s*:\s*(\d+)', log, re.M)
bench = re.search(r'^#BENCH cycles=(\d+)', log, re.M)
ok = 'Correct operation validated' in log and 'ERROR' not in log
if not (it and (bench or ticks)):
    print('COREMARK FAIL: no Iterations / cycle count in log')
    sys.exit(1)
iters = int(it.group(1))
cyc = int(bench.group(1)) if bench else int(ticks.group(1))
what = 'cycles, whole run' if bench else 'ticks'
print(f'CoreMark/MHz = {iters / (cyc / 1e6):.3f}  ({iters} iterations in {cyc} {what}, '
      f'{cyc / iters:.0f} per iteration; {iters / (cyc / 1e6) * 75:.0f} at 75 MHz)')
if bench and ticks:
    print(f'  (instructions in the timed part: {int(ticks.group(1))}, '
          f'IPC {int(ticks.group(1)) / cyc:.2f})')
if not ok:
    print('COREMARK FAIL: CRCs not validated (see log)')
    sys.exit(1)
print('COREMARK PASS: CRCs validated')
