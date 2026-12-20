from pathlib import Path
import os
os.chdir(Path(__file__).resolve().parent)
src=Path('studio.py').read_text()
exec(src[:src.index('cube((0,0,-3.35')].replace('samples=16','samples=12'))
dark=mat('dark mark',(.013,.016,.021),.12,.46)
def mark(file,path):
    n=64
    mesh=b.data.meshes.new(file)
    mesh.from_pydata([path(i/n,j) for i in range(n+1) for j in (0,1)],[],[(2*i,2*i+2,2*i+3,2*i+1) for i in range(n)])
    layer=mesh.uv_layers.new()
    for loop in mesh.loops:
        layer.data[loop.index].uv=((loop.vertex_index//2)/n,loop.vertex_index%2)
    o=b.data.objects.new(file,mesh);b.context.scene.collection.objects.link(o)
    mesh.materials.append(dark.copy());nt=mesh.materials[0].node_tree
    tex=nt.nodes.new('ShaderNodeTexImage');tex.image=b.data.images.load(os.path.abspath(file+'.png'))
    nt.links.new(tex.outputs['Alpha'],nt.nodes['Principled BSDF'].inputs['Alpha'])
mark('crown_oq',lambda u,v:(25.487,(u-.5)*2.42,3.45+(v-.5)*2.42))
mark('flank_mark',lambda u,v:(22.415*cos((8*u-12)/22.4),22.415*sin((8*u-12)/22.4),3.45+(v-.5)*3))
mark('flank_right',lambda u,v:(22.415*cos((8*u+4)/22.4),22.415*sin((8*u+4)/22.4),3.45+(v-.5)*3))
exec(src[src.index('cube((0,0,-3.35'):].replace('86,-77,95','155,0,26').replace('0,0,4','19,0,3.8').replace('ortho_scale=76','ortho_scale=32').replace('KUT1_A10.png','KUT1_A10_flank.png').replace('b.ops.render.render(write_still=True)','s.render.resolution_y=490\nb.ops.render.render(write_still=True)'))
