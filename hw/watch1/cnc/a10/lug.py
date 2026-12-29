"""One lug (12 o'clock, 3 o'clock side; the others are mirrors): the A10 outline and height, with a R1.0 radius
where its flanks meet the case wall, so that an end mill can cut the corner (PCBWay, 2026-12-26)."""
import cadquery as cq
from math import atan2, cos, hypot, sin, sqrt
W=cq.Workplane
S=[(14,6.25,6.35),(18,5.95,5.95),(21.5,5.05,5.1),(24.2,4.10,4.25),(26.65,3.45,3.45)]    # y, width, height
Y0,Y1,XI=S[0][0],S[-1][0],11.1                                                          # XI: inner flank (22 mm strap)
RW=22.39                                                                                # just inside the 22.40 case wall
def loft(extra=0):
    return W(obj=cq.Solid.makeLoft([W('XZ',origin=(XI+w/2,y,h/2)).rect(w+extra,h).val() for y,w,h in S]))
def lug(R=1.0,edge=.50,n=24):
    L=loft(); P=[]                                                                      # outer flank as points (x, y)
    for i in range(n+1):
        y=Y0+(Y1-Y0)*i/n
        P.append((L.intersect(W('XY',origin=(0,min(max(y,Y0+.001),Y1-.001),1)).box(60,.0004,.5)).val().BoundingBox().xmax,y))
    f=lambda y: next(a[0]+(b[0]-a[0])*(y-a[1])/(b[1]-a[1]) for a,b in zip(P,P[1:]) if a[1]<=y<=b[1]+1e-9)
    on=lambda t: (RW*cos(t),RW*sin(t))
    def mid(c,p,q):                                                                     # middle of the arc p-q round c
        ux,uy=p[0]+q[0]-2*c[0],p[1]+q[1]-2*c[1]; k=R/hypot(ux,uy); return c[0]+ux*k,c[1]+uy*k
    c=(XI-R,sqrt((RW+R)**2-(XI-R)**2)); a=atan2(c[1],c[0]); ti=(XI,c[1])                 # inner corner
    def off(y):                                                                         # point R outside the outer flank
        s=(f(y+.01)-f(y-.01))/.02; k=R/hypot(1,s); return f(y)+k,y-s*k
    lo,hi=Y0+.05,18.
    for _ in range(60):
        m=(lo+hi)/2
        if hypot(*off(m))<RW+R: lo=m
        else: hi=m
    o=off(lo); b=atan2(o[1],o[0]); to=(f(lo),lo); e=.05                                  # outer corner; e: run-on inside the wall
    plan=(W('XY',origin=(0,0,-1)).moveTo(*on(a+e)).threePointArc(on(a+e/2),on(a)).threePointArc(mid(c,on(a),ti),ti)
          .lineTo(XI,Y1).lineTo(*P[-1]).spline([p for p in P[-2::-1] if p[1]>lo+.15]+[to],includeCurrent=True)
          .threePointArc(mid(o,to,on(b)),on(b)).threePointArc(on(b-e/2),on(b-e))
          .lineTo(18.8*cos(b-e),18.8*sin(b-e)).lineTo(18.8*cos(a+e),18.8*sin(a+e)).close().extrude(9))
    s=loft(16).intersect(plan).edges().fillet(edge)
    assert s.val().isValid() and s.solids().size()==1
    return s
