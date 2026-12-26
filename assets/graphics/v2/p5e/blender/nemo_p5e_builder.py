"""Unified Blender 5.3.1 builder for Nemo Graphics V2 — P5-E Catalog Completion.

Reuses Rev.4/P5-C/P5-D exact camera (ORTHO dist=6.5, pitch=12 deg, yaw=14 deg),
3-point matte lighting, Standard/None color management, and matte palette. Zero baked text.

Targets:
  - props           : 20 final standalone P5-E props (256x256 RGBA, samples=16)
  - m11_low_battery : 30-frame tilting battery cell with pulsing low-coral bar (180x180 @ 20 FPS)
"""

from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path

import bpy
from mathutils import Euler, Vector

_HERE = Path(__file__).resolve()
_P5C_DIR = _HERE.parents[2] / "p5c" / "blender"
if str(_P5C_DIR) not in sys.path:
    sys.path.insert(0, str(_P5C_DIR))

from nemo_p5c_builder import (  # noqa: E402
    _add_box,
    _add_cone,
    _add_cyl,
    _add_sphere,
    _add_torus,
    _fresh_scene,
    _make_mat,
)


def _empty(name: str, col: bpy.types.Collection, loc=(0.0, 0.0, 0.0), parent=None) -> bpy.types.Object:
    e = bpy.data.objects.new(name, None)
    e.location = Vector(loc)
    col.objects.link(e)
    if parent is not None:
        e.parent = parent
        e.matrix_parent_inverse.identity()
    return e


def _bind(child: bpy.types.Object, parent: bpy.types.Object) -> bpy.types.Object:
    child.parent = parent
    child.matrix_parent_inverse.identity()
    return child


def _extra_mats(mats: dict) -> dict:
    m = dict(mats)
    m["low_coral"] = _make_mat("LowCoral", "#F0566E", roughness=0.42, specular=0.32, emission_strength=0.35)
    m["bubble_glass"] = _make_mat("BubbleGlass", "#CCF4FF", roughness=0.06, specular=0.50, alpha=0.32)
    m["bird_teal"] = _make_mat("BirdTeal", "#3BB8C3", roughness=0.68, specular=0.22)
    m["petal_pink"] = _make_mat("PetalPink", "#F28BA0", roughness=0.68, specular=0.20)
    m["mush_red"] = _make_mat("MushRed", "#DF5E68", roughness=0.70, specular=0.22)
    m["lamp_glow"] = _make_mat("LampGlow", "#FFE07E", roughness=0.28, specular=0.32, emission_strength=0.34)
    return m


def _build_battery(mats: dict, col) -> tuple[bpy.types.Object, bpy.types.Object]:
    root = _empty("BattRoot", col)
    _bind(_add_box("BattShell", (0.0, 0.0, 0.0), (1.16, 0.52, 0.72), mats["slate_teal_main"], col, bevel=0.08), root)
    _bind(_add_box("BattIn", (0.0, -0.22, 0.0), (0.98, 0.14, 0.54), mats["deep_dark"], col, bevel=0.05), root)
    _bind(_add_box("BattCap", (0.64, 0.0, 0.0), (0.16, 0.28, 0.34), mats["metal"], col, bevel=0.04), root)
    low_bar = _add_box("BattLowBar", (-0.30, -0.28, 0.0), (0.28, 0.08, 0.38), mats["low_coral"], col, bevel=0.03)
    _bind(low_bar, root)
    return root, low_bar


def render_props(out_dir: Path, samples: int) -> None:
    pdir = out_dir / "props"
    pdir.mkdir(parents=True, exist_ok=True)

    def save(pid: str, sc):
        sc.render.filepath = str(pdir / f"{pid}.png")
        bpy.ops.render.render(write_still=True)
        print(f"[PROP_OK] {pid}", flush=True)

    # p071 battery
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    b, _ = _build_battery(m, sc.collection)
    b.rotation_euler = Euler((math.radians(8), math.radians(-10), math.radians(-12)))
    save("p071", sc)

    # p072 wifi (3 clean stacked arcs + dot)
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("WifiRoot", sc.collection)
    _bind(_add_sphere("WifiDot", (0.0, 0.0, -0.44), 0.14, m["cyan"], sc.collection), r)
    for idx, (rad, th, span) in enumerate(((0.34, 0.075, 86), (0.60, 0.078, 92), (0.86, 0.080, 96))):
        n_seg = 9
        for k in range(n_seg):
            ang = math.radians(90 - span / 2 + span * k / (n_seg - 1))
            _bind(_add_sphere(f"WArc_{idx}_{k}", (rad * math.cos(ang), 0.0, -0.44 + rad * math.sin(ang)), th, m["cyan"] if idx < 2 else m["sky"], sc.collection), r)
    save("p072", sc)

    # p073 charging_plug
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Plug", sc.collection)
    _bind(_add_box("PlugBody", (0.0, 0.0, -0.06), (0.76, 0.44, 0.68), m["cream"], sc.collection, bevel=0.09), r)
    for sx in (-0.20, 0.20):
        _bind(_add_cyl(f"Prong_{sx}", (sx, 0.0, 0.48), 0.065, 0.44, m["metal"], sc.collection), r)
    _bind(_add_cyl("PlugCollar", (0.0, 0.0, -0.48), 0.16, 0.24, m["slate_teal_main"], sc.collection), r)
    _bind(_add_cyl("PlugCord", (0.0, 0.0, -0.72), 0.085, 0.34, m["dark_slate"], sc.collection), r)
    _bind(_add_sphere("PlugDot", (0.0, -0.23, -0.04), 0.09, m["cyan"], sc.collection), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-12), math.radians(-14)))
    save("p073", sc)

    # p074 bluetooth (clean matte glyph on rounded badge)
    sc, m = _fresh_scene(256, samples, ortho_scale=2.45); m = _extra_mats(m)
    r = _empty("BTRoot", sc.collection)
    _bind(_add_box("BTBadge", (0.0, 0.0, 0.0), (1.06, 0.28, 1.32), m["slate_teal_main"], sc.collection, bevel=0.14), r)
    _bind(_add_cyl("BTStem", (0.0, -0.16, 0.0), 0.055, 0.86, m["cyan"], sc.collection), r)
    segs = [
        ((0.16, -0.16, 0.26), (0.0, math.radians(-42), 0.0), 0.44),
        ((0.16, -0.16, 0.10), (0.0, math.radians(42), 0.0), 0.44),
        ((0.16, -0.16, -0.10), (0.0, math.radians(-42), 0.0), 0.44),
        ((0.16, -0.16, -0.26), (0.0, math.radians(42), 0.0), 0.44),
        ((-0.14, -0.16, 0.12), (0.0, math.radians(-46), 0.0), 0.36),
        ((-0.14, -0.16, -0.12), (0.0, math.radians(46), 0.0), 0.36),
    ]
    for i, (loc, rot, ln) in enumerate(segs):
        _bind(_add_cyl(f"BTSeg_{i}", loc, 0.048, ln, m["cyan"], sc.collection, rot=rot), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-10), math.radians(-10)))
    save("p074", sc)

    # p075 sd_card
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("SD", sc.collection)
    _bind(_add_box("SDBody", (0.0, 0.0, -0.06), (0.98, 0.18, 1.24), m["dark_slate"], sc.collection, bevel=0.05), r)
    _bind(_add_box("SDLabel", (0.0, -0.10, -0.24), (0.78, 0.04, 0.64), m["coral"], sc.collection, bevel=0.02), r)
    for idx, xx in enumerate((-0.26, -0.09, 0.09, 0.26)):
        _bind(_add_box(f"SDPin_{idx}", (xx, -0.10, 0.38), (0.10, 0.04, 0.24), m["sun_gold"], sc.collection, bevel=0.01), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-12), math.radians(-12)))
    save("p075", sc)

    # p076 muted_mic
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("MMic", sc.collection)
    _bind(_add_sphere("MMHead", (0.0, 0.0, 0.26), 0.26, m["metal"], sc.collection, scale=(1.0, 1.0, 1.28)), r)
    _bind(_add_cyl("MMStem", (0.0, 0.0, -0.32), 0.11, 0.66, m["dark_slate"], sc.collection), r)
    _bind(_add_box("MMBase", (0.0, 0.0, -0.64), (0.62, 0.36, 0.12), m["slate_teal_deep"], sc.collection, bevel=0.03), r)
    _bind(_add_cyl("MMSlash", (0.0, -0.24, 0.08), 0.072, 1.48, m["low_coral"], sc.collection, rot=(0.0, math.radians(-42), 0.0)), r)
    save("p076", sc)

    # p077 speaker
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Spk", sc.collection)
    _bind(_add_box("SpkBack", (-0.36, 0.0, 0.0), (0.44, 0.42, 0.56), m["slate_teal_main"], sc.collection, bevel=0.06), r)
    _bind(_add_cone("SpkCone", (0.06, 0.0, 0.0), 0.28, 0.54, 0.54, m["cream"], sc.collection, rot=(0.0, math.radians(90), 0.0)), r)
    for idx, (rad, span) in enumerate(((0.46, 56), (0.72, 64))):
        for k in range(6):
            ang = math.radians(-span / 2 + span * k / 5)
            _bind(_add_sphere(f"SW_{idx}_{k}", (0.28 + rad * math.cos(ang), 0.0, rad * math.sin(ang)), 0.058, m["cyan"], sc.collection), r)
    save("p077", sc)

    # p078 cloud_sync
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    r = _empty("CSync", sc.collection)
    for nm, loc, rad in (("C1", (-0.42, 0.0, -0.02), 0.34), ("C2", (0.0, 0.0, 0.14), 0.44), ("C3", (0.44, 0.0, -0.04), 0.32)):
        _bind(_add_sphere(nm, loc, rad, m["cream"], sc.collection, scale=(1.05, 0.72, 0.92)), r)
    _bind(_add_box("CBase", (0.0, 0.0, -0.16), (0.98, 0.48, 0.34), m["cream"], sc.collection, bevel=0.08), r)
    _bind(_add_torus("SyncArc", (0.0, -0.32, -0.08), 0.24, 0.055, m["cyan"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    _bind(_add_cone("SyncTip", (0.24, -0.34, -0.08), 0.11, 0.02, 0.18, m["cyan"], sc.collection), r)
    save("p078", sc)

    # p079 temperature
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Temp", sc.collection)
    _bind(_add_cyl("TStem", (0.0, 0.0, 0.16), 0.20, 1.06, m["cream"], sc.collection), r)
    _bind(_add_sphere("TTop", (0.0, 0.0, 0.68), 0.20, m["cream"], sc.collection), r)
    _bind(_add_sphere("TBulb", (0.0, 0.0, -0.44), 0.36, m["low_coral"], sc.collection), r)
    _bind(_add_cyl("TFill", (0.0, -0.08, -0.04), 0.105, 0.76, m["low_coral"], sc.collection), r)
    r.rotation_euler = Euler((math.radians(6), math.radians(-8), math.radians(-10)))
    save("p079", sc)

    # p084 toothbrush
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    r = _empty("Brush", sc.collection)
    _bind(_add_cyl("BrHandle", (0.0, 0.0, -0.10), 0.11, 1.48, m["cyan"], sc.collection), r)
    _bind(_add_box("BrGrip", (0.0, -0.06, -0.34), (0.16, 0.12, 0.48), m["cream"], sc.collection, bevel=0.04), r)
    _bind(_add_box("BrHead", (-0.16, 0.0, 0.56), (0.28, 0.22, 0.38), m["cream"], sc.collection, bevel=0.04), r)
    _bind(_add_box("BrPaste", (-0.28, 0.0, 0.56), (0.14, 0.18, 0.30), m["wave_teal"], sc.collection, bevel=0.05), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-6), math.radians(32)))
    save("p084", sc)

    # p085 soap_bubble
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    _add_sphere("Bub1", (-0.14, 0.0, -0.06), 0.52, m["bubble_glass"], sc.collection)
    _add_torus("BubRim1", (-0.14, -0.10, -0.06), 0.49, 0.03, m["cyan"], sc.collection, rot=(math.radians(90), 0.0, 0.0))
    _add_sphere("BubGlint1", (-0.34, -0.44, 0.18), 0.13, m["cream"], sc.collection, scale=(0.9, 0.4, 1.2))
    _add_sphere("Bub2", (0.48, 0.0, 0.44), 0.24, m["bubble_glass"], sc.collection)
    _add_torus("BubRim2", (0.48, -0.06, 0.44), 0.22, 0.022, m["cyan"], sc.collection, rot=(math.radians(90), 0.0, 0.0))
    save("p085", sc)

    # p086 towel
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Towel", sc.collection)
    _bind(_add_box("TwBot", (0.0, 0.0, -0.22), (1.16, 0.84, 0.28), m["wave_teal"], sc.collection, bevel=0.08), r)
    _bind(_add_box("TwMid", (0.0, 0.0, 0.04), (1.12, 0.80, 0.26), m["cream"], sc.collection, bevel=0.08), r)
    _bind(_add_box("TwTop", (0.0, 0.0, 0.28), (1.08, 0.78, 0.24), m["slate_teal_main"], sc.collection, bevel=0.08), r)
    r.rotation_euler = Euler((math.radians(14), math.radians(-8), math.radians(-14)))
    save("p086", sc)

    # p087 desk_lamp
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    r = _empty("Lamp", sc.collection)
    _bind(_add_cyl("LpBase", (-0.18, 0.0, -0.62), 0.42, 0.14, m["slate_teal_deep"], sc.collection), r)
    _bind(_add_cyl("LpArm1", (-0.30, 0.0, -0.18), 0.055, 0.84, m["metal"], sc.collection, rot=(0.0, math.radians(-18), 0.0)), r)
    _bind(_add_cyl("LpArm2", (-0.08, 0.0, 0.36), 0.055, 0.68, m["metal"], sc.collection, rot=(0.0, math.radians(48), 0.0)), r)
    _bind(_add_cone("LpShade", (0.28, 0.0, 0.44), 0.38, 0.16, 0.44, m["amber"], sc.collection, rot=(0.0, math.radians(28), 0.0)), r)
    _bind(_add_sphere("LpBulb", (0.34, 0.0, 0.26), 0.17, m["lamp_glow"], sc.collection), r)
    save("p087", sc)

    # p088 fan
    sc, m = _fresh_scene(256, samples, ortho_scale=2.65); m = _extra_mats(m)
    r = _empty("Fan", sc.collection)
    _bind(_add_cyl("FanBase", (0.0, 0.0, -0.66), 0.40, 0.14, m["slate_teal_deep"], sc.collection), r)
    _bind(_add_cyl("FanNeck", (0.0, 0.0, -0.34), 0.08, 0.54, m["metal"], sc.collection), r)
    _bind(_add_torus("FanGuard", (0.0, 0.0, 0.22), 0.58, 0.068, m["cream"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    _bind(_add_sphere("FanHub", (0.0, -0.06, 0.22), 0.16, m["coral"], sc.collection), r)
    for k in range(3):
        ang = math.radians(k * 120 + 20)
        _bind(_add_sphere(f"Blade_{k}", (0.28 * math.cos(ang), 0.0, 0.22 + 0.28 * math.sin(ang)), 0.20, m["cyan"], sc.collection, scale=(1.15, 0.25, 0.65), rot=(0.0, -ang, 0.0)), r)
    save("p088", sc)

    # p090 first_aid_box
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Aid", sc.collection)
    _bind(_add_box("AidBody", (0.0, 0.0, -0.08), (1.16, 0.54, 0.86), m["cream"], sc.collection, bevel=0.09), r)
    _bind(_add_torus("AidHandle", (0.0, 0.0, 0.42), 0.22, 0.058, m["slate_teal_main"], sc.collection, rot=(math.radians(90), 0.0, 0.0)), r)
    _bind(_add_box("AidCrossV", (0.0, -0.29, -0.08), (0.18, 0.05, 0.48), m["coral"], sc.collection, bevel=0.02), r)
    _bind(_add_box("AidCrossH", (0.0, -0.29, -0.08), (0.48, 0.05, 0.18), m["coral"], sc.collection, bevel=0.02), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-8), math.radians(-12)))
    save("p090", sc)

    # p096 bird
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Bird", sc.collection)
    _bind(_add_sphere("BdBody", (0.0, 0.0, -0.04), 0.46, m["bird_teal"], sc.collection, scale=(1.18, 0.86, 0.96)), r)
    _bind(_add_sphere("BdBelly", (0.06, -0.18, -0.18), 0.34, m["cream"], sc.collection, scale=(0.95, 0.68, 0.82)), r)
    _bind(_add_sphere("BdHead", (0.28, 0.0, 0.34), 0.30, m["bird_teal"], sc.collection), r)
    _bind(_add_cone("BdBeak", (0.60, -0.06, 0.32), 0.11, 0.02, 0.24, m["sun_gold"], sc.collection, rot=(0.0, math.radians(90), 0.0)), r)
    _bind(_add_sphere("BdEye", (0.40, -0.24, 0.40), 0.068, m["dark_slate"], sc.collection), r)
    _bind(_add_sphere("BdWing", (-0.08, -0.34, 0.0), 0.28, m["slate_teal_main"], sc.collection, scale=(1.2, 0.35, 0.72), rot=(0.0, math.radians(16), 0.0)), r)
    _bind(_add_cone("BdTail", (-0.58, 0.0, 0.08), 0.22, 0.04, 0.44, m["slate_teal_main"], sc.collection, rot=(0.0, math.radians(-115), 0.0)), r)
    r.rotation_euler = Euler((math.radians(6), math.radians(-4), math.radians(-10)))
    save("p096", sc)

    # p097 flower
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Flower", sc.collection)
    _bind(_add_cyl("FlStem", (0.0, 0.0, -0.36), 0.055, 0.72, m["leaf_teal"], sc.collection), r)
    _bind(_add_sphere("FlLeaf", (0.26, 0.0, -0.44), 0.20, m["leaf_teal"], sc.collection, scale=(1.25, 0.35, 0.65), rot=(0.0, math.radians(-24), 0.0)), r)
    for k in range(6):
        ang = math.radians(k * 60)
        _bind(_add_sphere(f"Petal_{k}", (0.34 * math.cos(ang), 0.0, 0.22 + 0.34 * math.sin(ang)), 0.24, m["petal_pink"], sc.collection, scale=(0.95, 0.45, 0.95)), r)
    _bind(_add_sphere("FlCenter", (0.0, -0.10, 0.22), 0.22, m["sun_gold"], sc.collection), r)
    save("p097", sc)

    # p098 leaf
    sc, m = _fresh_scene(256, samples, ortho_scale=2.45); m = _extra_mats(m)
    r = _empty("Leaf", sc.collection)
    _bind(_add_sphere("LfBody", (0.0, 0.0, 0.06), 0.56, m["leaf_teal"], sc.collection, scale=(0.82, 0.28, 1.28)), r)
    _bind(_add_cyl("LfVein", (0.0, -0.14, -0.06), 0.04, 1.38, m["cream"], sc.collection), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-18), math.radians(-12)))
    save("p098", sc)

    # p099 mushroom
    sc, m = _fresh_scene(256, samples, ortho_scale=2.45); m = _extra_mats(m)
    _add_cyl("MStem", (0.0, 0.0, -0.34), 0.26, 0.64, m["cream"], sc.collection)
    _add_sphere("MCap", (0.0, 0.0, 0.14), 0.62, m["mush_red"], sc.collection, scale=(1.12, 1.0, 0.72))
    for nm, loc in (("MD1", (-0.26, -0.44, 0.24)), ("MD2", (0.28, -0.42, 0.20)), ("MD3", (0.02, -0.30, 0.46))):
        _add_sphere(nm, loc, 0.12, m["cream"], sc.collection, scale=(1.0, 0.45, 0.9))
    save("p099", sc)

    # p100 paper_boat — classic folded origami paper boat silhouette (bmesh flared hull + pointed prows + central sail peak)
    import bmesh
    sc, m = _fresh_scene(256, samples, ortho_scale=2.55); m = _extra_mats(m)
    r = _empty("Boat", sc.collection)

    def _mesh_obj(name, verts, faces, mat):
        me = bpy.data.meshes.new(name)
        bm = bmesh.new()
        bverts = [bm.verts.new(v) for v in verts]
        for f in faces:
            bm.faces.new([bverts[i] for i in f])
        bm.normal_update()
        bm.to_mesh(me)
        bm.free()
        obj = bpy.data.objects.new(name, me)
        obj.data.materials.append(mat)
        sc.collection.objects.link(obj)
        return obj

    # Flared trapezoidal origami hull: narrow flat keel at bottom, wide pointed bow/stern prows at top
    hull_verts = [
        (-0.50, -0.18, -0.34), (0.50, -0.18, -0.34), (0.50, 0.18, -0.34), (-0.50, 0.18, -0.34),  # 0..3 bottom keel
        (-0.88, 0.00, 0.18),   (0.88, 0.00, 0.18),                                                # 4,5 pointed bow/stern prows
        (0.00, -0.34, 0.06),   (0.00, 0.34, 0.06),                                                # 6,7 flared mid side gunwales
    ]
    hull_faces = [
        (0, 1, 2, 3),       # bottom
        (0, 4, 6), (1, 6, 5), (0, 6, 1),  # front wall triangles
        (3, 7, 4), (2, 5, 7), (3, 2, 7),  # back wall triangles
        (4, 3, 0), (5, 1, 2),             # sharp triangular bow/stern undersides
    ]
    _bind(_mesh_obj("OrigamiHull", hull_verts, hull_faces, m["cream"]), r)

    # Crisp central folded triangular sail peak
    sail_verts = [
        (-0.42, 0.00, -0.02), (0.42, 0.00, -0.02),
        (0.00, -0.16, 0.02),  (0.00, 0.16, 0.02),
        (0.00, 0.00, 0.66),
    ]
    sail_faces = [(0, 2, 4), (2, 1, 4), (1, 3, 4), (3, 0, 4)]
    _bind(_mesh_obj("OrigamiSail", sail_verts, sail_faces, m["sky"]), r)

    # Subtle matte teal waterline crease strip on front hull
    _bind(_add_box("BtCrease", (0.0, -0.21, -0.24), (0.98, 0.05, 0.07), m["wave_teal"], sc.collection, bevel=0.015), r)
    r.rotation_euler = Euler((math.radians(8), math.radians(-4), math.radians(-16)))
    save("p100", sc)


def render_m11_low_battery(out_dir: Path, samples: int) -> None:
    d = out_dir / "m11_low_battery" / "l2_frames"
    d.mkdir(parents=True, exist_ok=True)
    sc, m = _fresh_scene(180, min(samples, 10), ortho_scale=2.55); m = _extra_mats(m)
    b, low_bar = _build_battery(m, sc.collection)
    bsdf = next(n for n in m["low_coral"].node_tree.nodes if n.type == "BSDF_PRINCIPLED")

    n = 30
    for i in range(n):
        u = i / max(1, n - 1)
        pulse = 0.2 + 0.8 * (0.5 + 0.5 * math.sin(u * math.pi * 6.0))
        if "Emission Strength" in bsdf.inputs:
            bsdf.inputs["Emission Strength"].default_value = 0.12 + 0.65 * pulse
        low_bar.scale = (1.0, 1.0, 0.92 + 0.12 * pulse)
        b.rotation_euler = Euler((math.radians(8), math.radians(-8), math.radians(-10 + 5.0 * math.sin(u * math.pi * 4.0))))
        sc.render.filepath = str(d / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] m11_low_battery ({n} frames)", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--samples", type=int, default=16)
    args = ap.parse_args(argv)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    tlist = [x.strip() for x in args.target.split(",")]
    if "props" in tlist:
        render_props(args.out_dir, max(args.samples, 16))
    if "m11_low_battery" in tlist:
        render_m11_low_battery(args.out_dir, args.samples)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
