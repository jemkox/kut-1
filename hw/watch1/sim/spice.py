# main board power nets as a resistor network in ngspice (tracks split at junctions, vias as resistors)
import pcbnew,math,subprocess,re,collections
b=pcbnew.LoadBoard('/home/jemko/watch1/hw/watch1/kut1/dfm/P131/watch1.kicad_pcb'); TH={pcbnew.F_Cu:.035,pcbnew.B_Cu:.035}; RHO=1.9e-5
C={'VBAT':(['J101.1'],{'U101.C2':.97}),'BQ_SYS':(['U101.B2'],{'U103.1':.15,'U103.2':.15,'U105.2':.12,'U106.B1':.06,'U608.7':.15,'U608.8':.15,'U607.10':.12,'J501.10':.065}),
'RX_AC2':(['J801.2'],{'U801.B1':.3,'U801.B2':.3}),'SPK_P':(['U608.9'],{'J602.1':.45}),'1V8_SW':(['L103.2'],{'U401.D1':.03,'U401.E4':.03,'U301.F10':.02,'U301.J6':.02,'U107.3':.03}),'3V3_SW':(['U104.A1'],{'U402.8':.025,'X301.4':.005,'U301.A4':.02,'U301.G3':.02,'U301.J9':.02})}
for net,(src,ld) in C.items():
    seg=[];via=[]
    for t in b.GetTracks():
        if t.GetNetname()!=net: continue
        s,e=t.GetStart(),t.GetEnd()
        if t.Type()==pcbnew.PCB_VIA_T: via.append((s.x/1e6,s.y/1e6))
        else: seg.append((t.GetLayer(),s.x/1e6,s.y/1e6,e.x/1e6,e.y/1e6,t.GetWidth()/1e6))
    pads=[(p.GetParentFootprint().GetReference()+'.'+p.GetNumber(),p) for p in b.GetPads() if p.GetNetname()==net]
    pts=collections.defaultdict(set)
    for l,x0,y0,x1,y1,w in seg: pts[l]|={(x0,y0),(x1,y1)}
    for x,y in via:
        for l in {s[0] for s in seg}: pts[l].add((x,y))
    par={}; 
    def f(a):
        par.setdefault(a,a)
        while par[a]!=a: a=par[a]
        return a
    out=[]; n=0
    for l,x0,y0,x1,y1,w in seg:
        L=math.hypot(x1-x0,y1-y0); on=[]
        for x,y in pts[l]:
            if L==0: continue
            t=((x-x0)*(x1-x0)+(y-y0)*(y1-y0))/L/L
            if -1e-6<=t<=1+1e-6 and math.hypot(x-x0-t*(x1-x0),y-y0-t*(y1-y0))<w/2: on.append((t,(l,x,y)))
        on.sort(); 
        for (t0,a),(t1,c) in zip(on,on[1:]): out.append((a,c,max(1e-6,RHO*(t1-t0)*L/(w*TH.get(l,.0152)))))
    for x,y in via:
        ls=[l for l in pts]; 
        for a,c in zip(ls,ls[1:]): out.append(((a,x,y),(c,x,y),1e-3))
    for k,p in pads:
        l=pcbnew.F_Cu if p.IsOnLayer(pcbnew.F_Cu) else pcbnew.B_Cu; hit=[q for q in pts[l] if p.HitTest(pcbnew.VECTOR2I(int(q[0]*1e6),int(q[1]*1e6)))]
        for q in hit: out.append((('pad',k),(l,)+q,1e-5))
    ids={}; g=lambda a:ids.setdefault(a,len(ids)+1); nl='* %s\n'%net
    for i,(a,c,r) in enumerate(out): nl+='R%d n%d n%d %g\n'%(i,g(a),g(c),r)
    for i,k in enumerate(src): nl+='V%d n%d 0 0\n'%(i,g(('pad',k)))
    for i,(k,a) in enumerate(ld.items()): nl+='I%d n%d 0 %g\n'%(i,g(('pad',k)),a)
    for a in list(ids.values()): nl+='Rg%d n%d 0 1e9\n'%(a,a)
    nl+='.control\nop\n'+''.join('print v(n%d)\n'%ids[('pad',k)] for k in ld)+'.endc\n.end\n'; open('n.cir','w').write(nl)
    o=subprocess.run(['ngspice','-b','n.cir'],capture_output=True,text=True).stdout; v=[float(x) for x in re.findall(r'v\(n\d+\) = ([-\d.e+]+)',o)]
    print('ngspice %-7s worst drop %.1f mV'%(net,-1e3*min(v)),dict(zip(ld,[round(-1e3*x,1) for x in v])))
