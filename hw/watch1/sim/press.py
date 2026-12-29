# caseback as a plate of varying thickness (12-dof Kirchhoff elements), water pressure outside, held at the rim
import numpy as np; from scipy.sparse import coo_matrix; from scipy.sparse.linalg import spsolve
d=np.load('tmap.npz'); t=d['t']; c=d['c']; n=len(c); a=.4; X,Y=np.meshgrid(c,c); R=np.hypot(X,Y); W=np.hypot(X-.7,Y-1.6)
E=np.full(t.shape,3600.); nu=np.full(t.shape,.38); on=R<20.4; sap=W<9.0; t=np.where(sap,.75,t); E[sap]=345000; nu[sap]=.27
print('thinnest PEEK spots (x,y,t):',[(round(X[i],1),round(Y[i],1),round(t[i],2)) for i in sorted(zip(*np.where(on&~sap&(t<.6))),key=lambda i:t[i])][:8]); 
t=np.where(on,np.maximum(t,.55),0)
xs=[(-1,-1),(1,-1),(1,1),(-1,1)]
def mono(x,y): return np.array([1,x,y,x*x,x*y,y*y,x**3,x*x*y,x*y*y,y**3,x**3*y,x*y**3])
def mx(x,y): return np.array([0,1,0,2*x,y,0,3*x*x,2*x*y,y*y,0,3*x*x*y,y**3])
def my(x,y): return np.array([0,0,1,0,x,2*y,0,x*x,2*x*y,3*y*y,x**3,3*x*y*y])
C=np.array([f(p*a,q*a) for p,q in xs for f in (mono,mx,my)]); Ci=np.linalg.inv(C)
def B(x,y): return np.array([[0,0,0,2,0,0,6*x,2*y,0,0,6*x*y,0],[0,0,0,0,0,2,0,0,2*x,6*y,0,6*x*y],[0,0,0,0,2,0,0,4*x,4*y,0,6*x*x,6*y*y]])@Ci
def Dm(v): return np.array([[1,v,0],[v,1,0],[0,0,(1-v)/2]])
gp=[(p*a/3**.5,q*a/3**.5) for p,q in xs]; K0={v:sum(B(*g).T@Dm(v)@B(*g) for g in gp)*a*a for v in (.38,.27)}; F0=sum(mono(*g)@Ci for g in gp)*a*a; Bc=B(0,0)
N=n+1; I,J,V=[],[],[]; F=np.zeros(3*N*N); el=[]
for j in range(n):
    for i in range(n):
        if not on[j,i]: continue
        nd=[j*N+i,j*N+i+1,(j+1)*N+i+1,(j+1)*N+i]; df=np.array([3*q+k for q in nd for k in range(3)]); k=K0[nu[j,i]]*E[j,i]*t[j,i]**3/12/(1-nu[j,i]**2)
        I+=list(np.repeat(df,12));J+=list(np.tile(df,12));V+=list(k.ravel()); F[df]+=F0; el.append((j,i,df))
K=coo_matrix((V,(I,J)),(3*N*N,)*2).tocsr(); xn=np.arange(N)*.8-n*.4; XN,YN=np.meshgrid(xn,xn); used=np.unique(np.concatenate([e[2] for e in el])); fix=set((3*np.where((np.hypot(XN,YN)>19.6).ravel())[0]).tolist())
fr=np.array([u for u in used if u not in fix]); u=np.zeros(3*N*N); u[fr]=spsolve(K[fr][:,fr].tocsc(),F[fr])
S=np.zeros(t.shape)
for j,i,df in el: 
    m=E[j,i]*t[j,i]/2/(1-nu[j,i]**2)*Dm(nu[j,i])@Bc@u[df]; S[j,i]=np.sqrt(m[0]**2-m[0]*m[1]+m[1]**2+3*m[2]**2)
w=u[0::3].reshape(N,N)
for nm,p in (('IP68, 1.5 m',.015),('3 ATM',.3),('5 ATM',.5)):
    q=np.unravel_index((S*~sap).argmax(),S.shape); print('%-12s deflection %.3f mm at centre %.3f | PEEK stress max %.0f MPa at (%.1f,%.1f) | rear sapphire %.0f MPa'%(nm,p*abs(w).max(),p*abs(w[n//2,n//2]),p*S[q],X[q],Y[q],p*(S*sap).max()))
    A,Es,v,tt=19.9,345000,.27,1.0; print('             front sapphire %.0f MPa, bends %.3f mm toward the display (0.10 mm glue layer, display 0.10 mm away)'%(3*(3+v)/8*p*A*A/tt**2,3*(1-v)*(5+v)*p*A**4/(16*Es*tt**3)))
# local floors, clamped: (name, a, b, t) rectangle; circle
p=.5
for nm,b_,a_,tt in (('speaker floor',8.25,13.25,.70),): print(nm,'local stress %.0f MPa at 5 ATM, sag %.3f mm'%(.49*p*b_*b_/tt**2,.026*p*b_**4/(3600*tt**3)))
for nm,r,tt in (('coil floor',5.45,.74),('motor floor',3.35,.70)): print(nm,'local stress %.0f MPa at 5 ATM, sag %.3f mm'%(.75*p*r*r/tt**2,3*(1-.38**2)*p*r**4/(16*3600*tt**3)))
# drop: 1 m, masses from densities
m_ti=11.0;m_back=6.0;m_cell=11.5;m_disp=6.5;m_board=6.;m_sap=5.7+.8;M=m_ti+m_back+m_cell+m_disp+m_board+m_sap+3; v=(2*9.81*1)**.5
for s,st in (('wood floor',.0010),('tile or concrete',.0003)):
    g=v*v/2/st/9.81*2; print('drop 1 m on %-17s mass %.0f g, peak about %5.0f g: cell pushes %4.0f N, back pulls each screw %3.0f N (M1.6 titanium holds about 900 N, PEEK under head about %.0f N)'%(s,M,g,m_cell*1e-3*9.81*g,(m_back+m_cell)*1e-3*9.81*g/4,np.pi*(1.38**2-.9**2)*95))
