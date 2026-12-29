# main board fast lines: memory at each FPGA drive, neighbour crosstalk, display and SPI lines. ngspice, lengths from the board.
import subprocess,re,math
from concurrent.futures import ThreadPoolExecutor
def sp(tag,deck,meas):
    open(tag+'.cir','w').write('* '+tag+'\n'+deck+'\n'+'\n'.join('.meas tran '+m for m in meas)+'\n.end\n')
    t=subprocess.run(['ngspice','-b',tag+'.cir'],capture_output=True,text=True).stdout
    return [float(x.group(1)) if (x:=re.search(r'^'+m.split()[0]+r'\s*=\s*([-\d.e+]+)',t,re.M|re.I)) else float('nan') for m in meas]
def line(tag,L,Rs,tr,V,f,Z=65,C=5e-12,via=0,extra=''):
    T=1/f/2; cv=via*.15e-12
    return sp(tag,f'''V1 a 0 PULSE(0 {V} 1n {tr} {tr} {T-tr} {2*T})
R1 a b {Rs}
C1 b 0 3p
T1 b 0 c 0 Z0={Z} TD={L*6.9e-12}
C2 c 0 {C+cv}
{extra}
.tran 10p {1e-9+6*T}''',['vmax MAX v(c)','vmin MIN v(c)',f'td TRIG v(a) VAL={V/2} RISE=2 TARG v(c) VAL={V/2} RISE=2',f'rt TRIG v(c) VAL={V*.2} RISE=2 TARG v(c) VAL={V*.8} RISE=2'])

print('LCD_CLK, ESP32 or FPGA to the panel, with softer drive')
for who,L,v,f in (('ESP32 40 MHz',75.9,5,40e6),('FPGA 50 MHz',88.4,7,50e6)):
    for Rs,tr in ((30,1e-9),(55,1.5e-9),(70,2e-9),(110,3e-9)):
        for C in (8e-12,15e-12):
            q=line('l'+re.sub(r'\W','',who)+str(Rs)+str(C),L,Rs,tr,3.3,f,65,C,v); print(f'{who} source {Rs} ohm, {C*1e12:.0f} pF: peak {q[0]:.2f} low {q[1]:.2f} V rise {q[3]*1e9:.1f} ns (half period {5e8/f:.1f})')
