import pcbnew,sys,math,collections,numpy as np
sys.path.insert(0,'../gen'); import planes
b=pcbnew.LoadBoard(sys.argv[1]); RF=set(planes.RF_NETS); PL={'GND','3V3_AO','1V0_SW'}
POWER=PL|{"BQ_SYS","VBAT","VCHG","RX_OUT","RX_RECT","RX_AC1","RX_AC2","RX_L","BB_LX1","BB_LX2","B10_SW","B18_SW","3V3_SW","1V8_SW","1V2_SW","LRA_P","LRA_N","SPK_P","SPK_N"}
VIP={"U301","U801","U101","U104","U106"}
T=[t for t in b.GetTracks() if t.GetNetname() in POWER|RF]
vs=[t for t in T if t.Type()==pcbnew.PCB_VIA_T]; sg=[t for t in T if t.Type()!=pcbnew.PCB_VIA_T]
S=np.array([(t.GetStart().x,t.GetStart().y,t.GetEnd().x,t.GetEnd().y) for t in sg],float)/1e6; sw=np.array([t.GetWidth()/2e6 for t in sg]); sn=np.array([t.GetNetname() for t in sg],object)
kill={}; why=collections.Counter()
def isvip(v): 
    p=v.GetPosition(); return any(q.GetNetCode()==v.GetNetCode() and q.GetParentFootprint().GetReference() in VIP and math.hypot(q.GetPosition().x-p.x,q.GetPosition().y-p.y)<60000 for q in b.GetPads())
pads=[p for p in b.GetPads() if p.GetNumber()]
def rm(t,w): kill[t.m_Uuid.AsString()]=t; why[(w,t.GetNetname())]+=1
for v in vs:
    n=v.GetNetname(); p=v.GetPosition(); x,y=p.x/1e6,p.y/1e6; r=v.GetDrillValue()/2e6
    d=S[:,2:]-S[:,:2]; l=(d**2).sum(1); l[l==0]=1e-12; t=np.clip(((x-S[:,0])*d[:,0]+(y-S[:,1])*d[:,1])/l,0,1)
    g=np.hypot(x-S[:,0]-t*d[:,0],y-S[:,1]-t*d[:,1])-sw-r; bad=[i for i in np.where((g<.1699)&(sn!=n))[0] if sg[i].m_Uuid.AsString() not in kill]
    pb=False
    for q in pads:
        if q.GetNetCode()!=v.GetNetCode() and abs(q.GetPosition().x-p.x)<3e6 and abs(q.GetPosition().y-p.y)<3e6:
            lim=.1499 if min(q.GetSize().x,q.GetSize().y)<280000 else .1699
            for L in (pcbnew.F_Cu,pcbnew.B_Cu):
                if q.IsOnLayer(L) and q.GetEffectiveShape(L).Collide(p,int((r+lim)*1e6)): pb=True
    if pb and n not in RF and not isvip(v): rm(v,'via-pad'); continue
    if not bad: continue
    if n in PL and not isvip(v): rm(v,'via'); continue
    for i in bad:
        if sn[i] not in RF: rm(sg[i],'track')
        elif not isvip(v): rm(v,'via-rf')
print(len(kill),'power items freed',dict(collections.Counter(k[0] for k in why.elements()))); print(collections.Counter(k[1] for k in why.elements()))
for t in kill.values(): b.Delete(t)
pcbnew.SaveBoard(sys.argv[2],b)
import os; sys.stdout.flush(); os._exit(0)
