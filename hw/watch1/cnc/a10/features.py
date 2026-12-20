"""Caseback additions. Coordinates in mm with +Y toward twelve."""
import math
import cadquery as cq
W=cq.Workplane
def features(lid,d,box,bd=0.0):
    extra={}
    # Peripheral vertical flex, local chip axes parallel to the Y/Z plane.
    extra['crown_flex']=box(17.94,0,2.16,.14,2.2,2.58)
    extra['TMAG3001_space']=box(18.41,0,2.90,.80,1.65,1.10)
    extra['flex_support']=box(18.51,0,2.20,1.0,1.90,.55).intersect(d(18.9,2,1))
    # Offset front-facing optical window mask and recessed decorative line (tracks caseback depth bd).
    mask=box(.70,1.60,-1.97-bd,3.9,5.25,.25).edges('|Z').fillet(.42)
    extra['optical_mask']=mask.cut(box(.70,1.60,-2.1-bd,3.05,4.45,1))
    lid=lid.cut(d(16.48,-3-bd,.26).cut(d(16.24,-3.1-bd,1)))
    # Ø10.6 x 1.68 maximum envelope of 760308101208A, offset toward 6 o'clock (tracks bd -> 0.95 mm cell gap at bd=0.8).
    # No breaks in the wet face. Cable trenches end before the seal groove.
    lid=lid.cut(d(5.45,-2.08-bd,3+bd,0,-13.50))
    extra['RX_coil']=d(5.30,-2.08-bd,1.68,0,-13.50)
    for x in (-2.5,2.5):
        lid=lid.cut(box(x,-18.55,-1.20-bd,.65,2.15,2+bd).edges('|Z').fillet(.28))
    # Two side-drilled channels turn up through the floor under each bottom-port mic.
    for tag,y in [('north',10),('south',-10)]:
        x=9.2
        lid=lid.cut(box(x+.30,y,-1.8-bd,5.4,3.7,2+bd).edges('|Z').fillet(.45))
        lid=lid.cut(W('YZ',origin=(x-.25,y,-2.18-bd)).circle(.25).extrude(15))
        lid=lid.cut(d(.35,-2.36-bd,1,x,y))
        extra['vent_'+tag]=d(1.28,-1.8-bd,.10,x,y)
        extra['gasket_'+tag]=d(1.18,-1.7-bd,.13,x,y).cut(d(.38,-2-bd,1,x,y))
        extra['mic_flex_'+tag]=box(x,y,-1.57-bd,4.55,3.35,.12).cut(d(.32,-2-bd,1,x,y))
        extra['mic_'+tag]=box(x+.71,y,-1.45-bd,3.5,2.65,.98)
    # Soberton SP-1308 (13.0 x 8.0 x 2.50 mm, 6 ohm, 90 dB SPL) pocket + sealed back chamber + enlarged Ø0.85 mm side ports.
    # Speaker sits at (-12.5, -1.5), rotated +8 deg, z = -3.17..-0.67 (0.45 mm PEEK floor below at -3.62).
    # Front Poron gasket (0.5 mm compressed to 0.25 mm) at z = -0.67..-0.42 seals the top sound port to sound_cover (-0.42..-0.30).
    # Back-volume expansion chamber (~250 mm3) milled beside it in the 7-8 o'clock pocket, linked beneath/beside the speaker.
    s_cx, s_cy, s_ang = -12.2, -1.8, 10.0
    spk_z0 = -2.37 - bd   # -3.17 at bd=0.8
    spk_h = 2.50
    spk_top = spk_z0 + spk_h  # -0.67 at bd=0.8
    # Main SP-1308 cavity (8.4 x 13.4 mm) + shallow under-floor acoustic link to back chamber
    spk_cut = box(0, 0, spk_z0, 8.4, 13.4, 3.5).edges('|Z').fillet(.55).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    lid = lid.cut(spk_cut)
    # Sealed back-volume expansion chambers in free 7-8 o'clock and 10 o'clock PEEK space (~250 mm3 total with back channel)
    back_ch1 = box(-10.0, -11.0, spk_z0, 5.4, 4.0, 2.45).edges('|Z').fillet(.6).rotate((-10.0,-11.0,0),(-10.0,-11.0,1),25)
    back_ch2 = box(-11.8, 8.4, spk_z0, 4.8, 4.0, 2.45).edges('|Z').fillet(.6).rotate((-11.8,8.4,0),(-11.8,8.4,1),-20)
    back_link1 = box(-11.0, -8.5, spk_z0, 3.0, 3.2, 0.9)
    back_link2 = box(-12.0, 5.6, spk_z0, 3.0, 3.2, 0.9)
    lid = lid.cut(back_ch1).cut(back_ch2).cut(back_link1).cut(back_link2)
    extra['SP1308_speaker'] = box(0, 0, spk_z0, 8.0, 13.0, spk_h).edges('|Z').fillet(.35).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    # Front Poron gasket (0.5 mm compressed to 0.25 mm) framing top sound face -> vent plenum
    gask_outer = box(0, 0, spk_top, 7.8, 12.6, 0.25).edges('|Z').fillet(.35).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    gask_inner = box(0, 0, spk_top-0.1, 5.4, 10.2, 0.5).edges('|Z').fillet(.25).rotate((0,0,0),(0,0,1),s_ang).translate((s_cx, s_cy, 0))
    extra['SP1308_gasket'] = gask_outer.cut(gask_inner)
    # Three enlarged Ø0.85 mm side bores (r=0.425, +88% open area vs Ø0.62) open under internal vent patch, linked to speaker front.
    lid = lid.cut(box(-18.2, -1.8, -1.94-bd*0.5, 1.3, 6.6, 2.2).edges('|Z').fillet(.35))
    for y in [-3.8, -1.8, 0.2]:
        lid = lid.cut(W('YZ',origin=(-23,y,-1.54-bd*0.5)).circle(.425).extrude(5.4))
    lid = lid.cut(box(-18.2, -1.8, -1.00, 2.2, 8.2, 1.5).edges('|Z').fillet(.40))
    extra['speaker_vent'] = box(-18.2, -1.8, -1.00, 2.0, 8.0, .12).edges('|Z').fillet(.35)
    # Front acoustic duct linking speaker top face (z=-0.67..-0.42) to speaker_vent (-1.00..-0.88)
    lid = lid.cut(box(-16.5, -1.8, -0.88, 2.2, 5.6, 0.6))
    # Rigid acoustic cover at z = -0.42..-0.30 (0.05 mm clear of cell bottom -0.25) seated in a matching step in back.step
    cover_shape = box(-13.8, -1.2, -0.42, 11.4, 22.8, .12).edges('|Z').fillet(.5).intersect(d(19.4,-1,2)).cut(d(9.3,-1,2,.70,1.60)).cut(d(5.7,-1,2,0,-13.50))
    cover_seat = box(-13.8, -1.2, -0.42, 11.6, 23.0, .60).edges('|Z').fillet(.5).intersect(d(19.5,-1,2)).cut(d(9.2,-1,2,.70,1.60)).cut(d(5.6,-1,2,0,-13.50))
    lid = lid.cut(cover_seat)
    extra['sound_cover'] = cover_shape
    # A8 Antennas in PEEK caseback (below Ti mid-case z<=0, away from metal battery):
    # 1) Primary: custom curved-arc 2.45 GHz IFA FPC (r=16.6..19.8, +108..+156 deg = ~15.2 mm arc x 3.2 mm wide x 0.15 mm thick)
    #    recessed in PEEK rim at z = -0.85..-0.70 (pocket -0.85..-0.40)
    a0, a1 = math.radians(108), math.radians(156)
    r_in, r_out = 16.7, 19.7
    pts_arc = ([(r_out*math.cos(a0+(a1-a0)*k/20), r_out*math.sin(a0+(a1-a0)*k/20)) for k in range(21)] +
               [(r_in*math.cos(a1-(a1-a0)*k/20), r_in*math.sin(a1-(a1-a0)*k/20)) for k in range(21)])
    arc_cut_pts = ([((r_out+0.25)*math.cos(a0-0.02+(a1-a0+0.04)*k/20), (r_out+0.25)*math.sin(a0-0.02+(a1-a0+0.04)*k/20)) for k in range(21)] +
                   [((r_in-0.25)*math.cos(a1+0.02-(a1-a0+0.04)*k/20), (r_in-0.25)*math.sin(a1+0.02-(a1-a0+0.04)*k/20)) for k in range(21)])
    lid = lid.cut(W('XY', origin=(0,0,-0.85)).polyline(arc_cut_pts).close().extrude(1.0))
    extra['antenna_arc'] = W('XY', origin=(0,0,-0.85)).polyline(pts_arc).close().extrude(0.15)
    # 2) Drop-in backup: Taoglas FXP75 ("Atom", 5.9 x 4.1 x 0.24 mm) at (+16.0, -7.4), ang=-25 deg (clears Ø6.7 LRA pocket & south mic)
    fx_cx, fx_cy, fx_ang = 16.0, -7.4, -25.0
    lid = lid.cut(box(0, 0, -0.85, 4.5, 6.3, 1.0).edges('|Z').fillet(.3).rotate((0,0,0),(0,0,1),fx_ang).translate((fx_cx, fx_cy, 0)))
    extra['antenna_fxp75'] = box(0, 0, -0.85, 4.1, 5.9, 0.24).rotate((0,0,0),(0,0,1),fx_ang).translate((fx_cx, fx_cy, 0))
    return lid,extra
