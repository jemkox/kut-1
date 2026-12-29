import cadquery as cq,math
from OCP.BRepIntCurveSurface import BRepIntCurveSurface_Inter
from OCP.gp import gp_Lin,gp_Pnt,gp_Dir
A='/home/jemko/watch1/hw/watch1/cnc/a10/'; W=cq.Workplane
s=cq.importers.importStep(A+'back.step').val()
def floor(s,y0,tag):
    o=[]
    for i in range(0,47):
        x=9.6+i*.25; best=9
        for dy in (-.45,-.3,-.15,0,.15,.3,.45):
            it=BRepIntCurveSurface_Inter(); it.Init(s.wrapped,gp_Lin(gp_Pnt(x,y0+dy+.003,-10),gp_Dir(0,0,1)),1e-5); z=[]
            while it.More(): z.append(it.Pnt().Z()); it.Next()
            z=sorted(set(round(v,3) for v in z))
            if len(z)>1 and z[0]<-2.2: best=min(best,z[1]-z[0])
        o.append((round(x,2),round(best,2)))
    print(tag,[p for p in o if p[1]<9][::3])
for y in (10,-10): floor(s,y,'now y=%d'%y)
# fix: same Ø1.20 counter-drill raised 0.35 mm; refill the old one first, bounded by the outer shape
lid=(W('XZ').moveTo(0,0).lineTo(22.22,0).lineTo(22.22,-.95).bezier([(22.22,-1.75-1.1*.55),(20.2,-3.92),(18.6,-3.92)],includeCurrent=True).lineTo(0,-3.92).close().revolve())
f=W(obj=s)
for y in (10,-10):
    old=W('YZ',origin=(13.5,y,-3.15)).circle(.60).extrude(11).intersect(lid)
    f=f.union(old).cut(W('YZ',origin=(13.5,y,-2.80)).circle(.60).extrude(11)).cut(W('YZ',origin=(9.0,y,-3.15)).circle(.35).extrude(5.2))
f=f.val(); print('fixed part valid',f.isValid(),len(f.Solids()),round(s.Volume(),1),round(f.Volume(),1))
for y in (10,-10): floor(f,y,'fixed y=%d'%y)
asm=cq.importers.importStep(A+'KUT1_A10.step').solids().vals(); print('overlaps with other parts',[round(f.intersect(p).Volume(),4) for p in asm if abs(p.Volume()-s.Volume())>1e-3 and f.intersect(p).Volume()>1e-4])
