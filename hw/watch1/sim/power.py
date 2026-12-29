# main board power-up and load steps in ngspice. Averaged converters: soft-start ramp, loop bandwidth as output L-R, current limit by input power.
import subprocess,re
from concurrent.futures import ThreadPoolExecutor
def run(name,deck,meas):
    open(name+'.cir','w').write('* '+name+'\n'+deck+'\n'+'\n'.join('.meas tran '+m for m in meas)+'\n.end\n')
    o=subprocess.run(['ngspice','-b',name+'.cir'],capture_output=True,text=True); t=o.stdout+o.stderr
    return {m.split()[0]:(float(x.group(1)) if (x:=re.search(r'^'+m.split()[0].lower()+r'\s*=\s*([-\d.e+]+)',t,re.M|re.I)) else None) for m in meas}
# 1. FPGA domain switch-on. Effective C after DC bias: 1V0 22u, 1V8 12u, 1V2 1.5u, 3V3_SW 7.5u, 3V3_AO 30u
def seq():
    d='''Ven en 0 PWL(0 0 10u 0 10.1u 3.3)
B33 r33 0 V=3.3
L33 r33 a33 1.5u
R33 a33 ao 0.06
Cao ao aoe 30u
Raoe aoe 0 5m
Iesp ao 0 0.10
* TPS22916C: 65 us..1 ms class controlled rise, 60 mohm: ramped gate as slew-limited source
Bsw sw_t 0 V=3.3*min(1,max(0,(time-TD1)/TR1))
Bi ao 0 I=max(0,(v(sw_t)-v(sw))/0.06)
Bo 0 sw I=max(0,(v(sw_t)-v(sw))/0.06)
Csw sw 0 7.5u
Rsw sw 0 55
* TPS62841 / TPS62840: enable delay then soft start
B10 t10 0 V=0.95*min(1,max(0,(time-TD2)/TR2))
R10 t10 v10 0.03
C10 v10 0 22u
B10l v10 0 I=0.12*min(1,max(0,v(v10)/0.95))
B18 t18 0 V=1.8*min(1,max(0,(time-TD2)/TR2))
R18 t18 v18 0.04
C18 v18 0 12u
B18l v18 0 I=0.05*min(1,max(0,v(v18)/1.8))
B12 t12 0 V=min(1.2,max(0,v(v18)-0.1))
R12 t12 v12 0.4
C12 v12 0 1.5u
.tran 1u 6m
'''
    for name,(td1,tr1,td2,tr2) in {'typical':(115e-6,800e-6,500e-6,400e-6),'fast switch, slow bucks':(60e-6,100e-6,1e-3,900e-6),'slow switch, fast bucks':(200e-6,1.6e-3,250e-6,250e-6)}.items():
        dd=d
        for k,v in (('TD1',td1),('TR1',tr1),('TD2',td2),('TR2',tr2)): dd=dd.replace(k,str(v))
        r=run('seq_'+name.split()[0]+name[-3:],dd,['aomin MIN v(ao)','aoend FIND v(ao) AT=5.9m','t10 WHEN v(v10)=0.87','t12 WHEN v(v12)=1.14','t18 WHEN v(v18)=1.71','t33 WHEN v(sw)=3.0','isw MAX i(l33)'])
        yield name,r
# 2. battery and load steps
def step(ocv,rcell,extra,path=.105,label=''):
    # converters are constant-power loads on SYS; amp is class D: supply current follows rectified 200 Hz tone
    d=f'''Voc oc 0 {ocv}
Rc oc bat {rcell}
Lb oc2 bat 1n
R0 oc2 bat 1
Cb bat cbe 65u
Rcb cbe 0 8m
Rp bat sysp {path}
Rt sysp sys 0.045
Cs sys cse 48u
Rse cse 0 6m
B1 sys 0 I=(0.33/0.90)/max(2.2,v(sys))
* ESP32 radio burst: 100 mA idle -> peak on 3V3_AO
Bw sys 0 I={extra['radio']}*3.3/0.88/max(2.2,v(sys))*(time>1m)*(time<3.5m)
Bf sys 0 I={extra['fpga']}/0.85/max(2.2,v(sys))*(time>0.6m)
Bd sys 0 I={extra['disp']}*(time>0.8m)
Bh sys 0 I={extra['hap']}*(time>1.2m)*(time<4m)
Ba sys 0 I={extra['amp']}*abs(sin(6.283*1000*time))*(time>1m)
.tran 2u 6m
'''
    return run('step_'+label,d,['sysmin MIN v(sys)','batmin MIN v(bat)','imax MAX i(vtest)','ib MIN i(voc)'])
if __name__=='__main__':
    for n,r in seq(): print('%-26s'%n,{k:(round(v*1e6) if k[0]=='t' else round(v,3)) if v is not None else None for k,v in r.items()})
    typ=dict(radio=.24,fpga=.15,disp=.045,hap=.07,amp=.35); worst=dict(radio=.355,fpga=.30,disp=.065,hap=.12,amp=.75)
    jobs=[(o,r,l,lab) for o in (3.9,3.6,3.4,3.2) for r in (.18,.35) for l,lab in ((typ,'loud'),(worst,'worst'))]
    with ThreadPoolExecutor(3) as ex: res=list(ex.map(lambda j:step(j[0],j[1],j[2],label=f'{j[0]}_{j[1]}_{j[3]}'),jobs))
    for j,r in zip(jobs,res): print('cell %.1f V, %.2f ohm, %-5s: SYS min %s V, cell min %s V, battery peak %s A'%(j[0],j[1],j[3],*(None if x is None else round(abs(x),2) for x in (r['sysmin'],r['batmin'],r['ib']))))
