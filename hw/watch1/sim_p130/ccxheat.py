# same watch, CalculiX heat transfer on a hexahedral mesh, 1 mm grid
import numpy as np,subprocess,os,sys
s=open('heat.py').read(); a=s.index("import sys\nV={}"); s=s[:a].replace("dx=.5; n=92","dx=1.; n=46"); exec(s[:s.index("def run(")])
def go(name,P,amb,wrist,pad=4.):
    ne=int(act.sum()); eid=np.zeros(act.shape,int); eid[act]=np.arange(1,ne+1); nn=lambda k,j,i:k*(n+1)**2+j*(n+1)+i+1; mats={}
    K,J,I=np.where(act); 
    for k,j,i in zip(K,J,I): mats.setdefault((round(kx[k,j,i],4),round(kz[k,j,i],4)),[]).append((k,j,i))
    used=set(); f=name.replace(' ','_'); o=open(f+'.inp','w'); body=[]
    for m,(kk,cells) in enumerate(mats.items()):
        body.append('*ELEMENT,TYPE=DC3D8,ELSET=M%d\n'%m)
        for k,j,i in cells:
            q=[nn(k,j,i),nn(k,j,i+1),nn(k,j+1,i+1),nn(k,j+1,i),nn(k+1,j,i),nn(k+1,j,i+1),nn(k+1,j+1,i+1),nn(k+1,j+1,i)]; used.update(q); body.append('%d,%s\n'%(eid[k,j,i],','.join(map(str,q))))
        body.append('*MATERIAL,NAME=X%d\n*CONDUCTIVITY,TYPE=ORTHO\n%g,%g,%g\n*SOLID SECTION,ELSET=M%d,MATERIAL=X%d\n'%(m,kk[0]*1e-3,kk[0]*1e-3,kk[1]*1e-3,m,m))
    o.write('*NODE,NSET=NALL\n'); xs=(np.arange(n+1)-n/2)*dx
    for q in sorted(used): k,r=divmod(q-1,(n+1)**2); j,i=divmod(r,n+1); o.write('%d,%g,%g,%g\n'%(q,xs[i],xs[j],zb[k]))
    o.write(''.join(body)+'*INITIAL CONDITIONS,TYPE=TEMPERATURE\nNALL,%g\n*STEP\n*HEAT TRANSFER,STEADY STATE\n*FILM\n'%amb); h=1e-5
    for k,j,i in zip(K,J,I):
        e=eid[k,j,i]
        if k==0: hb,Tb=(6e-5,33.5) if wrist else (pad*1e-6,amb); o.write('%d,F1,%g,%g\n'%(e,Tb,hb))
        if k==nz-1: o.write('%d,F2,%g,%g\n'%(e,amb,h))
        if zm[k]>-1:
            for (dj,di),F in (((-1,0),'F3'),((0,1),'F4'),((1,0),'F5'),((0,-1),'F6')):
                a,b=j+dj,i+di
                if not(0<=a<n and 0<=b<n) or not act[k,a,b]: o.write('%d,%s,%g,%g\n'%(e,F,amb,h*np.pi/4))
    o.write('*DFLUX\n'); kb=[k for k,z in enumerate(zm) if 5.25<z<6.05][0]
    for r,w in P.items():
        m=np.zeros(act.shape,bool)
        if r=='display': m[[k for k,z in enumerate(zm) if 7.85<z<8.67][0]]=R<18
        elif r=='coil': m[[k for k,z in enumerate(zm) if -3.18<z<-1.5]]=np.hypot(X,Y+13.5)<5.3
        elif r=='metal': m[[k for k,z in enumerate(zm) if .1<z<.9]]=np.hypot(X,Y+10)<7
        else: x,y=CH[r]; q=max(SZ.get(r,1.),.8); m[kb]=(abs(X-x)<=q)&(abs(Y-y)<=q)
        k,j,i=np.where(m); vol=dz[k].sum()*dx*dx
        for a,b,c_ in zip(k,j,i): o.write('%d,BF,%.8g\n'%(eid[a,b,c_],w/vol))
    o.write('*NODE FILE\nNT\n*END STEP\n'); o.close(); subprocess.run(['ccx',f],capture_output=True,timeout=100,env=dict(os.environ,OMP_NUM_THREADS='3'))
    T={}; on=False
    for l in open(f+'.frd'):
        if l[:3]==' -4': on='NDTEMP' in l
        elif l[:3]==' -3': on=False
        elif on and l[:3]==' -1': T[int(l[3:13])]=float(l[13:25])
    def rng(c): return max(v for q,v in T.items() if c(zb[(q-1)//(n+1)**2],np.hypot(xs[(q-1)%(n+1)**2//(n+1)],xs[(q-1)%(n+1)**2%(n+1)])))
    print('CalculiX %-30s battery %.1f  back %.1f  board %.1f'%(name,rng(lambda z,r:.1<=z<=4.9 and r<17),rng(lambda z,r:z<-3.9),rng(lambda z,r:5.25<=z<=6.05 and r<19)),flush=True)
game=dict(display=.09,U301=.12,U401=.05,U402=.02,U201=.06,U608=.04,U105=.02,U106=.01,U103=.03,L=.01)
c250=dict(U101=.33,U801=.15,coil=.15,metal=.10,U201=.02); c150=dict(U101=.20,U801=.09,coil=.07,metal=.08,U201=.02)
{'a':lambda:go('game wrist 25C',game,25,1),'b':lambda:(go('charge 250 mA',c250,25,0),),'c':lambda:go('charge 150 mA',c150,25,0)}[sys.argv[1]]()
