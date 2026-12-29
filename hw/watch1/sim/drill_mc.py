# Monte Carlo of the main board drilling: each board gets a random offset, rotation and stretch per copper layer against the drill,
# every hole its own wander, every feature its own etch error. Counts boards with a hole touching foreign copper.
import numpy as np,csv,sys
R=list(csv.reader(open('pairs.csv'))); rng=np.random.default_rng(1)
hole=np.array([int(r[0]) for r in R]); lay=np.array([r[4] for r in R]); L=sorted(set(lay)); li=np.array([L.index(x) for x in lay])
gap=np.array([float(r[7]) for r in R]); x=np.array([float(r[8]) for r in R]); y=np.array([float(r[9]) for r in R]); cx,cy=(x.min()+x.max())/2,(y.min()+y.max())/2; x=x-cx; y=y-cy
tight=gap<.1995; print('pairs',len(gap),'tight',tight.sum())
def run(sr,sd,se,over,N=20000,thr=(0,.05,.075)):
    # sr layer registration sigma per axis; sd hole wander sigma per axis; se copper edge sigma; over = extra drill radius
    # direction of the nearest copper: random but fixed per pair (rigid shift then helps one side and hurts the other)
    th=np.random.default_rng(7).uniform(0,2*np.pi,len(gap)); ux,uy=np.cos(th),np.sin(th); nh=hole.max()+1
    c={t:[0,0] for t in thr}; worst=np.empty(N); fr=np.zeros(len(gap))
    for k in range(N):
        d=rng.normal(0,sr,(len(L),2)); rot=rng.normal(0,sr/20/1.5,len(L)); st=rng.normal(0,sr/20/1.5,len(L)); w=rng.normal(0,sd,(nh,2))
        dx=d[li,0]-y*rot[li]+x*st[li]-w[hole,0]; dy=d[li,1]+x*rot[li]+y*st[li]-w[hole,1]
        g=gap-over+dx*ux+dy*uy-rng.normal(0,se,len(gap)); worst[k]=g.min(); fr+=g<=.05
        for t in thr:
            b=g<=t; c[t][0]+=b.any(); c[t][1]+=(b&tight).any()
    return {t:(100*v[0]/N,100*v[1]/N) for t,v in c.items()},np.percentile(worst,[1,50]),fr/N
for name,a in (('good factory',(.015,.010,.006,0)),('typical',(.020,.013,.008,0)),('poor (3 sigma = 0.075 layer, 0.05 hole)',(.025,.017,.010,0)),('poor + drill 0.05 larger',(.025,.017,.010,.025)),('out of spec',(.035,.025,.012,.025))):
    r,w,f=run(*a); print(f'{name:42s}',' '.join(f'gap<={t}: {v[0]:.3f}% (tight spots alone {v[1]:.3f}%)' for t,v in r.items()),'worst gap, 1%% / median board: %.3f / %.3f'%tuple(w)); 
i=np.argsort(-f)[:8]
for j in i: print(R[j][2],R[j][4],R[j][5],R[j][6],gap[j],'%.2e'%f[j])
