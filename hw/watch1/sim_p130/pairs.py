# every hole edge to foreign copper below 0.30 mm, per layer -> pairs.csv ; plus annular rings
import pcbnew,sys,math,csv
b=pcbnew.LoadBoard(sys.argv[1]); mm=pcbnew.ToMM; LIM=.30; F=pcbnew.FromMM
cu=list(b.GetEnabledLayers().CuStack()); names=[b.GetLayerName(l) for l in cu]
holes=[]
for t in b.GetTracks():
    if t.Type()==pcbnew.PCB_VIA_T: holes.append((t.GetPosition(),t.GetDrillValue()/2,t.GetNetCode(),t.GetNetname(),'via',t.GetWidth(pcbnew.F_Cu)))
for p in b.GetPads():
    if p.GetDrillSize().x: holes.append((p.GetPosition(),p.GetDrillSize().x/2,p.GetNetCode(),p.GetNetname(),'padhole '+p.GetParentFootprint().GetReference(),p.GetSize().x))
print('holes',len(holes),'layers',names)
items=[(t,l) for t in b.GetTracks() for l in cu if t.IsOnLayer(l)]+[(p,l) for p in b.GetPads() for l in cu if p.IsOnLayer(l)]+[(z,l) for z in b.Zones() if not z.GetIsRuleArea() for l in cu if z.IsOnLayer(l)]
S=[]
for it,l in items:
    zone=it.Type()==pcbnew.PCB_ZONE_T
    sh=it.GetFilledPolysList(l) if zone else it.GetEffectiveShape(l)
    if zone and sh.OutlineCount()==0: continue
    bb=it.GetBoundingBox(); S.append((it,l,sh,bb.GetLeft(),bb.GetTop(),bb.GetRight(),bb.GetBottom(),zone))
out=[]
for i,(p,r,n,nn,k,w) in enumerate(holes):
    R=int(r+F(LIM))
    for it,l,sh,x0,y0,x1,y1,zone in S:
        if it.GetNetCode()==n or p.x<x0-R or p.x>x1+R or p.y<y0-R or p.y>y1+R: continue
        if not sh.Collide(p,R): continue
        lo,hi=0,R
        for _ in range(12):
            m=(lo+hi)//2
            if sh.Collide(p,m): hi=m
            else: lo=m
        typ='zone' if zone else type(it).__name__
        ref=it.GetParentFootprint().GetReference()+'.'+it.GetNumber() if typ=='PAD' else typ
        out.append((i,k,nn,l,b.GetLayerName(l),ref,it.GetNetname(),round(mm(hi-r),4),round(mm(p.x),3),round(mm(p.y),3),round(mm(2*r),3),round(mm(w),3)))
csv.writer(open('pairs.csv','w')).writerows(out)
import collections
print(len(out),sorted(collections.Counter(math.floor(o[7]*50)/50 for o in out).items()))
print('under .2',collections.Counter((o[5] if '.' not in o[5] else 'pad') for o in out if o[7]<.1995))
