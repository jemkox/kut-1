import subprocess,sys,numpy as np,re,os,math
tag=sys.argv[1]; size=float(sys.argv[2]); f=f'back_{tag}.step'; w=f'fe_{tag}'
open(w+'.geo','w').write(f'''SetFactory("OpenCASCADE");
v()=ShapeFromFile("{f}");
Mesh.MeshSizeMax={size}; Mesh.MeshSizeMin={size*.45}; Mesh.MeshSizeFromCurvature=10; Mesh.ElementOrder=1; Mesh.Algorithm3D=10; Mesh.Optimize=1; Mesh.SaveAll=1; Mesh.Format=1; Mesh.MshFileVersion=2.2; General.NumThreads=3;
''')
if not os.path.exists(w+'.msh'):
    r=subprocess.run(['gmsh','-3',w+'.geo','-o',w+'.msh'],capture_output=True,text=True,timeout=80); print(r.stdout[-200:] if r.returncode else '')
L=open(w+'.msh').read().split('\n'); i=L.index('$Nodes'); n=int(L[i+1]); N=np.array([[float(v) for v in l.split()[1:4]] for l in L[i+2:i+2+n]]); i=L.index('$Elements'); m=int(L[i+1]); tet=[];tri=[]
for l in L[i+2:i+2+m]:
    q=[int(v) for v in l.split()]
    if q[1]==4: tet.append(q[-4:])
    elif q[1]==2: tri.append(q[-3:])
tet=np.array(tet)-1
# quadratic tets: add mid-edge nodes
E=[(0,1),(1,2),(0,2),(0,3),(1,3),(2,3)]; e=np.sort(np.concatenate([tet[:,p] for p in E]),axis=1); u,inv=np.unique(e,axis=0,return_inverse=True); inv=inv.ravel(); P=np.vstack([N,(N[u[:,0]]+N[u[:,1]])/2]); k=len(tet); mid=np.stack([inv[j*k:(j+1)*k]+len(N) for j in range(6)],1); T=np.hstack([tet,mid])
FC=[(0,1,2),(0,1,3),(1,2,3),(0,2,3)]; allf=np.concatenate([np.sort(tet[:,c],axis=1) for c in FC]); _,ii,cn=np.unique(allf,axis=0,return_index=True,return_counts=True); bd=ii[cn==1]
el=bd%k; fn=bd//k; tr=tet[el][np.arange(len(el))[:,None],np.array(FC)[fn]]; a,b,c=N[tr[:,0]],N[tr[:,1]],N[tr[:,2]]; nn=np.cross(b-a,c-a); ar=np.linalg.norm(nn,axis=1)/2; nn/=2*ar[:,None]; ctr=(a+b+c)/3; out=np.sign(((ctr-N[tet[el]].mean(1))*nn).sum(1)); nn*=out[:,None]; R=np.hypot(ctr[:,0],ctr[:,1]); W=np.hypot(ctr[:,0]-.7,ctr[:,1]-1.6)
wet=(nn[:,2]<-.05)&((ctr[:,2]<-3.6)|((R>18.4)&(ctr[:,2]<-.9)))&(R<22.3)&(W>9)
seat=(nn[:,2]<-.9)&(W<9.1)&(W>7.5)&(ctr[:,2]>-3.3)&(ctr[:,2]<-1.9)
cellf=(nn[:,2]>.9)&(ctr[:,2]>-.7)&(ctr[:,2]<-.3)&(R<17.4); rim=np.where((P[:,2]>-1e-3)&(np.hypot(P[:,0],P[:,1])>19.95)&(np.hypot(P[:,0],P[:,1])<22.3))[0]; scr=np.where(np.min([np.hypot(P[:,0]-sx*13.3,P[:,1]-sy*20.5) for sx in(-1,1) for sy in(-1,1)],0)<1.6)[0]
Aw,As,Ac=ar[wet].sum(),ar[seat].sum(),ar[cellf].sum()
def wr(name,loads,fix):
    with open(name+'.inp','w') as o:
        o.write('*NODE,NSET=NALL\n'+''.join('%d,%.5f,%.5f,%.5f\n'%(i+1,*p) for i,p in enumerate(P))+'*ELEMENT,TYPE=C3D10,ELSET=EALL\n'+''.join(str(i+1)+','+','.join(str(v+1) for v in t)+'\n' for i,t in enumerate(T))+'*NSET,NSET=FIX\n'+''.join('%d,\n'%(i+1) for i in fix)+'*MATERIAL,NAME=PEEK\n*ELASTIC\n3600.,.38\n*SOLID SECTION,ELSET=EALL,MATERIAL=PEEK\n*STEP\n*STATIC\n*BOUNDARY\nFIX,1,3\n*DLOAD\n')
        for mk,p in loads:
            for j in np.where(mk)[0]: o.write('%d,P%d,%.6f\n'%(el[j]+1,fn[j]+1,p))
        o.write('*NODE FILE\nU\n*EL FILE\nS\n*END STEP\n')
    env=dict(os.environ,OMP_NUM_THREADS='3'); subprocess.run(['ccx',name],capture_output=True,timeout=100,env=env)
    U,S={}, {}; md=0
    for l in open(name+'.frd'):
        if l[:3]==' -4': md={'DISP':1,'STRESS':2}.get(l.split()[1],0)
        elif l[:3]==' -3': md=0
        elif l[:3]==' -1' and md:
            q=int(l[3:13]); v=[float(l[13+12*z:25+12*z]) for z in range(3 if md==1 else 6)]
            if md==1: U[q]=v
            else: S[q]=math.sqrt(.5*((v[0]-v[1])**2+(v[1]-v[2])**2+(v[2]-v[0])**2)+3*(v[3]**2+v[4]**2+v[5]**2))
    q=np.array([S.get(i+1,0) for i in range(len(P))]); d=np.array([np.linalg.norm(U.get(i+1,(0,0,0))) for i in range(len(P))]); r=np.hypot(P[:,0],P[:,1]); ok=r<18.3; srt=np.sort(q[ok]); j=np.where(ok)[0][q[ok].argmax()]
    mic=(P[:,0]>13)&(P[:,0]<18)&(abs(abs(P[:,1])-10)<.9)&(P[:,2]<-3.2); return 'move %.3f mm, stress 99.9%% %.0f MPa, peak %.0f at (%.1f,%.1f,%.1f), under mic channels %.0f MPa'%(d.max(),srt[int(.999*len(srt))],q[j],*P[j],q[mic].max())
print(tag,'nodes',len(P),'tets',k,'wet area %.0f seat %.0f cell ledge %.0f'%(Aw,As,Ac)); 
print(tag,'5 ATM (0.5 MPa):',wr(w+'_p',[(wet,.5),(seat,.5*math.pi*81/As)],rim),flush=True)
print(tag,'finger press 50 N on a 4 mm spot under a mic:',wr(w+'_f',[((np.hypot(ctr[:,0]-15.2,ctr[:,1]-10)<1.2)&(ctr[:,2]<-3.85),50/ar[(np.hypot(ctr[:,0]-15.2,ctr[:,1]-10)<1.2)&(ctr[:,2]<-3.85)].sum())],rim),flush=True)
if tag=='new': print(tag,'drop on tile, cell pushes 752 N on the back, held at the screws and rim:',wr(w+'_d',[(cellf,752/Ac)],scr),flush=True)
