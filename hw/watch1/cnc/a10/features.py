"""Caseback additions. Coordinates in mm with +Y toward twelve."""
import math
import cadquery as cq
W=cq.Workplane
def round_inner(lid,r=.5):
    """PCBWay, 2026-12-23: every inner vertical corner of the caseback gets a cutter radius (sharp ones cannot be milled)."""
    from OCP.BRepClass3d import BRepClass3d_SolidClassifier
    from OCP.gp import gp_Pnt
    from OCP.TopAbs import TopAbs_IN
    def sharp(s):
        q=BRepClass3d_SolidClassifier(s.wrapped); o=[]
        def ins(x,y,z): q.Perform(gp_Pnt(x,y,z),1e-6); return q.State()==TopAbs_IN
        for e in s.Edges():
            if e.geomType()!='LINE': continue
            a,b=e.startPoint(),e.endPoint()
            if math.hypot(a.x-b.x,a.y-b.y)>1e-4 or abs(a.z-b.z)<.15: continue
            n=sum(ins(a.x+.02*math.cos(t*math.pi/8),a.y+.02*math.sin(t*math.pi/8),(a.z+b.z)/2) for t in range(16))
            if 10<=n<=13: o.append(e)
        return o
    s=lid.val() if isinstance(lid,W) else lid; s=s if s.ShapeType()=='Solid' else s.Solids()[0]; skip=set()
    while True:
        L=[e for e in sharp(s) if (round(e.startPoint().x,2),round(e.startPoint().y,2)) not in skip]
        if not L: break
        e=L[0]; k=(round(e.startPoint().x,2),round(e.startPoint().y,2))
        for q in (r,r*.8,r*1.6,r*2.4,r*.6):
            try:
                t=s.fillet(q,[e]); t=t if t.ShapeType()=='Solid' else t.Solids()[0]
                if t.isValid() and abs(t.Volume()-s.Volume())<6: s=t; print('corner',k,'R',q); break
            except Exception: pass
        else: skip.add(k); print('corner',k,'stays sharp')
    return W(obj=s)
def features(lid,d,box,bd=0.0):
    extra={}
    # Offset front-facing optical window mask and recessed decorative line (tracks caseback depth bd).
    mask=box(.70,1.60,-1.97-bd,3.9,5.25,.25).edges('|Z').fillet(.42)
    extra['optical_mask']=mask.cut(box(.70,1.60,-2.1-bd,3.05,4.45,1))
    # Soft 1.0 mm nominal thermally conductive silicone pad (compressed to 0.74 mm, >=3 W/mK) bridging
    # U702 (MAX30208 0.75 mm real height, z=-1.22-bd) cleanly to rear sapphire top (-1.97-bd) with zero air gap.
    extra['U702_thermal_pad']=box(.70-4.65,1.60,-1.965-bd,2.0,2.0,0.74)
    lid=lid.cut(d(16.48,-3-bd,.26).cut(d(16.24,-3.1-bd,1)))
    # Ø10.6 x 1.68 maximum envelope of 760308101208A, offset toward 6 o'clock (tracks bd -> 0.95 mm cell gap at bd=0.8).
    # No breaks in the wet face. Cable trenches end before the seal groove.
    lid=lid.cut(d(5.45,-2.08-bd,3+bd,0,-13.50))
    extra['RX_coil']=d(5.30,-2.08-bd,1.68,0,-13.50)
    for x in (-2.5,2.5):
        lid=lid.cut(box(x,-18.55,-1.20-bd,1.10,2.15,2+bd).edges('|Z').fillet(.50))
    # Microphones, redone 2026-12-29 (PCBWay refused the stepped side holes; the old inner bore also broke through the pocket floor
    # beside the vent, a leak, and the flex's arms had no way through the wall between the sensor pocket and the microphone pockets).
    # The microphone pads now lie level with the flex's disc (fz = its underside), so the arms stay flat. Stack from the pocket floor up:
    # vent .10, gasket .13, PI stiffener .15, flex .12, microphone .98. One straight, blind Ø1.20 bore per side, drilled from the rim.
    fz=-.47-bd; mf=fz-.38                      # -1.57; pocket floor -1.95 at bd=1.10
    for tag,y in [('north',10),('south',-10)]:
        x=9.2; t=1 if y>0 else -1
        lid=lid.cut(box(x+.30,y,mf,5.6,4.0,3+bd).edges('|Z').fillet(.50))
        lid=lid.cut(box(6.40,t*6.75,fz-.18,5.6,7.1,3+bd).edges('|Z').fillet(.50))   # room for the arm, 0.18 under the flex
        lid=lid.cut(W('YZ',origin=(x-.60,y,-1.70-bd)).circle(.60).extrude(16))       # axis -2.80: 0.25 roof, 0.5 floor
        lid=lid.cut(d(.42,-1.70-bd,1.70+bd+mf+.01,x,y))
        extra['vent_'+tag]=d(1.28,mf,.10,x,y)
        extra['gasket_'+tag]=d(1.18,mf+.10,.13,x,y).cut(d(.38,-3-bd,4,x,y))
        extra['mic_stiff_'+tag]=box(9.5,y,mf+.23,5.0,3.35,.15).cut(d(.50,-3-bd,4,x,y))
        extra['mic_flex_'+tag]=box(x,y,fz,4.55,3.35,.12).cut(d(.32,-3-bd,4,x,y))
        extra['mic_'+tag]=box(x+.71,y,fz+.12,3.5,2.65,.98)
    # Soberton SP-1308 (13.0 x 8.0 x 2.50 mm, 6 ohm, 90 dB SPL) at (-13.1, -2.0, +10 deg).
    # Raised spk_z0 = -2.12 - bd (-3.22 at bd=1.10 -> 0.70 mm PEEK floor center, >=0.60 mm outer corner).
    # Perimeter seal separates front acoustic duct cleanly from sealed rear expansion volume (no front-to-back short).
    s_cx, s_cy, s_ang = -13.1, -2.0, 10.0
    spk_z0 = -2.12 - bd   # -3.22 at bd=1.10
    spk_h = 2.50
    spk_top = spk_z0 + spk_h  # -0.72 at bd=1.10
    # Main SP-1308 pocket (8.25 x 13.25 mm tight bond fit; perimeter RTV/PSA seals speaker sides to PEEK wall)
    spk_cut = box(0, 0, spk_z0, 8.25, 13.25, 3.6).edges('|Z').fillet(.50).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    lid = lid.cut(spk_cut)
    # Expanded sealed rear back-volume chamber in 10 o'clock PEEK space (~420 mm3, open top-down under sound_cover)
    back_ch2 = box(-11.4, 8.3, spk_z0, 6.4, 5.2, 3.6).edges('|Z').fillet(.7).rotate((-11.4,8.3,0),(-11.4,8.3,1),-20)
    back_link2 = box(-12.2, 5.1, spk_z0, 4.0, 3.8, 3.6)
    lid = lid.cut(back_ch2).cut(back_link2)
    extra['SP1308_speaker'] = box(0, 0, spk_z0, 8.0, 13.0, spk_h).edges('|Z').fillet(.35).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    # Ported C-shaped Poron front gasket (0.25 mm compressed, z=-0.72..-0.47): seals front sound face to sound_cover
    # with an open side exit port (-X face, y=-4.0..0.0) straight into the front acoustic duct -> 3x Ø0.85 side vents!
    gask_outer = box(0, 0, spk_top, 7.8, 12.6, 0.25).edges('|Z').fillet(.35).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    gask_inner = box(0, 0, spk_top-0.1, 5.4, 10.2, 0.5).edges('|Z').fillet(.25).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    gask_port = box(-16.8, -2.0, spk_top-0.1, 3.6, 4.4, 0.5)
    extra['SP1308_gasket'] = gask_outer.cut(gask_inner).cut(gask_port)
    # Three Ø0.85 mm side acoustic bores -> internal waterproof vent -> open front duct at z=-0.72..-0.47
    lid = lid.cut(box(-18.6, -2.0, -1.94-bd*0.5, 1.3, 6.6, 2.2).edges('|Z').fillet(.50))
    for y in [-4.0, -2.0, 0.0]:
        lid = lid.cut(W('YZ',origin=(-23,y,-1.54-bd*0.5)).circle(.425).extrude(5.0))
    lid = lid.cut(box(-18.6, -2.0, spk_top+0.01, 2.0, 7.8, 1.2).edges('|Z').fillet(.50))
    extra['speaker_vent'] = box(-18.6, -2.0, spk_top+0.01, 1.8, 7.6, .12).edges('|Z').fillet(.35)
    # Front acoustic duct strictly ABOVE spk_top (-0.72 -> starts at -0.71) feeding out through gasket port to speaker_vent
    lid = lid.cut(box(-17.4, -2.0, spk_top+0.01, 2.8, 4.4, 0.45))
    # Rigid acoustic cover at z = -0.47..-0.35 (0.45 mm clear below LiPo cell at z=+0.10!)
    cover_z = spk_top + 0.25  # -0.47
    cover_shape = box(-14.2, -0.5, cover_z, 11.4, 22.0, .12).edges('|Z').fillet(.5).intersect(d(19.4,-1,2)).cut(d(9.3,-1,2,.70,1.60)).cut(d(5.7,-1,2,0,-13.50))
    cover_seat = box(-14.2, -0.5, cover_z, 11.6, 22.2, .65).edges('|Z').fillet(.5).intersect(d(19.5,-1,2)).cut(d(9.2,-1,2,.70,1.60)).cut(d(5.6,-1,2,0,-13.50))
    lid = lid.cut(cover_seat)
    extra['sound_cover'] = cover_shape
    # A8 Antennas in PEEK caseback (below Ti mid-case z<=0, away from metal battery):
    # 1) Primary: custom curved-arc 2.45 GHz IFA FPC (r=16.6..19.8, +108..+156 deg = ~15.2 mm arc x 3.2 mm wide x 0.15 mm thick)
    #    recessed in PEEK rim at z = -0.85..-0.70 (pocket -0.85..-0.40)
    a0, a1 = math.radians(108), math.radians(156)
    r_in, r_out = 16.7, 19.7
    # True arcs, not polylines: PCBWay rejected back.step on 2026-12-21 for the 20 flat facets in this wall.
    def arc_band(ro,ri,b0,b1,h):
        p=lambda r,b:(r*math.cos(b),r*math.sin(b))
        m=(b0+b1)/2
        return (W('XY',origin=(0,0,-0.85)).moveTo(*p(ro,b0)).threePointArc(p(ro,m),p(ro,b1)).lineTo(*p(ri,b1))
                .threePointArc(p(ri,m),p(ri,b0)).close().extrude(h))
    lid = lid.cut(arc_band(r_out+0.25, r_in-0.25, a0-0.02, a1+0.02, 1.0))
    extra['antenna_arc'] = arc_band(r_out, r_in, a0, a1, 0.15)
    # 2) Drop-in backup: Taoglas FXP75 ("Atom", 5.9 x 4.1 x 0.24 mm) at (+16.0, -7.4), ang=-25 deg (clears Ø6.7 LRA pocket & south mic)
    fx_cx, fx_cy, fx_ang = 16.0, -7.4, -25.0
    lid = lid.cut(box(0, 0, -0.85, 4.5, 6.3, 1.0).edges('|Z').fillet(.50).rotate((0,0,0),(0,0,1),fx_ang).translate((fx_cx, fx_cy, 0)))
    extra['antenna_fxp75'] = box(0, 0, -0.85, 4.1, 5.9, 0.24).rotate((0,0,0),(0,0,1),fx_ang).translate((fx_cx, fx_cy, 0))
    return lid,extra
