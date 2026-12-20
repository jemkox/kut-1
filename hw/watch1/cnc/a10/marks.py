"""Production-scale surface marking proposals. Back view, top is twelve."""
from fontTools.ttLib import TTFont
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.pens.boundsPen import BoundsPen
from math import sin,cos,radians,pi
import os,ctypes as c,ast
from pathlib import Path
os.chdir(Path(__file__).resolve().parent)
font=TTFont('../../art/NotoSansOldTurkic-Regular.ttf')
gs=font.getGlyphSet()
words=ast.literal_eval(next(n.value for n in ast.parse(Path('../../gen/art.py').read_text()).body if isinstance(n,ast.Assign) and getattr(n.targets[0],'id','')=='W'))
def mark(name,width,height,design,px):
    svg=f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}mm" height="{height}mm" viewBox="{-width/2} {-height/2} {width} {height}"><g fill="black" stroke="black" stroke-linecap="round" stroke-linejoin="round">{design}</g></svg>'
    Path(name+'.svg').write_text(svg)
    py=round(px*height/width)
    data=svg.replace(f'{width}mm',str(px)).replace(f'{height}mm',str(py)).encode()
    r=c.CDLL('librsvg-2.so.2');a=c.CDLL('libcairo.so.2');P=c.c_void_p
    r.rsvg_handle_new_from_data.restype=a.cairo_image_surface_create.restype=a.cairo_create.restype=P
    h=P(r.rsvg_handle_new_from_data(data,c.c_size_t(len(data)),None))
    surface=P(a.cairo_image_surface_create(0,px,py))
    assert h and r.rsvg_handle_render_cairo(h,P(a.cairo_create(surface)))
    assert not a.cairo_surface_write_to_png(surface,(name+'.png').encode())
def glyph(letter,x,y,angle,size):
    g=gs[font.getBestCmap()[ord(letter)]]
    p=SVGPathPen(gs);g.draw(p);b=BoundsPen(gs);g.draw(b)
    l,t,r,u=b.bounds
    k=min(size/(u-t),size*.84/(r-l))
    return f'<path stroke="none" transform="translate({x} {y}) rotate({angle}) scale({k} {-k}) translate({-(l+r)/2} {-(t+u)/2})" d="{p.getCommands()}"/>'
def pos(deg,r):
    t=radians(deg)
    return r*sin(t),-r*cos(t)
def line(pts,w=.14):
    return '<polyline fill="none" stroke-width="%s" points="%s"/>'%(w,' '.join('%.5f,%.5f'%p for p in pts))
art=''
for name,angle,r,step,h in [('kut',0,13.65,11.8,2.75),('tengri',90,13.05,11,2.45),('umay',180,14.02,-10.6,2.28),('bori',270,13.65,10.7,2.45)]:
    word=words[name]
    for i,ch in enumerate(word):
        a=angle+((len(word)-1)/2-i)*step
        art+=glyph(ch,*pos(a,r),a-(180 if angle==180 else 0),h)
    print(name,word,[hex(ord(ch)) for ch in word])
for a in [45,135,225,315]:
    # Double borders with a stepped interlocking diamond braid.
    r=13.55 if a in [45,315] else 13.42
    for q in [-1.45,1.45]:
        art+=line([pos(a+i,r+q) for i in range(-20,21)],.145)
    for s in [-1,1]:
        art+=line([pos(a+i*3.78,r+s*((i%2)*2-1)*1.04) for i in range(-5,6)],.18)
    for i in [-4,-2,0,2,4]:
        art+=line([pos(a+i*3.78+e,r+v) for e,v in [(0,-.33),(1.35,0),(0,.33),(-1.35,0),(0,-.33)]],.135)
    for q in [-1,1]:
        x,y=pos(a+q*20,r)
        art+=f'<circle cx="{x}" cy="{y}" r=".21" stroke="none"/>'
# Winged Umay motif and central pendant, drawn specifically for KUT-1
art+='<g transform="translate(0 10.98) scale(.76) translate(0 -9.85)">'
for side in [-1,1]:
    for chain in [[(0,-.55),(.66,-.12),(1.42,-.39),(3.7,-.78),(3.18,-.12),(1.44,.12),(.68,.32),(0,1.45)],[(3.18,-.12),(2.52,.48),(1.3,.54),(.37,.98)],[(1.94,.58),(1.35,1.05),(.86,.98)],[(0,-.12),(.42,.14),(0,.91)],[(.66,-.12),(.68,.32)]]:
        art+=line([(side*x,9.85+y) for x,y in chain],.14)
art+=line([(-.25,9.47),(-.4,9),(-.03,8.63),(.34,8.7),(.68,9),(.27,9),(.16,9.36)],.14)
art+='</g>'
mark('back_mark',44.8,44.8,art,2800)
mark('flank_mark',8,3,''.join(glyph(ch,(1-i)*2.24,0,0,1.94) for i,ch in enumerate(words['kut'])),960)
mark('flank_right',8,3,''.join(glyph(ch,(1-i)*2.24,0,0,1.94) for i,ch in enumerate(words['umay'])),960)
# Crown cap carries the single OQ rune (𐰸, initial of kut) — crisp & legible at 2.42 mm (replaces earlier ibex).
mark('crown_oq',2.42,2.42,glyph(words['kut'][0],0,0,0,1.94),800)
