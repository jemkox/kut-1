# voxelise the A10 case parts for the FDTD: 0.5 x 0.5 x 0.35 mm. Classes: 0 air 1 PEEK 2 sapphire 3 titanium 4 copper/foil
import cadquery as cq,numpy as np,math
dx,dz=.5,.35; NX=NY=144; Z0,NZ=-50,119   # z = (k+Z0)*dz
xs=(np.arange(NX)-NX/2+.5)*dx; ys=(np.arange(NY)-NY/2+.5)*dx; zs=(np.arange(NZ)+Z0+.5)*dz
def vox(n):
    s=cq.importers.importStep(f'/home/jemko/watch1/hw/watch1/cnc/a10/{n}.step'); g=np.zeros((NX,NY,NZ),bool)
    P=[];T=[]
    for so in s.solids().vals():
        v,t=so.tessellate(.05,.2); o=len(P); P+= [(q.x,q.y,q.z) for q in v]; T+=[(a+o,b+o,c+o) for a,b,c in t]
    P=np.array(P)+[1.3e-4,2.1e-4,0]; cross=np.zeros((NX,NY,NZ+1),np.int32)
    for a,b,c in T:
        A,B,C=P[a],P[b],P[c]; D=(B[0]-A[0])*(C[1]-A[1])-(C[0]-A[0])*(B[1]-A[1])
        if abs(D)<1e-12: continue
        i0,i1=np.searchsorted(xs,[min(A[0],B[0],C[0]),max(A[0],B[0],C[0])]); j0,j1=np.searchsorted(ys,[min(A[1],B[1],C[1]),max(A[1],B[1],C[1])])
        if i0==i1 or j0==j1: continue
        X,Y=np.meshgrid(xs[i0:i1],ys[j0:j1],indexing='ij')
        u=((X-A[0])*(C[1]-A[1])-(C[0]-A[0])*(Y-A[1]))/D; w=((B[0]-A[0])*(Y-A[1])-(X-A[0])*(B[1]-A[1]))/D
        m=(u>=0)&(w>=0)&(u+w<1); z=A[2]+u*(B[2]-A[2])+w*(C[2]-A[2]); k=np.clip(np.searchsorted(zs,z),0,NZ)
        I,J=np.nonzero(m); np.add.at(cross,(I+i0,J+j0,k[I,J]),1)
    return (np.cumsum(cross,2)[:,:,:NZ]%2).astype(bool)
m=np.zeros((NX,NY,NZ),np.uint8)
for n,c in (('back',1),('window',2),('crystal',2),('midcase',3),('crown',3),('board',4),('cell',4),('screen',4),('RX_coil',0)):
    if c:
        g=vox(n); m[g]=c; print(n,'%.1f mm3'%(g.sum()*dx*dx*dz))
m.tofile('watch.vox'); p=np.where(m==1,1,0).astype(np.uint8); p.tofile('bare.vox')   # bare: caseback only
r=np.hypot(*np.meshgrid(xs,ys,indexing='ij')); k=int(.2/dz)-Z0; print('titanium inner radius just above the antenna:',r[(m[:,:,k]==3)].min())
