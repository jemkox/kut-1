# realistic peaks: MAX98357A at 3 dB into 6 ohm (R616 100k to BQ_SYS), BLE only (no Wi-Fi in the firmware)
from power import step
from concurrent.futures import ThreadPoolExecutor
L={'BLE normal power, everything on':dict(radio=.05,fpga=.30,disp=.065,hap=.12,amp=.35),'BLE at maximum power, everything on':dict(radio=.24,fpga=.30,disp=.065,hap=.12,amp=.35),'same, sound at 50 %':dict(radio=.24,fpga=.30,disp=.065,hap=.12,amp=.09)}
J=[(n,o,r) for n in L for o in (4.1,3.7,3.4) for r in (.18,.35)]
with ThreadPoolExecutor(3) as ex: R=list(ex.map(lambda j:step(j[1],j[2],L[j[0]],label='r%d'%J.index(j)),J))
for j,r in zip(J,R): print('%-38s cell %.1f V %.2f ohm: SYS %.2f V, cell %.2f V, peak %.2f A'%(*j,r['sysmin'],r['batmin'],abs(r['ib'])))
