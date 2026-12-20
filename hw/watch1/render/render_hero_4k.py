"""Photorealistic 4K Cycles OptiX hero & turntable renderer for KUT-1 (frozen A10 + P127).

Target: RTX 4050 Laptop GPU (6 GB VRAM), Blender 4.3+ Cycles OptiX (GPU only, no CPU).
Produces:
  - 4K hero (3840x2160, 512 samples, adaptive 0.01, OIDN Albedo+Normal): watch lying flat
    on a matte dark stone desk with leather straps extended flat.
  - Optional --turntable N: N-frame 360-degree orbit at 1920x1080 (128 samples) plus a
    lightweight self-contained HTML drag-to-rotate viewer (turntable.html).
  - Optional --view back: exhibition caseback hero shot showing back_mark.png & Ø18 sapphire.

Usage:
  blender -b -P render_hero_4k.py -- --assets DIR --out FILE.png [--view hero|back]
  blender -b -P render_hero_4k.py -- --assets DIR --out OUTDIR --turntable 36
  blender -b -P render_hero_4k.py -- --assets DIR --out FILE.png --res 1920x1080 --samples 128

Does NOT modify any frozen CAD (a10.py / P127).
"""
import argparse
import base64
import json
import math
import os
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Euler, Matrix, Vector


def parse_args():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    p = argparse.ArgumentParser(description="KUT-1 4K Cycles OptiX renderer")
    p.add_argument("--assets", required=True, help="Directory with hires STLs, PNG marks, strap textures, dial.png, optional studio.hdr")
    p.add_argument("--out", required=True, help="Output PNG path (or directory for --turntable)")
    p.add_argument("--view", choices=("hero", "back", "side", "internals"), default="hero")
    p.add_argument("--turntable", type=int, default=0, help="Render N-frame 360 turntable (1920x1080, 128 spp) + HTML viewer")
    p.add_argument("--res", default="", help="Override resolution WxH (e.g. 1920x1080)")
    p.add_argument("--samples", type=int, default=0, help="Override sample count")
    return p.parse_args(argv)


args = parse_args()
AS = Path(args.assets).resolve()
OUT = Path(args.out).resolve()

bpy.ops.wm.read_factory_settings(use_empty=True)
sc = bpy.context.scene


# ---------------------------------------------------------------------------
# Helpers
# ---------------------------------------------------------------------------
def load_stl(path: Path, name: str, scale=0.001, smooth_angle_deg=32.0):
    bpy.ops.wm.stl_import(filepath=str(path), global_scale=scale)
    obj = bpy.context.selected_objects[0]
    obj.name = name
    for p in obj.data.polygons:
        p.use_smooth = True
    if smooth_angle_deg is not None and smooth_angle_deg > 0:
        es = obj.modifiers.new("edge_split", "EDGE_SPLIT")
        es.use_edge_angle = True
        es.split_angle = math.radians(smooth_angle_deg)
    return obj


def load_gltf(path: Path):
    before = set(bpy.data.objects)
    bpy.ops.import_scene.gltf(filepath=str(path))
    return [o for o in bpy.data.objects if o not in before]


def add_bevel_normal(nt, bsdf, radius=0.00006, samples=4, bump_node=None):
    """Connect Cycles Bevel shader node (0.06 mm edge highlights) into Principled Normal."""
    bev = nt.nodes.new("ShaderNodeBevel")
    bev.samples = samples
    bev.inputs["Radius"].default_value = radius
    if bump_node is not None:
        nt.links.new(bev.outputs["Normal"], bump_node.inputs["Normal"])
        nt.links.new(bump_node.outputs["Normal"], bsdf.inputs["Normal"])
    else:
        nt.links.new(bev.outputs["Normal"], bsdf.inputs["Normal"])
    return bev


def make_titanium_bronze(name="ti_bronze_gold"):
    """Bead-blasted warm anodized bronze-gold Titanium Gr5 with micro-grain + 0.06 mm Bevel."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    # Warm anodized bronze-gold matching KUT-1 render palette (linear RGB)
    b.inputs["Base Color"].default_value = (0.72, 0.51, 0.28, 1.0)
    b.inputs["Metallic"].default_value = 1.0
    if "Specular IOR Level" in b.inputs:
        b.inputs["Specular IOR Level"].default_value = 0.55

    tc = nt.nodes.new("ShaderNodeTexCoord")
    # Fine bead-blast grain (high-frequency Noise + subtle Voronoi mix)
    nz = nt.nodes.new("ShaderNodeTexNoise")
    nz.inputs["Scale"].default_value = 2800.0
    nz.inputs["Detail"].default_value = 8.0
    nz.inputs["Roughness"].default_value = 0.65

    vor = nt.nodes.new("ShaderNodeTexVoronoi")
    vor.inputs["Scale"].default_value = 3400.0
    vor.feature = "F1"

    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = "FLOAT"
    mix.inputs["Factor"].default_value = 0.35

    nt.links.new(tc.outputs["Object"], nz.inputs["Vector"])
    nt.links.new(tc.outputs["Object"], vor.inputs["Vector"])
    nt.links.new(nz.outputs["Fac"], mix.inputs["A"])
    nt.links.new(vor.outputs["Distance"], mix.inputs["B"])

    # Roughness variation: 0.28 - 0.38
    mr = nt.nodes.new("ShaderNodeMapRange")
    mr.inputs["From Min"].default_value = 0.2
    mr.inputs["From Max"].default_value = 0.8
    mr.inputs["To Min"].default_value = 0.28
    mr.inputs["To Max"].default_value = 0.38
    nt.links.new(mix.outputs["Result"], mr.inputs["Value"])
    nt.links.new(mr.outputs["Result"], b.inputs["Roughness"])

    # Subtle micro-bump (0.03 strength) + Cycles Bevel (0.06 mm, 4 samples)
    bp = nt.nodes.new("ShaderNodeBump")
    bp.inputs["Strength"].default_value = 0.03
    bp.inputs["Distance"].default_value = 0.00012
    nt.links.new(mix.outputs["Result"], bp.inputs["Height"])
    add_bevel_normal(nt, b, radius=0.00006, samples=4, bump_node=bp)
    return m


def make_peek(name="peek_natural"):
    """Natural/tan PEEK polymer with matte machined sheen, subtle SSS 0.03, and 0.06 mm Bevel."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (0.36, 0.26, 0.16, 1.0)
    b.inputs["Metallic"].default_value = 0.0
    if "Subsurface Weight" in b.inputs:
        b.inputs["Subsurface Weight"].default_value = 0.03
        b.inputs["Subsurface Scale"].default_value = 0.0004
    if "Specular IOR Level" in b.inputs:
        b.inputs["Specular IOR Level"].default_value = 0.42

    tc = nt.nodes.new("ShaderNodeTexCoord")
    nz = nt.nodes.new("ShaderNodeTexNoise")
    nz.inputs["Scale"].default_value = 1800.0
    nz.inputs["Detail"].default_value = 6.0
    nz.inputs["Roughness"].default_value = 0.55
    nt.links.new(tc.outputs["Object"], nz.inputs["Vector"])

    mr = nt.nodes.new("ShaderNodeMapRange")
    mr.inputs["From Min"].default_value = 0.25
    mr.inputs["From Max"].default_value = 0.75
    mr.inputs["To Min"].default_value = 0.40
    mr.inputs["To Max"].default_value = 0.48
    nt.links.new(nz.outputs["Fac"], mr.inputs["Value"])
    nt.links.new(mr.outputs["Result"], b.inputs["Roughness"])

    bp = nt.nodes.new("ShaderNodeBump")
    bp.inputs["Strength"].default_value = 0.025
    bp.inputs["Distance"].default_value = 0.0001
    nt.links.new(nz.outputs["Fac"], bp.inputs["Height"])
    add_bevel_normal(nt, b, radius=0.00006, samples=4, bump_node=bp)
    return m


def make_sapphire(name="sapphire_ar"):
    """Flat sapphire crystal: Transmission 1.0, IOR 1.77, Roughness 0.0, faint blue/violet AR tint."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Base Color"].default_value = (0.985, 0.99, 1.0, 1.0)
    bsdf.inputs["Roughness"].default_value = 0.0
    bsdf.inputs["IOR"].default_value = 1.77
    if "Transmission Weight" in bsdf.inputs:
        bsdf.inputs["Transmission Weight"].default_value = 1.0
    if "Specular Tint" in bsdf.inputs:
        bsdf.inputs["Specular Tint"].default_value = (0.64, 0.74, 1.0, 1.0)
    if "Coat Weight" in bsdf.inputs:
        bsdf.inputs["Coat Weight"].default_value = 0.08
        bsdf.inputs["Coat Roughness"].default_value = 0.0
        bsdf.inputs["Coat IOR"].default_value = 1.48
        if "Coat Tint" in bsdf.inputs:
            bsdf.inputs["Coat Tint"].default_value = (0.55, 0.66, 1.0, 1.0)

    # Keep shadow rays transparent so the AMOLED dial and rear window stay crisp & unmuddy
    transp = nt.nodes.new("ShaderNodeBsdfTransparent")
    lp = nt.nodes.new("ShaderNodeLightPath")
    mix = nt.nodes.new("ShaderNodeMixShader")
    nt.links.new(lp.outputs["Is Shadow Ray"], mix.inputs["Fac"])
    nt.links.new(bsdf.outputs["BSDF"], mix.inputs[1])
    nt.links.new(transp.outputs["BSDF"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    return m


def make_steel(name="steel_screw"):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (0.76, 0.77, 0.79, 1.0)
    b.inputs["Metallic"].default_value = 1.0
    b.inputs["Roughness"].default_value = 0.24
    add_bevel_normal(nt, b, radius=0.00004, samples=4)
    return m


def make_simple(name, color, rough=0.5, metal=0.0):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*color, 1.0)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    return m


def make_ink_mat(name, png_path: Path, color=(0.015, 0.018, 0.022), rough=0.45, metal=0.2):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    bsdf = nt.nodes.new("ShaderNodeBsdfPrincipled")
    bsdf.inputs["Base Color"].default_value = (*color, 1.0)
    bsdf.inputs["Roughness"].default_value = rough
    bsdf.inputs["Metallic"].default_value = metal
    tx = nt.nodes.new("ShaderNodeTexImage")
    tx.image = bpy.data.images.load(str(png_path))
    tx.image.colorspace_settings.name = "Non-Color"
    tx.extension = "CLIP"
    nt.links.new(tx.outputs["Alpha"], bsdf.inputs["Alpha"])
    nt.links.new(bsdf.outputs["BSDF"], out.inputs["Surface"])
    return m


def make_leather_mat(name, png_path: Path = None, base_color=(0.56, 0.34, 0.19), cut_alpha=False):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Metallic"].default_value = 0.0
    if "Specular IOR Level" in b.inputs:
        b.inputs["Specular IOR Level"].default_value = 0.36
    if "Subsurface Weight" in b.inputs:
        b.inputs["Subsurface Weight"].default_value = 0.05
        b.inputs["Subsurface Scale"].default_value = 0.0008
    if "Coat Weight" in b.inputs:
        b.inputs["Coat Weight"].default_value = 0.06
        b.inputs["Coat Roughness"].default_value = 0.42

    if png_path is not None and png_path.exists():
        tx = nt.nodes.new("ShaderNodeTexImage")
        tx.image = bpy.data.images.load(str(png_path))
        tx.image.colorspace_settings.name = "sRGB"
        tx.extension = "EXTEND"
        nt.links.new(tx.outputs["Color"], b.inputs["Base Color"])
        if cut_alpha:
            nt.links.new(tx.outputs["Alpha"], b.inputs["Alpha"])
    else:
        b.inputs["Base Color"].default_value = (*base_color, 1.0)

    # Realistic leather pore micro-normal & roughness variation
    tc = nt.nodes.new("ShaderNodeTexCoord")
    nz = nt.nodes.new("ShaderNodeTexNoise")
    nz.inputs["Scale"].default_value = 950.0
    nz.inputs["Detail"].default_value = 10.0
    nz.inputs["Roughness"].default_value = 0.68

    vor = nt.nodes.new("ShaderNodeTexVoronoi")
    vor.inputs["Scale"].default_value = 1450.0
    vor.feature = "DISTANCE_TO_EDGE"

    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = "FLOAT"
    mix.inputs["Factor"].default_value = 0.42

    nt.links.new(tc.outputs["Object"], nz.inputs["Vector"])
    nt.links.new(tc.outputs["Object"], vor.inputs["Vector"])
    nt.links.new(nz.outputs["Fac"], mix.inputs["A"])
    nt.links.new(vor.outputs["Distance"], mix.inputs["B"])

    mr = nt.nodes.new("ShaderNodeMapRange")
    mr.inputs["From Min"].default_value = 0.2
    mr.inputs["From Max"].default_value = 0.8
    mr.inputs["To Min"].default_value = 0.46
    mr.inputs["To Max"].default_value = 0.68
    nt.links.new(mix.outputs["Result"], mr.inputs["Value"])
    nt.links.new(mr.outputs["Result"], b.inputs["Roughness"])

    bp = nt.nodes.new("ShaderNodeBump")
    bp.inputs["Strength"].default_value = 0.22
    bp.inputs["Distance"].default_value = 0.00018
    nt.links.new(mix.outputs["Result"], bp.inputs["Height"])
    nt.links.new(bp.outputs["Normal"], b.inputs["Normal"])
    return m


def make_cell_foil(name="cell_silver_lipo"):
    """Realistic brushed/satin silver aluminum-laminate Li-Po pouch cell (never flat blue)."""
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    b = nt.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (0.76, 0.77, 0.79, 1.0)
    b.inputs["Metallic"].default_value = 0.92
    tc = nt.nodes.new("ShaderNodeTexCoord")
    nz = nt.nodes.new("ShaderNodeTexNoise")
    nz.inputs["Scale"].default_value = 2200.0
    nz.inputs["Detail"].default_value = 6.0
    nz.inputs["Roughness"].default_value = 0.6
    nt.links.new(tc.outputs["Object"], nz.inputs["Vector"])
    mr = nt.nodes.new("ShaderNodeMapRange")
    mr.inputs["To Min"].default_value = 0.24
    mr.inputs["To Max"].default_value = 0.36
    nt.links.new(nz.outputs["Fac"], mr.inputs["Value"])
    nt.links.new(mr.outputs["Result"], b.inputs["Roughness"])
    bp = nt.nodes.new("ShaderNodeBump")
    bp.inputs["Strength"].default_value = 0.03
    bp.inputs["Distance"].default_value = 0.0001
    nt.links.new(nz.outputs["Fac"], bp.inputs["Height"])
    add_bevel_normal(nt, b, radius=0.00005, samples=4, bump_node=bp)
    return m


# ---------------------------------------------------------------------------
# Load high-resolution A10 CAD solids (latest 2026-12-20, 0.005 mm tolerance)
# ---------------------------------------------------------------------------
M = {
    "ti": make_titanium_bronze("ti_bronze_gold"),
    "peek": make_peek("peek_natural"),
    "sapphire": make_sapphire("sapphire_ar"),
    "steel": make_steel("steel_m16"),
    "rubber": make_simple("rubber", (0.015, 0.015, 0.018), 0.78),
    "flex": make_simple("flex_pi", (0.06, 0.035, 0.015), 0.38, 0.08),
    "copper": make_simple("copper_qi", (0.78, 0.38, 0.14), 0.22, 0.96),
    "cell": make_cell_foil("cell_silver_lipo"),
    "dark": make_simple("dark_internal", (0.03, 0.032, 0.036), 0.45, 0.15),
    "screen": make_simple("screen_off", (0.005, 0.005, 0.006), 0.12),
}

case_roles = {
    "midcase": "ti", "crown": "ti", "axle": "ti", "badge": "ti",
    "back": "peek",
    "crystal": "sapphire", "window": "sapphire",
    "screen": "screen",
    "washer": "steel", "screw0": "steel", "screw1": "steel", "screw2": "steel", "screw3": "steel",
    "flex": "flex",
    "optical_mask": "rubber", "front_bond": "rubber", "rear_bond": "rubber", "badge_bond": "rubber",
    "RX_coil": "copper", "SP1308_speaker": "dark", "VG0625002U_proxy": "steel", "cell": "cell",
}

case_objs = {}
for name, role in case_roles.items():
    p = AS / f"{name}.stl"
    if p.exists():
        # Keep flat sapphire crystals razor-flat on top/bottom faces (no dome normal interpolation)
        ang = 18.0 if name in ("crystal", "window") else 32.0
        o = load_stl(p, name, scale=0.001, smooth_angle_deg=ang)
        o.data.materials.clear()
        o.data.materials.append(M[role])
        case_objs[name] = o

# Load P127 PCB + part bodies inside the case
pcb_root = bpy.data.objects.new("pcb_root", None)
sc.collection.objects.link(pcb_root)
pcb_root.location = (-0.1, 0.1, 0.00525)
for gname in ("pcb.glb", "bodies.glb"):
    gp = AS / gname
    if gp.exists():
        for o in load_gltf(gp):
            if o.parent is None:
                o.parent = pcb_root
            if o.type == "MESH":
                for m in o.data.materials:
                    if m and m.node_tree:
                        bs = m.node_tree.nodes.get("Principled BSDF")
                        if bs:
                            c0 = bs.inputs["Base Color"].default_value
                            if abs(c0[0] - 0.5) < 0.01 and abs(c0[1] - 0.5) < 0.01 and bs.inputs["Metallic"].default_value > 0.9:
                                bs.inputs["Base Color"].default_value = (0.015, 0.016, 0.019, 1.0)
                                bs.inputs["Metallic"].default_value = 0.0
                                bs.inputs["Roughness"].default_value = 0.48
                            elif abs(c0[0] - 0.645) < 0.01 and abs(c0[2] - 0.572) < 0.01:
                                bs.inputs["Base Color"].default_value = (0.83, 0.62, 0.25, 1.0)
                                bs.inputs["Roughness"].default_value = 0.28

# ---------------------------------------------------------------------------
# AMOLED dial face (real KUT-1 watch face recessed under Ø42.5 x 1.0 sapphire)
# ---------------------------------------------------------------------------
bpy.context.view_layer.update()
scr = case_objs["screen"]
sbb = [scr.matrix_world @ Vector(c) for c in scr.bound_box]
scx = sum(v.x for v in sbb) / 8.0
scy = sum(v.y for v in sbb) / 8.0
sztop = max(v.z for v in sbb)
srad = (max(v.x for v in sbb) - min(v.x for v in sbb)) / 2.0 * 0.94

me = bpy.data.meshes.new("dial_mesh")
bm = bmesh.new()
bmesh.ops.create_circle(bm, cap_ends=True, cap_tris=False, segments=192, radius=srad)
bmesh.ops.triangulate(bm, faces=bm.faces[:])
uvl = bm.loops.layers.uv.new("uv")
for f in bm.faces:
    for lp in f.loops:
        lp[uvl].uv = (lp.vert.co.x / srad * 0.5 + 0.5, lp.vert.co.y / srad * 0.5 + 0.5)
bm.to_mesh(me)
bm.free()
dial = bpy.data.objects.new("dial", me)
sc.collection.objects.link(dial)
dial.location = (scx, scy, sztop + 0.00003)

dm = bpy.data.materials.new("amoled_dial")
dm.use_nodes = True
dnt = dm.node_tree
db = dnt.nodes["Principled BSDF"]
dtx = dnt.nodes.new("ShaderNodeTexImage")
dtx.image = bpy.data.images.load(str(AS / "dial.png"))
dtx.image.colorspace_settings.name = "sRGB"
dnt.links.new(dtx.outputs["Color"], db.inputs["Base Color"])
dnt.links.new(dtx.outputs["Color"], db.inputs["Emission Color"])
db.inputs["Emission Strength"].default_value = 1.95
db.inputs["Roughness"].default_value = 0.14
dial.data.materials.append(dm)

# ---------------------------------------------------------------------------
# Exact production markings (crown_oq, flank_mark, flank_right, back_mark)
# ---------------------------------------------------------------------------
def add_curved_decal(name, png_name, fn, mat, n=64):
    p = AS / png_name
    if not p.exists():
        return None
    me = bpy.data.meshes.new(name)
    verts = [Vector(fn(i / n, j)) * 0.001 for i in range(n + 1) for j in (0, 1)]
    faces = [(2 * i, 2 * i + 2, 2 * i + 3, 2 * i + 1) for i in range(n)]
    me.from_pydata(verts, [], faces)
    uv = me.uv_layers.new(name="uv")
    for lp in me.loops:
        vi = lp.vertex_index
        uv.data[lp.index].uv = ((vi // 2) / n, vi % 2)
    o = bpy.data.objects.new(name, me)
    sc.collection.objects.link(o)
    o.data.materials.append(mat)
    return o


# Dark laser-mark on anodized titanium
m_ti_mark = make_ink_mat("crown_oq_mark", AS / "crown_oq.png", color=(0.025, 0.020, 0.016), rough=0.45, metal=0.15)
add_curved_decal("mark_crown_oq", "crown_oq.png",
                 lambda u, v: (25.487, (u - 0.5) * 2.42, 3.45 + (v - 0.5) * 2.42), m_ti_mark, n=4)

m_flank_l = make_ink_mat("flank_left_mark", AS / "flank_mark.png", color=(0.025, 0.020, 0.016), rough=0.45, metal=0.15)
add_curved_decal("mark_flank_left", "flank_mark.png",
                 lambda u, v: (22.418 * math.cos((8 * u - 12) / 22.4), 22.418 * math.sin((8 * u - 12) / 22.4), 3.45 + (v - 0.5) * 3.0),
                 m_flank_l, n=64)

m_flank_r = make_ink_mat("flank_right_mark", AS / "flank_right.png", color=(0.025, 0.020, 0.016), rough=0.45, metal=0.15)
add_curved_decal("mark_flank_right", "flank_right.png",
                 lambda u, v: (22.418 * math.cos((8 * u + 4) / 22.4), 22.418 * math.sin((8 * u + 4) / 22.4), 3.45 + (v - 0.5) * 3.0),
                 m_flank_r, n=64)

# Light laser-mark on natural/tan PEEK caseback (bottom face z = -3.62 mm)
m_back_mark = make_ink_mat("back_peek_mark", AS / "back_mark.png", color=(0.76, 0.72, 0.64), rough=0.52, metal=0.0)
add_curved_decal("mark_back", "back_mark.png",
                 lambda u, v: ((0.5 - u) * 44.8, (v - 0.5) * 44.8, -3.625), m_back_mark, n=4)

# ---------------------------------------------------------------------------
# Flat-extended leather strap (exact MA2 / MB1 / keeper_star textures, 22 -> 18 mm)
# ---------------------------------------------------------------------------
THK = 0.0024       # 2.4 mm veg-tan leather thickness
STRAP_Z = -0.0023  # flat bottom rests neatly under lug spring-bar line (z=1.72 mm lug pin -> strap rises cleanly to desk)
# Compute lowest point of caseback so flat desk touches back at z = -0.00362 m
DESK_Z = -0.00362
STRAP_MID_Z = DESK_Z + THK / 2.0
LUG_PIN_Y = 0.02387
LUG_PIN_Z = 0.00172

m_ma2 = make_leather_mat("strap_MA2", AS / "MA2.png", cut_alpha=True)
m_mb1 = make_leather_mat("strap_MB1", AS / "MB1.png", cut_alpha=True)
m_edge = make_leather_mat("strap_edge", base_color=(0.38, 0.20, 0.09))
m_keep_star = make_leather_mat("strap_keeper_star", AS / "keeper_star.png", cut_alpha=False)
m_keep_plain = make_leather_mat("strap_keeper_plain", base_color=(0.48, 0.27, 0.14))
m_buckle = M["ti"]


def make_flat_strap_piece(name, sign_y, length_m, w_lug, w_end, mat_top, tex_h_mm, y_start_mm=10.0, tip_taper=False):
    """Build a smooth flat leather strap extending along sign_y * Y from lug pin to desk."""
    n_len = 64
    n_w = 12
    bm = bmesh.new()
    uvl = bm.loops.layers.uv.new("uv")
    top_rows, bot_rows = [], []

    for i in range(n_len + 1):
        t = i / n_len
        dist = t * length_m
        # Smoothly drop from lug spring-bar height (first 24 mm) down to resting flat on the desk
        if dist < 0.024:
            u = dist / 0.024
            s = u * u * (3.0 - 2.0 * u)
            zc = LUG_PIN_Z * (1.0 - s) + STRAP_MID_Z * s
            dz_dy = (STRAP_MID_Z - LUG_PIN_Z) * (6.0 * u * (1.0 - u) / 0.024)
        else:
            zc = STRAP_MID_Z
            dz_dy = 0.0
        yc = sign_y * (LUG_PIN_Y + dist)
        ang = math.atan(dz_dy)
        nvec = Vector((0.0, -sign_y * math.sin(ang), math.cos(ang))).normalized()

        # Width taper: 22 mm at lug -> 18 mm at buckle/tip
        w = w_lug + (w_end - w_lug) * min(t / 0.85, 1.0)
        if tip_taper and t > 0.90:
            tu = (t - 0.90) / 0.10
            w *= math.sqrt(max(1.0 - tu * tu * 0.72, 0.08))

        uv_v = (y_start_mm + dist * 1000.0) / tex_h_mm
        rt, rb = [], []
        for j in range(n_w + 1):
            uf = j / n_w
            xc = (uf - 0.5) * w
            # Slight pillowing crown on top leather face for realistic tactile silhouette
            pillow = 0.00028 * math.sin(math.pi * uf)
            p_mid = Vector((xc, yc, zc))
            rt.append((bm.verts.new(p_mid + nvec * (THK / 2.0 + pillow)), uf, uv_v))
            rb.append((bm.verts.new(p_mid - nvec * (THK / 2.0)), uf, uv_v))
        top_rows.append(rt)
        bot_rows.append(rb)

    def quad(vs, uvs, mi):
        try:
            f = bm.faces.new(vs)
        except ValueError:
            return
        f.material_index = mi
        for lp, uv in zip(f.loops, uvs):
            lp[uvl].uv = uv

    for i in range(n_len):
        for j in range(n_w):
            a, b2, c2, d2 = top_rows[i][j], top_rows[i][j + 1], top_rows[i + 1][j + 1], top_rows[i + 1][j]
            quad([a[0], b2[0], c2[0], d2[0]], [(v[1], v[2]) for v in (a, b2, c2, d2)], 0)
            a, b2, c2, d2 = bot_rows[i][j], bot_rows[i][j + 1], bot_rows[i + 1][j + 1], bot_rows[i + 1][j]
            quad([a[0], d2[0], c2[0], b2[0]], [(v[1], v[2]) for v in (a, d2, c2, b2)], 0)
        for j, sgn in ((0, 1), (n_w, -1)):
            vs = [top_rows[i][j][0], top_rows[i + 1][j][0], bot_rows[i + 1][j][0], bot_rows[i][j][0]][::sgn]
            quad(vs, [(0, 0)] * 4, 1)
    for j in range(n_w):
        quad([top_rows[0][j][0], bot_rows[0][j][0], bot_rows[0][j + 1][0], top_rows[0][j + 1][0]], [(0, 0)] * 4, 1)
        quad([top_rows[-1][j][0], top_rows[-1][j + 1][0], bot_rows[-1][j + 1][0], bot_rows[-1][j][0]], [(0, 0)] * 4, 1)

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    sc.collection.objects.link(o)
    o.data.materials.append(mat_top)
    o.data.materials.append(m_edge)
    for pl in o.data.polygons:
        pl.use_smooth = True
    return o


# Short buckle piece toward +Y (12 o'clock), long tail piece toward -Y (6 o'clock)
make_flat_strap_piece("strap_short", +1.0, 0.072, 0.022, 0.019, m_ma2, tex_h_mm=103.0, y_start_mm=10.0)
make_flat_strap_piece("strap_long", -1.0, 0.106, 0.022, 0.018, m_mb1, tex_h_mm=134.0, y_start_mm=10.0, tip_taper=True)


def add_keeper(name, y_center, star=False):
    w_in, h_in, t, len_y = 0.0206, THK + 0.0007, 0.0014, 0.0064
    bm = bmesh.new()
    uvl = bm.loops.layers.uv.new("uv")

    def loop_verts(y, hw, hh):
        return [
            bm.verts.new(Vector((-hw, y, STRAP_MID_Z - hh))),
            bm.verts.new(Vector((+hw, y, STRAP_MID_Z - hh))),
            bm.verts.new(Vector((+hw, y, STRAP_MID_Z + hh))),
            bm.verts.new(Vector((-hw, y, STRAP_MID_Z + hh))),
        ]

    ro = [loop_verts(y_center + dy, w_in / 2 + t, h_in / 2 + t) for dy in (-len_y / 2, len_y / 2)]
    ri = [loop_verts(y_center + dy, w_in / 2, h_in / 2) for dy in (-len_y / 2, len_y / 2)]
    for i in range(4):
        j = (i + 1) % 4
        mi = 0 if (star and i == 2) else 1
        f = bm.faces.new([ro[0][i], ro[0][j], ro[1][j], ro[1][i]])
        f.material_index = mi
        if mi == 0:
            for lp, uv in zip(f.loops, [(1, 0), (0, 0), (0, 1), (1, 1)]):
                lp[uvl].uv = uv
        f2 = bm.faces.new([ri[0][j], ri[0][i], ri[1][i], ri[1][j]])
        f2.material_index = 1
        f3 = bm.faces.new([ro[0][j], ro[0][i], ri[0][i], ri[0][j]])
        f3.material_index = 1
        f4 = bm.faces.new([ro[1][i], ro[1][j], ri[1][j], ri[1][i]])
        f4.material_index = 1
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    o = bpy.data.objects.new(name, me)
    sc.collection.objects.link(o)
    o.data.materials.append(m_keep_star)
    o.data.materials.append(m_keep_plain)
    bv = o.modifiers.new("bv", "BEVEL")
    bv.width = 0.00025
    bv.segments = 2
    for pl in o.data.polygons:
        pl.use_smooth = True
    return o


# Two leather keepers on the short (+Y) side
add_keeper("keeper_1_star", LUG_PIN_Y + 0.044, star=True)
add_keeper("keeper_2", LUG_PIN_Y + 0.056, star=False)


# Wide anodized bronze-gold titanium buckle at the end of the short (+Y) strap
def add_bevel_box(name, cx, cy, cz, sx, sy, sz, mat):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(cx, cy, cz))
    o = bpy.context.active_object
    o.name = name
    o.scale = (sx, sy, sz)
    bpy.ops.object.transform_apply(scale=True)
    o.data.materials.append(mat)
    bv = o.modifiers.new("bv", "BEVEL")
    bv.width = 0.00035
    bv.segments = 3
    for pl in o.data.polygons:
        pl.use_smooth = True
    return o


by0 = LUG_PIN_Y + 0.0715
bw, bl, bt, bar = 0.0265, 0.0165, 0.0028, 0.0031
add_bevel_box("buckle_hinge", 0.0, by0, STRAP_MID_Z, bw - 0.002, bar, bt, m_buckle)
add_bevel_box("buckle_far", 0.0, by0 + bl, STRAP_MID_Z, bw, bar, bt, m_buckle)
add_bevel_box("buckle_side_l", -(bw - bar) / 2, by0 + bl / 2, STRAP_MID_Z, bar, bl, bt, m_buckle)
add_bevel_box("buckle_side_r", +(bw - bar) / 2, by0 + bl / 2, STRAP_MID_Z, bar, bl, bt, m_buckle)
add_bevel_box("buckle_tongue", 0.0, by0 + bl * 0.48, STRAP_MID_Z + 0.0014, 0.0022, bl * 0.92, 0.0014, m_buckle)

# ---------------------------------------------------------------------------
# Desk surface (realistic matte dark charcoal stone/slate) + Negative-fill planes
# ---------------------------------------------------------------------------
bm = bmesh.new()
bmesh.ops.create_grid(bm, x_segments=1, y_segments=1, size=1.8)
fme = bpy.data.meshes.new("desk_floor")
bm.to_mesh(fme)
bm.free()
floor = bpy.data.objects.new("desk_floor", fme)
sc.collection.objects.link(floor)
floor.location = (0.0, 0.0, DESK_Z - 0.00005)

fm = bpy.data.materials.new("matte_dark_stone")
fm.use_nodes = True
fnt = fm.node_tree
fb = fnt.nodes["Principled BSDF"]
if "Specular IOR Level" in fb.inputs:
    fb.inputs["Specular IOR Level"].default_value = 0.14
ftc = fnt.nodes.new("ShaderNodeTexCoord")
fnz1 = fnt.nodes.new("ShaderNodeTexNoise")
fnz1.inputs["Scale"].default_value = 26.0
fnz1.inputs["Detail"].default_value = 12.0
fnz1.inputs["Roughness"].default_value = 0.68
fnz2 = fnt.nodes.new("ShaderNodeTexNoise")
fnz2.inputs["Scale"].default_value = 220.0
fnz2.inputs["Detail"].default_value = 8.0
fnz2.inputs["Roughness"].default_value = 0.72
fmix = fnt.nodes.new("ShaderNodeMix")
fmix.data_type = "FLOAT"
fmix.inputs["Factor"].default_value = 0.35
fnt.links.new(ftc.outputs["Object"], fnz1.inputs["Vector"])
fnt.links.new(ftc.outputs["Object"], fnz2.inputs["Vector"])
fnt.links.new(fnz1.outputs["Fac"], fmix.inputs["A"])
fnt.links.new(fnz2.outputs["Fac"], fmix.inputs["B"])
cr = fnt.nodes.new("ShaderNodeValToRGB")
cr.color_ramp.elements[0].position = 0.22
cr.color_ramp.elements[0].color = (0.007, 0.008, 0.010, 1.0)
cr.color_ramp.elements[1].position = 0.82
cr.color_ramp.elements[1].color = (0.022, 0.023, 0.027, 1.0)
fnt.links.new(fmix.outputs["Result"], cr.inputs["Fac"])
fnt.links.new(cr.outputs["Color"], fb.inputs["Base Color"])
fmr = fnt.nodes.new("ShaderNodeMapRange")
fmr.inputs["To Min"].default_value = 0.68
fmr.inputs["To Max"].default_value = 0.88
fnt.links.new(fmix.outputs["Result"], fmr.inputs["Value"])
fnt.links.new(fmr.outputs["Result"], fb.inputs["Roughness"])
fbp = fnt.nodes.new("ShaderNodeBump")
fbp.inputs["Strength"].default_value = 0.14
fbp.inputs["Distance"].default_value = 0.0005
fnt.links.new(fmix.outputs["Result"], fbp.inputs["Height"])
fnt.links.new(fbp.outputs["Normal"], fb.inputs["Normal"])
floor.data.materials.append(fm)

if args.view == "back":
    floor.hide_render = True
elif args.view == "internals":
    # Hide opaque outer shell & straps to expose the P127 PCB, cell, Qi coil, speaker, LRA & flex
    hide_prefixes = ("strap_", "keeper_", "buckle_", "mark_")
    hide_exact = {
        "midcase", "back", "crystal", "window", "screen", "dial",
        "front_bond", "rear_bond", "badge_bond", "optical_mask",
        "screw0", "screw1", "screw2", "screw3", "washer", "badge",
    }
    for obj in bpy.data.objects:
        if obj.name in hide_exact or obj.name.startswith(hide_prefixes):
            obj.hide_render = True
            obj.hide_viewport = True


# Two off-camera matte black negative-fill planes for crisp metallic & sapphire contrast
def add_neg_fill(name, loc, target, sx=0.35, sy=0.25):
    bpy.ops.mesh.primitive_plane_add(size=1.0, location=loc)
    o = bpy.context.active_object
    o.name = name
    o.scale = (sx, sy, 1.0)
    o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    nm = make_simple(name + "_mat", (0.003, 0.003, 0.003), 0.98)
    o.data.materials.append(nm)
    # Pure glossy reflection flags: never block camera lens, diffuse light, or cast shadows
    o.visible_camera = False
    o.visible_diffuse = False
    o.visible_shadow = False
    return o


add_neg_fill("neg_fill_right", (0.22, 0.02, 0.08), (0.0, 0.0, 0.004), 0.28, 0.20)
add_neg_fill("neg_fill_front", (-0.04, -0.26, 0.05), (0.0, 0.0, 0.004), 0.32, 0.20)

# ---------------------------------------------------------------------------
# Studio HDRI lighting + controlled accent rim
# ---------------------------------------------------------------------------
w = bpy.data.worlds.new("studio_world")
w.use_nodes = True
wnt = w.node_tree
bg = wnt.nodes["Background"]
hdri_path = AS / "studio.hdr"
if hdri_path.exists():
    env = wnt.nodes.new("ShaderNodeTexEnvironment")
    env.image = bpy.data.images.load(str(hdri_path))
    mp = wnt.nodes.new("ShaderNodeMapping")
    mp.inputs["Rotation"].default_value = (0.0, 0.0, math.radians(38.0))
    tc = wnt.nodes.new("ShaderNodeTexCoord")
    wnt.links.new(tc.outputs["Generated"], mp.inputs["Vector"])
    wnt.links.new(mp.outputs["Vector"], env.inputs["Vector"])
    wnt.links.new(env.outputs["Color"], bg.inputs["Color"])
    bg.inputs["Strength"].default_value = 0.34
else:
    bg.inputs["Color"].default_value = (0.025, 0.027, 0.032, 1.0)
    bg.inputs["Strength"].default_value = 0.25
sc.world = w


def add_area(name, loc, target, size, energy, color=(1.0, 1.0, 1.0)):
    ld = bpy.data.lights.new(name, "AREA")
    ld.energy = energy
    ld.size = size
    ld.color = color
    lo = bpy.data.objects.new(name, ld)
    sc.collection.objects.link(lo)
    lo.location = loc
    lo.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
    return lo


# Grazing warm key from low upper-left (highlights titanium bevel & lugs, zero mirror glare on flat sapphire)
add_area("key_soft", (-0.44, -0.04, 0.13), (0.0, 0.0, 0.004), 0.34, 3.4, (1.0, 0.94, 0.87))
# Crisp cool rim behind right shoulder for titanium edge catchlights & crown flutes
add_area("rim_cool", (0.28, 0.30, 0.14), (0.01, 0.0, 0.004), 0.22, 3.2, (0.86, 0.92, 1.0))
# Subtle low fill on crown side so flank runes & crown OQ cap pop cleanly out of shadow
add_area("crown_fill", (0.30, -0.22, 0.06), (0.025, 0.0, 0.003), 0.18, 1.15, (1.0, 0.93, 0.84))

if args.view == "back":
    add_area("back_key", (0.18, -0.14, -0.16), (0.0, 0.0, -0.003), 0.28, 1.8, (1.0, 0.94, 0.87))
    add_area("back_rim", (-0.22, 0.18, -0.12), (0.0, 0.0, -0.003), 0.24, 1.6, (0.86, 0.92, 1.0))
elif args.view == "internals":
    # Low grazing warm key keeps PCB soldermask rich matte black while gold pads & ICs sparkle
    add_area("int_top", (-0.28, -0.02, 0.14), (0.0, 0.0, 0.004), 0.28, 1.9, (1.0, 0.96, 0.90))
    add_area("int_rim", (0.24, 0.22, 0.12), (0.0, 0.0, 0.003), 0.22, 2.1, (0.86, 0.92, 1.0))

# ---------------------------------------------------------------------------
# Camera: 85 mm macro product lens, deep f/14 DoF so dial + full extended strap stay crisp
# ---------------------------------------------------------------------------
cam_data = bpy.data.cameras.new("hero_cam")
cam_data.lens = 85.0
cam_data.sensor_width = 36.0
cam_data.clip_start = 0.005
cam_data.clip_end = 5.0
cam_data.dof.use_dof = True
cam_data.dof.aperture_fstop = 16.0 if args.view == "internals" else (14.0 if args.view != "back" else 8.0)

cam = bpy.data.objects.new("hero_cam", cam_data)
sc.collection.objects.link(cam)
sc.camera = cam

focus_empty = bpy.data.objects.new("focus_target", None)
sc.collection.objects.link(focus_empty)
if args.view == "back":
    focus_empty.location = (0.0, 0.0, -0.0036)
elif args.view == "internals":
    focus_empty.location = (0.0, 0.0, 0.0025)
else:
    focus_empty.location = (0.0, -0.009, 0.004)
cam_data.dof.focus_object = focus_empty

rig = bpy.data.objects.new("cam_rig", None)
sc.collection.objects.link(rig)
rig.location = focus_empty.location
cam.parent = rig

if args.view == "back":
    cam.location = Vector((0.09, -0.09, -0.22)).normalized() * 0.24
elif args.view == "side":
    cam.location = Vector((0.95, -0.25, 0.18)).normalized() * 0.28
elif args.view == "internals":
    # Tight macro 3/4 view filling the frame with the P127 PCB + components + internal stack
    cam.location = Vector((0.46, -0.58, 0.66)).normalized() * 0.23
else:
    # Full flat-lay 3/4 view fitting the entire strap (buckle to tip) with clean margin at 360°
    cam.location = Vector((0.64, -0.34, 0.62)).normalized() * 0.72

trk = cam.constraints.new("TRACK_TO")
trk.target = rig
trk.track_axis = "TRACK_NEGATIVE_Z"
trk.up_axis = "UP_Y"

# ---------------------------------------------------------------------------
# Cycles OptiX (GPU ONLY — never CPU!) + AgX Medium High Contrast
# ---------------------------------------------------------------------------
sc.render.engine = "CYCLES"
cy = sc.cycles
cy.device = "GPU"

prefs = bpy.context.preferences.addons["cycles"].preferences
prefs.compute_device_type = "OPTIX"
prefs.get_devices()
enabled_gpus = []
for d in prefs.devices:
    if d.type == "OPTIX":
        d.use = True
        enabled_gpus.append(d.name)
    else:
        d.use = False
if not enabled_gpus:
    # Fallback to CUDA GPU-only if OptiX unavailable on driver
    prefs.compute_device_type = "CUDA"
    prefs.get_devices()
    for d in prefs.devices:
        if d.type == "CUDA":
            d.use = True
            enabled_gpus.append(d.name)
        else:
            d.use = False
print("CYCLES GPU ONLY:", prefs.compute_device_type, enabled_gpus)

if args.turntable > 0:
    res_w, res_h = (3840, 2160)
    samples = args.samples or 96
else:
    res_w, res_h = (3840, 2160)
    samples = args.samples or 512

if args.res:
    rw, rh = args.res.lower().split("x")
    res_w, res_h = int(rw), int(rh)

cy.samples = samples
cy.use_adaptive_sampling = True
cy.adaptive_threshold = 0.02 if args.turntable > 0 else 0.01
cy.use_denoising = True
cy.denoiser = "OPENIMAGEDENOISE"
cy.denoising_input_passes = "RGB_ALBEDO_NORMAL"
cy.max_bounces = 8
cy.diffuse_bounces = 4
cy.glossy_bounces = 5
cy.transmission_bounces = 8
cy.transparent_max_bounces = 8
cy.sample_clamp_indirect = 8.0
cy.caustics_reflective = False
cy.caustics_refractive = False

sc.render.resolution_x = res_w
sc.render.resolution_y = res_h
sc.render.resolution_percentage = 100
sc.render.image_settings.file_format = "PNG"
sc.render.image_settings.color_mode = "RGB"

sc.view_settings.view_transform = "AgX"
try:
    sc.view_settings.look = "AgX - Medium High Contrast"
except Exception:
    sc.view_settings.look = "Medium High Contrast"
sc.view_settings.exposure = -0.25

# ---------------------------------------------------------------------------
# Render: single hero/back OR N-frame turntable + self-contained HTML viewer
# ---------------------------------------------------------------------------
if args.turntable > 0:
    n = args.turntable
    OUT.mkdir(parents=True, exist_ok=True)
    frames_b64 = []
    for i in range(n):
        rig.rotation_euler = (0.0, 0.0, math.tau * i / n)
        fpath = OUT / f"frame_{i:02d}.png"
        sc.render.filepath = str(fpath)
        bpy.ops.render.render(write_still=True)
        print(f"TURNTABLE {i + 1}/{n}: {fpath}", flush=True)
        # Embed compressed JPEG thumbnails in HTML viewer? Keep PNG paths or lightweight base64 data URIs
        frames_b64.append(f"frame_{i:02d}.png")
    html = f"""<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>KUT-1 360 Turntable</title>
<style>
  body{{margin:0;background:#0d0e11;color:#e8dfd1;font-family:system-ui,sans-serif;display:flex;flex-direction:column;align-items:center;justify-content:center;height:100vh;overflow:hidden;user-select:none}}
  img{{max-width:96vw;max-height:84vh;border-radius:10px;cursor:grab;box-shadow:0 24px 60px rgba(0,0,0,.6)}}
  img:active{{cursor:grabbing}}
  .hint{{margin-top:14px;font-size:13px;opacity:.7;letter-spacing:.04em}}
</style></head><body>
<img id="v" src="{frames_b64[0]}" draggable="false">
<div class="hint">Drag horizontally to orbit KUT-1 ({n} frames)</div>
<script>
const frames = {json.dumps(frames_b64)};
let idx = 0, drag = false, sx = 0;
const img = document.getElementById('v');
frames.forEach(s => {{ const p = new Image(); p.src = s; }});
addEventListener('pointerdown', e => {{ drag = true; sx = e.clientX; }});
addEventListener('pointerup', () => drag = false);
addEventListener('pointermove', e => {{
  if (!drag) return;
  const dx = e.clientX - sx;
  if (Math.abs(dx) >= 12) {{
    idx = (idx + (dx > 0 ? 1 : -1) + frames.length) % frames.length;
    img.src = frames[idx];
    sx = e.clientX;
  }}
}});
</script></body></html>
"""
    (OUT / "turntable.html").write_text(html, encoding="utf-8")
    print("WROTE VIEWER:", OUT / "turntable.html")
else:
    OUT.parent.mkdir(parents=True, exist_ok=True)
    sc.render.filepath = str(OUT)
    bpy.ops.render.render(write_still=True)
    print("RENDERED:", OUT)
