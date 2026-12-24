import pcbnew,numpy as np,math,sys
from scipy.sparse import coo_matrix,diags
from scipy.sparse.linalg import cg,spsolve
b=pcbnew.LoadBoard('/home/jemko/watch1/hw/watch1/kut1/dfm/P130/watch1.kicad_pcb'); RHO=1.9e-5  # ohm mm, about 45 C
L=[pcbnew.F_Cu,pcbnew.In1_Cu,pcbnew.In2_Cu,pcbnew.In3_Cu,pcbnew.In4_Cu,pcbnew.In5_Cu,pcbnew.In6_Cu,pcbnew.B_Cu]; T=[.035]+[.0152]*6+[.035]
def solve(net,src,loads,h):
    N=int(40/h); m=np.zeros((8,N,N),bool); g=(np.arange(N)+.5)*h+80
    def cap(l,x0,y0,x1,y1,r):
        i0,i1=[int(max(0,min(N,(v-80)/h))) for v in (min(x0,x1)-r-h,max(x0,x1)+r+2*h)]; j0,j1=[int(max(0,min(N,(v-80)/h))) for v in (min(y0,y1)-r-h,max(y0,y1)+r+2*h)]
        X,Y=g[None,i0:i1],g[j0:j1,None]; dx,dy=x1-x0,y1-y0; q=dx*dx+dy*dy; t=np.clip(((X-x0)*dx+(Y-y0)*dy)/q,0,1) if q else 0
        m[l,j0:j1,i0:i1]|=(X-x0-t*dx)**2+(Y-y0-t*dy)**2<=r*r
    vias=[]
    for t in b.GetTracks():
        if t.GetNetname()!=net: continue
        s,e=t.GetStart(),t.GetEnd()
        if t.Type()==pcbnew.PCB_VIA_T: vias.append((s.x/1e6,s.y/1e6)); [cap(l,s.x/1e6,s.y/1e6,s.x/1e6,s.y/1e6,.125) for l in (0,7)]
        else: cap(L.index(t.GetLayer()),s.x/1e6,s.y/1e6,e.x/1e6,e.y/1e6,t.GetWidth()/2e6)
    pc={}
    for p in b.GetPads():
        if p.GetNetname()!=net: continue
        q=p.GetBoundingBox(); l=0 if p.IsOnLayer(L[0]) else 7; x0,y0,x1,y1=q.GetX()/1e6,q.GetY()/1e6,q.GetRight()/1e6,q.GetBottom()/1e6
        i0,i1,j0,j1=[int(round((v-80)/h)) for v in (x0,x1,y0,y1)]; i1=max(i1,i0+1); j1=max(j1,j0+1); m[l,j0:j1,i0:i1]=True; pc[p.GetParentFootprint().GetReference()+'.'+p.GetNumber()]=(l,(j0+j1)//2,(i0+i1)//2)
    for z in b.Zones():
        if z.GetNetname()!=net or z.GetIsRuleArea(): continue
        from PIL import Image,ImageDraw
        for la in z.GetLayerSet().CuStack():
            f=z.GetFilledPolysList(la); im=Image.new('1',(N,N)); d=ImageDraw.Draw(im)
            for k in range(f.OutlineCount()):
                pts=lambda o:[((o.CPoint(i).x/1e6-80)/h,(o.CPoint(i).y/1e6-80)/h) for i in range(o.PointCount())]
                d.polygon(pts(f.Outline(k)),fill=1)
                for q in range(f.HoleCount(k)): d.polygon(pts(f.Hole(k,q)),fill=0)
            m[L.index(la)]|=np.array(im)
    idx=-np.ones(m.shape,int); idx[m]=np.arange(m.sum()); I,J,G=[],[],[]
    for l in range(8):
        gs=T[l]/RHO
        for a,c in ((idx[l,:,:-1],idx[l,:,1:]),(idx[l,:-1],idx[l,1:])):
            k=(a>=0)&(c>=0); I.append(a[k]); J.append(c[k]); G.append(np.full(k.sum(),gs))
    for x,y in vias:
        i,j=int((x-80)/h),int((y-80)/h); on=[idx[l,j,i] for l in range(8)]; pr=None
        for l in range(8):
            if on[l]>=0:
                if pr is not None: I.append([on[pr]]);J.append([on[l]]);G.append([math.pi*.15*.018/(RHO*.115*(l-pr))])
                pr=l
    I,J,G=map(np.concatenate,(I,J,G)); n=int(m.sum()); A=coo_matrix((np.r_[-G,-G,G,G],(np.r_[I,J,I,J],np.r_[J,I,I,J])),(n,n)).tocsr()
    rhs=np.zeros(n); nd={}
    for k,a in loads.items(): c=idx[pc[k]]; assert c>=0,k; rhs[c]-=a; nd[k]=c
    big=1e7; D=np.zeros(n)
    for k in src: D[idx[pc[k]]]+=big
    M=A+diags(D+1e-9); 
    if n<450000: v=spsolve(M.tocsc(),rhs)
    else: v,info=cg(M,rhs,rtol=1e-7,maxiter=6000,M=diags(1/M.diagonal())); 
    # current density: A per mm width
    V=np.full(m.shape,np.nan); V[m]=v; jm=[0,0]
    P=float(-(rhs@v)); worst=min((v[c],k) for k,c in nd.items())
    best=(0,)
    for l in range(8):
        gx=np.abs(np.nan_to_num(np.diff(V[l],axis=1)))*T[l]/RHO/h; gy=np.abs(np.nan_to_num(np.diff(V[l],axis=0)))*T[l]/RHO/h
        from scipy.ndimage import uniform_filter
        for gg in (gx,gy):
            s=uniform_filter(gg,3); k=np.unravel_index(s.argmax(),s.shape)
            if s[k]>best[0]: best=(float(s[k]),l,round(k[1]*h-20,1),round(20-k[0]*h,1))
    print('%-8s I %.2f A  drop %.1f mV at %-8s loss %.1f mW  densest %.1f A/mm on layer %d at (%.1f, %.1f)  n=%d'%(net,sum(loads.values()),-1e3*worst[0],worst[1],1e3*P,*best,n),flush=True)
C={'VBAT':(['J101.1'],{'U101.C2':.97}),
'BQ_SYS':(['U101.B2'],{'U103.1':.15,'U103.2':.15,'U103.10':.0,'U105.2':.12,'U106.B1':.06,'U608.7':.15,'U608.8':.15,'U607.10':.12,'J501.10':.065}),
'3V3_AO':(['U103.6'],{'U201.2':.06,'U201.3':.06,'U201.46':.01,'U104.A2':.06,'J501.8':.03,'J603.2':.04,'U601.21':.005}),
'3V3_SW':(['U104.A1'],{'U402.8':.025,'X301.4':.005,'U301.A4':.02,'U301.G3':.02,'U301.J9':.02}),
'1V0_SW':(['L102.2'],{k:.06 for k in ('U301.C8','U301.D9','U301.E9','U301.F4','U301.F8')}),
'1V8_SW':(['L103.2'],{'U401.D1':.03,'U401.E4':.03,'U301.F10':.02,'U301.J6':.02,'U107.3':.03}),
'1V2_SW':(['U107.1'],{'U301.K3':.03}),
'RX_OUT':(['U801.D1','U801.D2','U801.D3','U801.D4'],{'R804.1':.40}),'VCHG':(['R804.2'],{'U101.A2':.40}),
'RX_AC2':(['J801.2'],{'U801.B1':.3,'U801.B2':.3}),'SPK_P':(['U608.9'],{'J602.1':.45})}
for n in sys.argv[1:]:
    s,l=C[n]; solve(n,s,{k:v for k,v in l.items() if v},.05 if n in('3V3_AO','1V0_SW') else .03)
