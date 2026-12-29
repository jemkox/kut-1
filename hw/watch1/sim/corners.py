import cadquery as cq,math,collections
s=cq.importers.importStep('/home/jemko/watch1/hw/watch1/cnc/a10/pcbway_resubmit/back.step').val()
c=collections.Counter(); sharp=[]
from OCP.BRepClass3d import BRepClass3d_SolidClassifier
from OCP.gp import gp_Pnt
from OCP.TopAbs import TopAbs_IN
def inside(x,y,z): q=BRepClass3d_SolidClassifier(s.wrapped,gp_Pnt(x,y,z),1e-6); return q.State()==TopAbs_IN
for e in s.Edges():
    if e.geomType()!='LINE': continue
    a,b=e.startPoint(),e.endPoint()
    if math.hypot(a.x-b.x,a.y-b.y)>1e-4 or abs(a.z-b.z)<.15: continue
    m=(a.z+b.z)/2; n=sum(inside(a.x+.02*math.cos(t*math.pi/8),a.y+.02*math.sin(t*math.pi/8),m) for t in range(16))
    if n>=10 and n<=13: sharp.append((round(a.x,1),round(a.y,1),round(abs(a.z-b.z),2)))
print('sharp inner vertical corners',len(sharp),sharp)
r=collections.Counter()
for f in s.Faces():
    if f.geomType()=='CYLINDER':
        g=f._geomAdaptor().Cylinder(); d=g.Axis().Direction()
        if abs(d.Z())>.99 and g.Radius()<1.0: r[round(g.Radius(),2)]+=1
print('small vertical radii',sorted(r.items()))
