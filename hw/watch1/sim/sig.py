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
# LVCMOS18 pad impedance by drive (estimate: Vol .45 V at rated I gives the weak limit; strong corner about 0.45x)
R={8:(25,56),4:(50,110),2:(95,225)}
jobs=[]
for n,L,v,f in (('PS_CK',12.4,2,83e6),('PS_DQ6',21.6,5,83e6),('PS_CE_N',29.4,6,20e6)):
    for d,(a,b) in R.items():
        for Rs in (a,b):
            for Z in (55,75): jobs.append((n,d,Rs,Z,L,v,f,(.5 if d==8 else .8 if d==4 else 1.2)*1e-9))
def go(j): n,d,Rs,Z,L,v,f,tr=j; return line(f'm_{n}_{d}_{Rs}_{Z}',L,Rs,tr,1.8,f,Z,via=v)
with ThreadPoolExecutor(3) as ex: r=list(ex.map(go,jobs))
for n in ('PS_CK','PS_DQ6','PS_CE_N'):
    for d in R:
        x=[q for j,q in zip(jobs,r) if j[0]==n and j[1]==d]; print(f'{n:8s} drive {d} mA: peak {max(q[0] for q in x):.2f} V  low {min(q[1] for q in x):.2f} V  delay {min(q[2] for q in x)*1e12:.0f}-{max(q[2] for q in x)*1e12:.0f} ps')
# crosstalk: two edge-coupled 0.09 mm stripline/microstrip tracks, 0.10 mm gap. kC=kL about 0.22 (tight, high side)
def xt(tag,Lc,Ltot,Ra,Rv,tr,V,C=6e-12):
    n=max(4,int(Lc)); l=6.9e-12*65; c=6.9e-12/65; k=.22; dl=Lc/n; s=''
    for i in range(n): s+=f'La{i} a{i} a{i+1} {l*dl}\nLv{i} v{i} v{i+1} {l*dl}\nK{i} La{i} Lv{i} {k}\nCa{i} a{i+1} 0 {c*dl*(1-k)}\nCv{i} v{i+1} 0 {c*dl*(1-k)}\nCm{i} a{i+1} v{i+1} {c*dl*k}\n'
    return sp(tag,f'''V1 s 0 PULSE(0 {V} 1n {tr} {tr} 6n 12n)
Ra s a0 {Ra}
Rv v0 0 {Rv}
{s}T1 a{n} 0 ae 0 Z0=65 TD={max(.5,Ltot-Lc)*6.9e-12}
T2 v{n} 0 ve 0 Z0=65 TD={max(.5,Ltot-Lc)*6.9e-12}
Cae ae 0 {C}
Cve ve 0 {C}
.tran 10p 25n''',['vmax MAX v(ve)','vmin MIN v(ve)'])
print('\ncrosstalk on a quiet line (noise limit about 0.35*Vcc = 0.63 V at 1.8 V, 0.8 V at 3.3 V)')
for t,Lc,Lt,Ra,Rv,tr,V in (('PS_DQ2 on PS_DQ0',4.2,12.8,25,56,.5e-9,1.8),('PS_DQ5 on PS_DQS',3.9,17.5,25,56,.5e-9,1.8),('PS_DQ1 on PS_DQ4',3.5,18.6,25,56,.5e-9,1.8),('FPGA_DISP_TE on LCD_CS_N',3.9,37.9,25,50,1e-9,3.3),('ESP_SPI2_SCLK on I2S_DIN',3.6,22.4,30,50,1.5e-9,3.3),('LINK_RX on SPI2_SCLK',4.7,59.3,30,60,1.5e-9,3.3),('SPI2_SCLK on NAND_CS_N',2.2,34.9,30,60,1.5e-9,3.3),('LCD_CLK on HALL_INT_N (100k pull-up)',2.6,31,30,1e5,1.5e-9,3.3)):
    a,b=xt('x_'+re.sub(r'\W','',t),Lc,Lt,Ra,Rv,tr,V); print(f'{t:38s} +{a:.2f} / {b:.2f} V')
print('\ndisplay and SPI lines, 3.3 V, 50 MHz unless given (flex 45 mm added to LCD, 5 ohm bus switch)')
for t,L,v,Rs,f in (('LCD_CLK from ESP32',30.9+45,5,30,80e6),('LCD_D0 from ESP32',36.9+45,8,30,40e6),('LCD_CLK from FPGA',12.5+30.9+45,7,30,75e6),('SPI2_SCLK (no source resistor)',14.1+59.3,11,30,40e6),('SPI2_SCLK (33 ohm)',14.1+59.3,11,63,40e6),('NAND_SCK (33 ohm)',13.3+15,4,58,75e6)):
    for tr in (1e-9,2e-9):
        q=line('d_'+re.sub(r'\W','',t)+str(tr),L,Rs,tr,3.3,f,65,8e-12,v); print(f'{t:32s} edge {tr*1e9:.0f} ns: peak {q[0]:.2f} low {q[1]:.2f} V, rise {q[3]*1e9:.1f} ns, delay {q[2]*1e9:.2f} ns')
