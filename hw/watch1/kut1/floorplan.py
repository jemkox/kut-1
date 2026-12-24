"""Repack the real footprint courtyards around the A10 mechanical datums."""
from generate import *

boardfile=out/'watch1.kicad_pcb'
board=k.LoadBoard(str(boardfile))
donor_angles={'C102':90,'C103':90,'C104':90,'C105':90,'C108':90,'C109':90,'C113':90,'C114':90,'C117':90,'C118':90,'C202':90,'C203':90,'C206':90,'C207':90,'C208':90,'C211':90,'C302':90,'C304':90,'C306':90,'C308':90,'C311':90,'C312':90,'C313':90,'C314':90,'C315':90,'C317':90,'C319':90,'C320':90,'C403':90,'C404':90,'C405':90,'C502':90,'C504':90,'C601':90,'C602':90,'C604':90,'C605':90,'C606':90,'C609':90,'D101':90,'J103':90,'J601':90,'J602':90,'L101':90,'L103':90,'L201':90,'R101':90,'R103':90,'R204':90,'R205':90,'R306':90,'R401':90,'R402':90,'R403':90,'R501':90,'R502':90,'R503':90,'R604':90,'R607':90,'R608':90,'R611':90,'R612':90,'R614':90,'U106':180,'U401':90,'U402':90,'U501':90,'U602':90,'Y201':90}
fps={f.GetReference():f for f in board.GetFootprints()}
target={r['ref']:(float(r['x']),float(r['y'])) for r in csv.DictReader(open(here/'layout.csv'))}
target.update(U801=(-9.65,9.05),J801=(-8.35,14.55),J802=(-12.2,12.2),J601=(-10.8,14.2),U603=(16.6,0.0),U606=(10.5,-12.0),AE201=(10.0,13.5),J603=(0.0,-15.85))
fixed=['U201','U301','U401','U402','J501','J603','U606','U801','U603']
anchors={**place.ANCHOR,'D101':('U101','A2'),'C211':('L201','2'),'Y201':('U201','21'),'R615':('U608','4'),'R616':('U608','2'),'C604':('U603','4'),'C601':('U601','21'),'C602':('U602','8'),'C603':('U602','5'),'C501':('J501','10'),'C116':('U103','10'),'C117':('U101','C2'),'C118':('J101','1')}
for i,pad in enumerate(['B4','B3','C4','E3','E4','C1','E2','E1','C2','C3','C2','D2','D3','B3','B3'],1):
    anchors['C8%02d'%i]=('U801',pad)
for i,pad in enumerate(['G1','F2','F2','D4'],1):anchors['R8%02d'%i]=('U801',pad)
def point(p):
    return k.ToMM(p.x)-100,k.ToMM(p.y)-100
def move(f,x,y,angle,side):
    x,y=float(x),float(y)
    place.put(f,x,y,angle,side)
    a,b,c,d=place.bbox(f)
    f.Move(k.VECTOR2I_MM(x-(a+c)/2,y-(b+d)/2))
def area(r):
    a,b,c,d=place.bbox(fps[r]);return (c-a)*(d-b)
def priority(r):
    if r in fixed:return 0,fixed.index(r)
    if r.startswith("C3") and r in anchors:return 1,10+int(r[1:])
    if r in ['J801','J101','J802','J601','Y201','C208','C209','U103','U101','U105','U106','U107','U104','U607','U608']:return 1,['J801','J101','J802','J601','Y201','C208','C209','U103','U101','U105','U106','U107','U104','U607','U608'].index(r)
    if r in ['C105','C109','C111','C104','C106','C110','C112','C604','C606','C607','C608','C501']:return 2,['C105','C109','C111','C104','C106','C110','C112','C604','C606','C607','C608','C501'].index(r)
    if r[1]=='8':return 2,20+['C803','C806','C804','C807','C809','C812','C801','C814','C815','C802','C805','C808','C810','C811','C813','R801','R802','R803','R804'].index(r)
    if r in ['U501','U601','U602','U102']:return 3,-area(r)
    if r in anchors and r[0]=='L':return 3,-area(r)
    if r[0]=='C' and r[1]=='8' and area(r)>3:return 4,-area(r)
    if r.startswith(('J','U','Y','X','AE')):return 5,-area(r)
    if r in anchors:return 6,-area(r)
    return 7,-area(r)
# Prioritize nearest feasible grid positions. Include exact seed even off-grid.
gx,gy=np.mgrid[-18.8:18.81:.2,-18.8:18.81:.2].reshape(2,-1)
# Keep the two outward flex exits clear beyond the connector courtyards.
used={'F':[(-5.80,10.4,5.8,12.98),(-5.45,17.41,5.45,20),(-3.8,-20,3.8,-18.45)],'B':[]}
seen=set()
for r in sorted(fps,key=lambda r:(*priority(r),r)):
    f=fps[r]
    side='B' if r.startswith(('AE','TP')) else 'F'
    angle=donor_angles.get(r,0)
    if r=='J603':angle=180
    if r in ('U103','U601'):angle=180
    if r=='U801':angle=180
    if r in anchors and anchors[r][0] in seen:
        parent,n=anchors[r]
        x,y=point(fps[parent].FindPadByNumber(n).GetPosition())
    else:x,y=target.get(r,(0,0))
    best=None
    for da in ([0] if r in fixed else [0,90]):
        move(f,0,0,angle+da,side)
        a,b,c,d=place.bbox(f)
        w,h=(c-a)/2,(d-b)/2
        xx,yy=np.r_[x,gx],np.r_[y,gy]
        mask=(np.abs(xx)+w)**2+(np.abs(yy)+h)**2<=18.84**2
        for l,t,right,u in used[side]:
            mask &= (xx+w+.051<=l)|(xx-w-.051>=right)|(yy+h+.051<=t)|(yy-h-.051>=u)
        if not mask.any():continue
        scores=np.where(mask,(xx-x)**2+(yy-y)**2,np.inf)
        i=scores.argmin()
        item=scores[i]+da*.0005,xx[i],yy[i],angle+da
        if best is None or item<best:best=item
    if best is None:
        # Try the exact gaps between previous courtyards when the 0.2 mm grid is too coarse.
        for da in (0,90):
            move(f,0,0,angle+da,side)
            a,b,c,d=place.bbox(f);w,h=(c-a)/2,(d-b)/2
            xx,yy=np.mgrid[-18.8:18.81:.05,-18.8:18.81:.05].reshape(2,-1)
            ok=(abs(xx)+w)**2+(abs(yy)+h)**2<=18.84**2
            xx,yy=xx[ok],yy[ok]
            for l,t,right,u in used[side]:
                good=(xx+w+.005<=l)|(xx-w-.005>=right)|(yy+h+.005<=t)|(yy-h-.005>=u)
                xx,yy=xx[good],yy[good]
            if len(xx):
                i=np.argmin((xx-x)**2+(yy-y)**2)
                best=0,xx[i],yy[i],angle+da
                break
    if best is None:raise ValueError(('no space',r,len(seen)))
    score,x,y,angle=best
    if r in fixed and score>.0001:raise ValueError((r,score,x,y))
    move(f,x,y,angle,side)
    used[side].append(place.bbox(f))
    if r=="U103":
        a,b,c,d=place.bbox(f)
        used[side].append((c-.4,d-1.2,c+.28,d+.18))
    if r=="U301":used["B"].append(place.bbox(f))
    if r=="U201":used["B"].append((5.6,-4.9,9.4,-1.1))
    if r=="U801":used["B"].append(place.bbox(f))
    seen.add(r)
    f.Reference().SetLayer(k.B_Fab if f.IsFlipped() else k.F_Fab)
# Assembly guides are kept off copper and off the solder mask.
for radius,layer in [(18.9,k.Dwgs_User),(17.5,k.Cmts_User)]:
    if any(it.GetLayer()==layer for it in board.GetDrawings()):continue
    edge=k.PCB_SHAPE(board);edge.SetShape(k.SHAPE_T_CIRCLE)
    edge.SetLayer(layer);edge.SetWidth(k.FromMM(.05))
    edge.SetCenter(k.VECTOR2I_MM(100,100));edge.SetEnd(k.VECTOR2I_MM(100+radius,100))
    board.Add(edge)
for layer,name,kind in [(k.In1_Cu,"In1.GND",k.LT_POWER),(k.In4_Cu,"In4.GND",k.LT_POWER),(k.In2_Cu,"In2.Sig",k.LT_SIGNAL),(k.In3_Cu,"In3.Sig",k.LT_SIGNAL)]:
    board.SetLayerName(layer,name)
    board.SetLayerType(layer,kind)
board.GetDesignSettings().SetBoardThickness(k.FromMM(.8))
import placefix
placefix.apply(board)   # L103, C107 back beside their chips
k.SaveBoard(str(boardfile),board)
stackup.PCB=str(boardfile)
stackup.MASK='Black'
stackup.main()
print('placed',len(seen))
