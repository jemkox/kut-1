import subprocess,re
# worst main board memory lines: driver 25-50 ohm FPGA pad, 0.09 mm line Z0 about 60-75 ohm, 6.9 ps/mm, 5 pF pad at the memory
def sim(L,Rs,Z,C=5e-12,tr=.6e-9,f=83e6):
    T=1/f/2; open('l.cir','w').write(f"""* line
V1 a 0 PULSE(0 1.8 1n {tr} {tr} {T-tr} {2*T})
R1 a b {Rs}
C1 b 0 3p
T1 b 0 c 0 Z0={Z} TD={L*6.9e-12}
C2 c 0 {C}
.tran 5p 40n
.meas tran vmax MAX v(c) from=1n to=40n
.meas tran vmin MIN v(c) from=1n to=40n
.meas tran td TRIG v(a) VAL=0.9 RISE=2 TARG v(c) VAL=0.9 RISE=2
.end
"""); o=subprocess.run(['ngspice','-b','l.cir'],capture_output=True,text=True).stdout; return [float(re.search(k+r'\s*=\s*([-\d.e+]+)',o).group(1)) for k in('vmax','vmin','td')]
for n,L in (('PS_CK',12.4),('PS_DQ0',10.3),('PS_DQ6',21.6),('PS_CE_N',29.4)):
    r=[sim(L,Rs,Z) for Rs in(25,50) for Z in(55,75)]; print('%-8s %4.1f mm  peak %.2f V  low %.2f V  delay %.0f-%.0f ps'%(n,L,max(x[0] for x in r),min(x[1] for x in r),1e12*min(x[2] for x in r),1e12*max(x[2] for x in r)))
