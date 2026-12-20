"""Add separate marking layers to the exported CAD preview, in parent coordinates."""
from PIL import Image
from pathlib import Path
from io import BytesIO
import struct,json,os
from math import sin,cos,hypot
import numpy as np
os.chdir(Path(__file__).resolve().parent)
im=Image.open('back_mark.png')
y,x=np.nonzero(np.array(im.getchannel('A')))
x=(x+.5)*44.8/im.width-22.4;y=(y+.5)*44.8/im.height-22.4
clearance=np.hypot(x+.7,y+1.6).min()-9.1
margin=16.24-np.hypot(x,y).max()
print('Ink clearance to recess and rim, mm:',clearance,margin)
assert min(clearance,margin)>1
for suffix in ['','_exploded']:
    raw=Path('KUT1_A10'+suffix+'.glb').read_bytes()
    size=struct.unpack_from('<I',raw,12)[0]
    doc=json.loads(raw[20:20+size])
    data=bytearray(raw[28+size:])
    def push(group,d):
        items=doc.setdefault(group,[]);items.append(d);return len(items)-1
    def buf(blob):
        index=push('bufferViews',dict(buffer=0,byteOffset=len(data),byteLength=len(blob)))
        data.extend(blob);data.extend(bytes(-len(data)%4))
        return index
    def acc(arr):
        a=np.array(arr,dtype='<f4')
        return push('accessors',dict(bufferView=buf(a.tobytes()),componentType=5126,count=len(arr),type='VEC'+str(a.shape[1]),min=a.min(axis=0).tolist(),max=a.max(axis=0).tolist()))
    def layer(parent,name,fn,bright=False):
        src=Image.open(name+'.png').convert('RGBA')
        ink=Image.new('RGBA',src.size,'#ece8dc' if bright else '#191e24')
        ink.putalpha(src.getchannel('A'))
        out=BytesIO();ink.save(out,format='PNG')
        tex=push('textures',dict(source=push('images',dict(mimeType='image/png',bufferView=buf(out.getvalue())))))
        material=push('materials',dict(name=name,alphaMode='MASK',alphaCutoff=.45,doubleSided=True,pbrMetallicRoughness=dict(baseColorTexture=dict(index=tex),metallicFactor=0,roughnessFactor=.7)))
        n=80 if name.startswith('flank_') else 1
        uv=[((i+a)/n,b) for i in range(n) for a,b in [(0,1),(1,1),(1,0),(0,1),(1,0),(0,0)]]
        pos=acc([[v*.001 for v in fn(u,vv)] for u,vv in uv])
        mesh=push('meshes',dict(name=name,primitives=[dict(material=material,attributes=dict(POSITION=pos,TEXCOORD_0=acc(uv)))]))
        node=next(x for x in doc['nodes'] if x.get('name')==parent)
        node.setdefault('children',[]).append(push('nodes',dict(name=name,mesh=mesh)))
    layer('back','back_mark',lambda u,v:((.5-u)*44.8,(.5-v)*44.8,-2.84),True)
    layer('midcase','flank_mark',lambda u,v:(22.43*cos((8*u-12)/22.4),22.43*sin((8*u-12)/22.4),3.45+(.5-v)*3))
    layer('midcase','flank_right',lambda u,v:(22.43*cos((8*u+4)/22.4),22.43*sin((8*u+4)/22.4),3.45+(.5-v)*3))
    layer('badge','crown_oq',lambda u,v:(25.49,(u-.5)*2.42,3.45+(.5-v)*2.42))
    layer('flex','howling_wolf_cc0',lambda u,v:(5.23+(.5-u)*3.4,1.6+(.5-v)*3.4,-.482),True)
    doc['buffers'][0]['byteLength']=len(data)
    j=json.dumps(doc,separators=(',',':')).encode();j+=b' '*(-len(j)%4)
    output=struct.pack('<4s4I',b'glTF',2,28+len(j)+len(data),len(j),0x4e4f534a)+j+struct.pack('<II',len(data),0x004e4942)+data
    Path('KUT1_A10_marked'+suffix+'.glb').write_bytes(output)
