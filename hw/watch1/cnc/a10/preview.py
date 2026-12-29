"""Export the checked STEP solids for glTF viewers, in metres."""
import cadquery as cq,struct,json
from pathlib import Path
import os
import sys
drop=.5
os.chdir(Path(__file__).resolve().parent)
names=json.load(open('parts.json'))      # order of the STEP, written by a10.py
s=cq.importers.importStep('KUT1_A10.step').solids().vals()
assembly=cq.Assembly(name='KUT1')
for name,solid in zip(names,s,strict=True):
    rgba={'flex':(.03,.035,.04),'badge':(.7,.71,.72),'crystal':(.65,.85,.95,.25),'window':(.65,.85,.95,.25),'board':(.03,.035,.04),'screen':(.02,.04,.08),'back':(.12,.13,.14),'cell':(.32,.5,.72),'axle':(.7,.71,.72),'crown':(.7,.71,.72),'RX_coil':(.77,.38,.16),'midcase':(.59,.62,.68)}.get(name,(.42,.32,.18))
    assembly.add(solid.scale(.001),name=name,color=cq.Color(*rgba))
assembly.export('KUT1_A10.glb',tolerance=.002,angularTolerance=.12)
data=Path('KUT1_A10.glb').read_bytes()
h,v,n,l,t=struct.unpack('<4s4I',data[:20])
assert h==b'glTF' and v==2 and n==len(data)
doc=json.loads(data[20:20+l])
for node in doc['nodes']:
    if node.get('name') in ('board','flex'):
        for prim in doc['meshes'][node['mesh']]['primitives']:
            material=doc['materials'][prim['material']]['pbrMetallicRoughness']
            material.update(metallicFactor=0,roughnessFactor=.84)
j=json.dumps(doc,separators=(',',':')).encode()
j+=b' '*(-len(j)%4)
tail=data[20+l:]
Path('KUT1_A10.glb').write_bytes(struct.pack('<4s4I',b'glTF',2,20+len(j)+len(tail),len(j),0x4e4f534a)+j+tail)
print('GLB meshes',len(doc['meshes']),n)
assert len(doc['nodes'])>=len(names)
