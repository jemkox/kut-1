# steady heat, 3-D finite volumes, whole watch. xy 0.5 mm. k in W/mK, h in W/m2K
import numpy as np; from scipy.sparse import coo_matrix,diags; from scipy.sparse.linalg import cg
dx=.5; n=92; c=(np.arange(n)+.5)*dx-n*dx/2; X,Y=np.meshgrid(c,c); R=np.hypot(X,Y)
zb=[-3.92,-3.4,-3.1,-2.4,-1.6,-.8,-.4,.1,.9,1.7,2.5,3.3,4.1,4.9,5.25,6.05,6.7,7.3,7.85,8.67,8.77,9.77]; dz=np.diff(zb); nz=len(dz); zm=np.array(zb[:-1])+dz/2
TI,PEEK,AIR,SAP,GL,CELLR,CELLZ,FR=6.7,.29,.035,30.,1.0,8.,.8,None
kx=np.zeros((nz,n,n)); kz=np.zeros((nz,n,n)); 
def put(k,mask,a,b=None): kx[k][mask]=a; kz[k][mask]=a if b is None else b
for k,z in enumerate(zm):
    put(k,R<22.2,AIR)
    if z>0: put(k,(R>=19.9)&(R<22.4),TI); put(k,(R>=18.9)&(R<19.9)&(z<5.25),PEEK)
    else:
        put(k,R<22.2,PEEK)
        if z>-.5: put(k,R<18.1,AIR)
        w=np.hypot(X-.7,Y-1.6)
        if z<-3.1: put(k,w<9,SAP)
        elif z<-.5: put(k,w<7.6,AIR)
        if -3.18<z: 
            q=np.hypot(X,Y+13.5)<5.4
            put(k,q,AIR); 
            if z<-1.5: put(k,q,20.,3.)      # coil and ferrite
            put(k,(abs(X+13.1)<4)&(abs(Y+2)<6.5)&(z<-.7),5.); put(k,np.hypot(X+9.5,Y+12)<3,20.)
    if .1<z<4.9: put(k,R<17.5,CELLR,CELLZ)
    if 5.25<z<6.05: put(k,R<19.5,None or (385*(.7*(2*.035)*.35+6*.0152*.75)/.8+.4),.45)   # copper coverage 25 % outer, 75 % inner
    if 6.05<z<7.3: put(k,R<18.8,.35,.6)      # chips and passives: about 40 % filled
    if 7.85<z<8.67: put(k,R<19.6,1.2)
    if 8.67<z<8.77: put(k,(R<21.3),.2)
    if z>8.77: put(k,R<21.25,SAP); put(k,(R>=21.25)&(R<22.3),TI)
act=kx>0; idx=-np.ones(act.shape,int); idx[act]=np.arange(act.sum()); N=int(act.sum())
CH=dict(U101=(-5,-3.6),U103=(11.8,-8.4),U105=(-12,10.6),U106=(-13.4,4.8),U201=(7.5,3),U301=(-5,1),U401=(-3,9.5),U402=(6.5,-5.6),U607=(-11.6,1.8),U608=(-10.2,7),U801=(-9.7,-9),L=(-9,12.4)); SZ=dict(U201=3.5,U301=3,U401=3.4,U402=3,U608=1.5,U607=1.5,U801=1.2)
def run(name,P,amb,wrist,h=10.):
    I,J,G=[],[],[]; D=np.zeros(N); q=np.zeros(N); A=dx*dx*1e-6
    for ax in (1,2):
        a=[slice(None)]*3; b=[slice(None)]*3; a[ax]=slice(0,-1); b[ax]=slice(1,None); a,b=tuple(a),tuple(b)
        m=act[a]&act[b]; g=2*kx[a]*kx[b]/np.where(m,kx[a]+kx[b],1)*(dz[:,None,None]*1e-3); I.append(idx[a][m]);J.append(idx[b][m]);G.append(g[m])
        for s,o in ((a,b),(b,a)):          # outer side walls
            e=act[s]&~act[o]&(zm[:,None,None]>-1); ii=idx[s][e]; gg=(h*dz[:,None,None]*1e-3*dx*1e-3*np.pi/4*np.ones(act[s].shape))[e]; np.add.at(D,ii,gg); np.add.at(q,ii,gg*amb)
    m=act[:-1]&act[1:]; g=A/(dz[:-1,None,None]*.5e-3/np.where(kz[:-1]>0,kz[:-1],1)+dz[1:,None,None]*.5e-3/np.where(kz[1:]>0,kz[1:],1)); I.append(idx[:-1][m]);J.append(idx[1:][m]);G.append(g[m])
    t=idx[-1][act[-1]]; D[t]+=h*A; q[t]+=h*A*amb; bt=idx[0][act[0]]
    hb,Tb=(60.,33.5) if wrist else (4.,amb); D[bt]+=hb*A; q[bt]+=hb*A*Tb
    kb=[k for k,z in enumerate(zm) if 5.25<z<6.05][0]; loc={}
    for r,w in P.items():
        if r=='display': m=np.zeros(act.shape,bool); m[[k for k,z in enumerate(zm) if 7.85<z<8.67][0]]=R<18
        elif r=='coil': m=np.zeros(act.shape,bool); m[[k for k,z in enumerate(zm) if -3.18<z<-1.5]]=np.hypot(X,Y+13.5)<5.3
        elif r=='metal': m=np.zeros(act.shape,bool); m[[k for k,z in enumerate(zm) if .1<z<.9]]=np.hypot(X,Y+10)<7
        else:
            x,y=CH[r]; s=SZ.get(r,1.); m=np.zeros(act.shape,bool); m[kb]=(abs(X-x)<=s)&(abs(Y-y)<=s)
        q[idx[m]]+=w/m.sum(); loc[r]=m
    I,J,G=map(np.concatenate,(I,J,G)); M=(coo_matrix((np.r_[-G,-G,G,G],(np.r_[I,J,I,J],np.r_[J,I,I,J])),(N,N))+diags(D)).tocsr()
    T,info=cg(M,q,rtol=1e-8,maxiter=20000,M=diags(1/M.diagonal())); V=np.full(act.shape,np.nan); V[act]=T
    cell=V[(zm>.1)&(zm<4.9)][:,R<17.4]; hot=max((V[loc[r]].max(),r) for r in P if r in CH) 
    print('%-34s %.2f W | battery max %.1f avg %.1f | skin side max %.1f | glass max %.1f | metal case max %.1f | hottest board spot %.1f (%s)'%(name,sum(P.values()),cell.max(),cell.mean(),np.nanmax(V[0]),np.nanmax(V[-1][R<21]),np.nanmax(V[(zm>1)&(zm<8)][:,(R>20)&(R<22)]),*hot),flush=True); return V
face=dict(display=.05,U201=.13,U103=.02)
game=dict(display=.09,U301=.12,U401=.05,U402=.02,U201=.06,U608=.04,U105=.02,U106=.01,U103=.03,L=.01)
mx=dict(display=.24,U301=.30,U401=.12,U402=.08,U201=.35,U608=.15,U607=.03,U105=.05,U106=.03,U103=.08,U101=.05,L=.03)
chg=dict(U101=.33,U801=.20,coil=.15,metal=.10,U201=.02); chw=dict(U101=.50,U801=.30,coil=.30,metal=.30,U201=.10,U103=.02)
import sys
V={}
for a in (('watch face on wrist, 25 C',face,25,1),('game on wrist, 25 C',game,25,1),('game on wrist, 35 C',game,35,1),('everything flat out, 35 C',mx,35,1),('charging on pad, 25 C',chg,25,0),('charging worst case, 30 C',chw,30,0)): V[a[0]]=run(*a)
np.savez_compressed('heat.npz',**{k.replace(' ','_').replace(',',''):v for k,v in V.items()},zb=zb)
