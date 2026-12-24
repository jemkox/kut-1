import cadquery as cq,numpy as np
from OCP.BRepIntCurveSurface import BRepIntCurveSurface_Inter
from OCP.gp import gp_Lin,gp_Pnt,gp_Dir
s=cq.importers.importStep('/home/jemko/watch1/hw/watch1/cnc/a10/back.step').val(); h=.8; c=np.arange(-25,26)*h; t=np.zeros((51,51))
for j,y in enumerate(c):
    for i,x in enumerate(c):
        if x*x+y*y>20.4**2: continue
        it=BRepIntCurveSurface_Inter(); it.Init(s.wrapped,gp_Lin(gp_Pnt(x+.011,y+.013,-10),gp_Dir(0,0,1)),1e-5); z=[]
        while it.More(): z.append(it.Pnt().Z()); it.Next()
        z=sorted(set(round(v,3) for v in z)); t[j,i]=z[1]-z[0] if len(z)>1 else 0
np.savez('tmap.npz',t=t,c=c); print('thickness map',t[t>0].min(),t.max())
