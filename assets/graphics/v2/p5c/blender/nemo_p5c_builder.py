"""Unified Blender 5.3.1 builder for Nemo Graphics V2 — P5-C Daily Companion.

Reuses Rev.4's exact camera (ORTHO dist=6.5, pitch=12 deg, yaw=14 deg), 3-point matte
lighting, Standard/None color management, and cohesive matte palette. Zero baked text.

Targets:
  - props            : 20 standalone P5-C props (256x256 RGBA, samples=16)
  - s09_alarm_wakeup : 60-frame ringing twin-bell alarm clock (240x240 RGBA @ 20 FPS)
  - m10_notify       : 22-frame swinging matte bell + clapper (180x180 RGBA @ 20 FPS)
"""

from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Euler, Vector


def _hex_to_rgba(hex_str: str, alpha: float = 1.0) -> tuple[float, float, float, float]:
    h = hex_str.lstrip("#")
    r, g, b = (int(h[i : i + 2], 16) / 255.0 for i in (0, 2, 4))

    def srgb_to_lin(c: float) -> float:
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

    return (srgb_to_lin(r), srgb_to_lin(g), srgb_to_lin(b), alpha)


def _set_smooth(obj: bpy.types.Object) -> None:
    if obj.type != "MESH" or not obj.data.polygons:
        return
    obj.data.polygons.foreach_set("use_smooth", [True] * len(obj.data.polygons))
    obj.data.update()


def _add_bevel(obj: bpy.types.Object, width: float = 0.03, segments: int = 3) -> None:
    mod = obj.modifiers.new(name="Bevel", type="BEVEL")
    mod.width = width
    mod.segments = segments
    mod.limit_method = "ANGLE"
    mod.angle_limit = math.radians(30.0)


def _make_mat(
    name: str,
    hex_str: str,
    *,
    roughness: float = 0.72,
    metallic: float = 0.0,
    specular: float = 0.26,
    emission_strength: float = 0.0,
    alpha: float = 1.0,
) -> bpy.types.Material:
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    rgba = _hex_to_rgba(hex_str, 1.0)
    bsdf.inputs["Base Color"].default_value = rgba
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = specular
    if "Alpha" in bsdf.inputs:
        bsdf.inputs["Alpha"].default_value = alpha
    if emission_strength > 0.0 and "Emission Color" in bsdf.inputs:
        bsdf.inputs["Emission Color"].default_value = rgba
        bsdf.inputs["Emission Strength"].default_value = emission_strength
    return mat


def _build_palette() -> dict[str, bpy.types.Material]:
    return {
        "slate_teal_main": _make_mat("SlateTealMain", "#3D809B", roughness=0.66, specular=0.28),
        "slate_teal_mid": _make_mat("SlateTealMid", "#2B6278", roughness=0.70, specular=0.24),
        "slate_teal_deep": _make_mat("SlateTealDeep", "#1B4658", roughness=0.76, specular=0.20),
        "cream": _make_mat("CreamMatte", "#F2ECE0", roughness=0.76, specular=0.20),
        "sky": _make_mat("CanvasSky", "#DCEEF5", roughness=0.78, specular=0.18),
        "cyan": _make_mat("NemoCyan", "#35DCFF", roughness=0.52, specular=0.30, emission_strength=0.16),
        "sun_gold": _make_mat("SunGold", "#F4B63D", roughness=0.56, specular=0.30, emission_strength=0.05),
        "amber": _make_mat("AmberAccent", "#EAA236", roughness=0.58, specular=0.28),
        "coral": _make_mat("CoralAccent", "#EA5E76", roughness=0.62, specular=0.26),
        "wave_teal": _make_mat("WaveTeal", "#2B8CA8", roughness=0.66, specular=0.24),
        "leaf_teal": _make_mat("LeafTeal", "#38A89A", roughness=0.70, specular=0.22),
        "metal": _make_mat("BrushedMetal", "#7A919E", roughness=0.34, metallic=0.50, specular=0.45),
        "dark_slate": _make_mat("DarkSlate", "#2B3B46", roughness=0.58, metallic=0.18, specular=0.30),
        "deep_dark": _make_mat("DeepDark", "#1D2830", roughness=0.66, metallic=0.12, specular=0.26),
        "milk_tea": _make_mat("MilkTea", "#D7B28E", roughness=0.56, specular=0.24),
        "crust_gold": _make_mat("CrustGold", "#D99A4E", roughness=0.74, specular=0.20),
        "cheese_warm": _make_mat("CheeseWarm", "#F5CB68", roughness=0.64, specular=0.22),
        "wood_warm": _make_mat("WoodWarm", "#B67D52", roughness=0.76, specular=0.18),
        "chocolate": _make_mat("Chocolate", "#5B3829", roughness=0.60, specular=0.24),
        "berry": _make_mat("BerryRed", "#D94D6A", roughness=0.52, specular=0.32),
        "glass_clear": _make_mat("GlassClear", "#E6F6FC", roughness=0.08, specular=0.45, alpha=0.22),
        "glass_rim": _make_mat("GlassRim", "#E6F6FC", roughness=0.14, specular=0.50, alpha=0.66),
        "sand_amber": _make_mat("SandAmber", "#F0B64B", roughness=0.80, specular=0.16),
    }


def _link_to_col(obj: bpy.types.Object, col: bpy.types.Collection) -> None:
    for c in list(obj.users_collection):
        c.objects.unlink(obj)
    col.objects.link(obj)


def _parent_keep(child: bpy.types.Object, parent: bpy.types.Object) -> None:
    child.parent = parent
    child.matrix_parent_inverse = parent.matrix_world.inverted()


def _add_box(name, loc, scale, mat, col, *, bevel=0.025, rot=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    bpy.ops.object.transform_apply(scale=True)
    if bevel > 0.0:
        _add_bevel(o, width=bevel, segments=3)
    _set_smooth(o)
    o.data.materials.append(mat)
    _link_to_col(o, col)
    return o


def _add_cyl(name, loc, radius, depth, mat, col, *, verts=32, rot=(0.0, 0.0, 0.0), bevel=0.015):
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=depth, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    if bevel > 0.0:
        _add_bevel(o, width=bevel, segments=3)
    _set_smooth(o)
    o.data.materials.append(mat)
    _link_to_col(o, col)
    return o


def _add_cone(name, loc, r1, r2, depth, mat, col, *, verts=32, rot=(0.0, 0.0, 0.0), bevel=0.01):
    bpy.ops.mesh.primitive_cone_add(vertices=verts, radius1=r1, radius2=r2, depth=depth, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    if bevel > 0.0:
        _add_bevel(o, width=bevel, segments=2)
    _set_smooth(o)
    o.data.materials.append(mat)
    _link_to_col(o, col)
    return o


def _add_sphere(name, loc, radius, mat, col, *, scale=(1.0, 1.0, 1.0), rot=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=16, radius=radius, location=loc, rotation=rot)
    o = bpy.context.active_object
    o.name = name
    o.scale = scale
    bpy.ops.object.transform_apply(scale=True)
    _set_smooth(o)
    o.data.materials.append(mat)
    _link_to_col(o, col)
    return o


def _add_torus(name, loc, major_r, minor_r, mat, col, *, rot=(0.0, 0.0, 0.0), maj_seg=36, min_seg=14):
    bpy.ops.mesh.primitive_torus_add(
        major_radius=major_r, minor_radius=minor_r,
        major_segments=maj_seg, minor_segments=min_seg,
        location=loc, rotation=rot,
    )
    o = bpy.context.active_object
    o.name = name
    _set_smooth(o)
    o.data.materials.append(mat)
    _link_to_col(o, col)
    return o


def _fresh_scene(res_px: int, samples: int, ortho_scale: float = 2.45):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    mats = _build_palette()

    world = bpy.data.worlds.new("Rev4StageWorld")
    sc.world = world
    world.use_nodes = True
    bg = next(n for n in world.node_tree.nodes if n.type == "BACKGROUND")
    bg.inputs["Color"].default_value = (0.14, 0.18, 0.22, 1.0)
    bg.inputs["Strength"].default_value = 0.56

    cam_data = bpy.data.cameras.new("StageCam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = ortho_scale
    cam = bpy.data.objects.new("StageCam", cam_data)
    sc.collection.objects.link(cam)

    dist = 6.5
    pitch = math.radians(12.0)
    yaw = math.radians(14.0)
    pos = Vector((
        dist * math.sin(yaw) * math.cos(pitch),
        -dist * math.cos(yaw) * math.cos(pitch),
        dist * math.sin(pitch) + 0.06,
    ))
    cam.location = pos
    cam.rotation_euler = (Vector((0.0, 0.0, 0.0)) - pos).to_track_quat("-Z", "Y").to_euler()
    sc.camera = cam

    def area(name, loc, target, hex_c, energy, size):
        ld = bpy.data.lights.new(name=name, type="AREA")
        ld.color = _hex_to_rgba(hex_c)[:3]
        ld.energy = energy
        ld.size = size
        lo = bpy.data.objects.new(name, ld)
        lo.location = Vector(loc)
        lo.rotation_euler = (Vector(target) - lo.location).to_track_quat("-Z", "Y").to_euler()
        sc.collection.objects.link(lo)

    area("KeyLight", (-3.2, -3.5, 4.1), (0.0, 0.0, 0.0), "#FFF7EB", 265.0, 3.0)
    area("FillLight", (3.6, -2.5, 2.0), (0.0, 0.0, 0.0), "#C8EEFC", 122.0, 4.0)
    area("CyanRimLight", (2.2, 3.0, 2.8), (0.0, 0.0, 0.05), "#35DCFF", 135.0, 2.2)

    sc.render.engine = "CYCLES"
    sc.cycles.device = "CPU"
    sc.cycles.samples = samples
    sc.cycles.use_adaptive_sampling = True
    sc.cycles.adaptive_threshold = 0.03
    sc.cycles.use_denoising = False
    sc.cycles.seed = 42
    sc.cycles.max_bounces = 4
    sc.cycles.diffuse_bounces = 2
    sc.cycles.glossy_bounces = 2
    sc.cycles.transparent_max_bounces = 8
    sc.render.film_transparent = True
    sc.render.resolution_x = res_px
    sc.render.resolution_y = res_px
    sc.render.resolution_percentage = 100
    sc.render.fps = 20
    sc.render.image_settings.file_format = "PNG"
    sc.render.image_settings.color_mode = "RGBA"
    sc.render.image_settings.color_depth = "8"
    sc.view_settings.view_transform = "Standard"
    sc.view_settings.look = "None"
    sc.view_settings.exposure = 0.0
    return sc, mats


# ---------------------------------------------------------------------------
# Reusable Clock / Bell Assemblies (used for both standalone props & animations)
# ---------------------------------------------------------------------------
def _build_alarm_clock(mats, col):
    root = bpy.data.objects.new("AlarmRoot", None)
    col.objects.link(root)

    body = _add_cyl("ClkBody", (0, 0, 0), 0.52, 0.34, mats["coral"], col, verts=40, rot=(math.pi / 2.0, 0, 0), bevel=0.05)
    rim = _add_torus("ClkRim", (0, -0.16, 0), 0.44, 0.048, mats["cream"], col, rot=(math.pi / 2.0, 0, 0))
    face = _add_cyl("ClkFace", (0, -0.165, 0), 0.42, 0.03, mats["cream"], col, verts=36, rot=(math.pi / 2.0, 0, 0), bevel=0.008)
    # 4 cardinal tick dots (no tiny numbers!)
    for a_deg in (0, 90, 180, 270):
        ar = math.radians(a_deg)
        tk = _add_cyl(f"Tk_{a_deg}", (math.sin(ar) * 0.32, -0.188, math.cos(ar) * 0.32), 0.035, 0.02, mats["slate_teal_deep"], col, verts=16, rot=(math.pi / 2.0, 0, 0), bevel=0.004)
        _parent_keep(tk, root)
    h_hand = _add_box("ClkHour", (0.08, -0.20, 0.08), (0.06, 0.025, 0.24), mats["dark_slate"], col, bevel=0.01, rot=(0, math.radians(-38), 0))
    m_hand = _add_box("ClkMin", (-0.06, -0.205, 0.14), (0.046, 0.025, 0.32), mats["slate_teal_deep"], col, bevel=0.01, rot=(0, math.radians(18), 0))
    pin = _add_sphere("ClkPin", (0, -0.215, 0), 0.055, mats["amber"], col)
    # Feet
    fl = _add_cyl("FootL", (-0.32, 0, -0.49), 0.065, 0.22, mats["metal"], col, rot=(0, math.radians(-26), 0), bevel=0.014)
    fr = _add_cyl("FootR", (0.32, 0, -0.49), 0.065, 0.22, mats["metal"], col, rot=(0, math.radians(26), 0), bevel=0.014)

    # Twin bells + central hammer
    bells = []
    for side, sx in (("L", -1.0), ("R", 1.0)):
        st = _add_cyl(f"BellStem_{side}", (sx * 0.36, 0, 0.48), 0.04, 0.20, mats["metal"], col, rot=(0, sx * math.radians(32), 0), bevel=0.008)
        bl = _add_sphere(f"BellCap_{side}", (sx * 0.44, 0, 0.56), 0.22, mats["sun_gold"], col, scale=(1.0, 0.92, 0.72), rot=(0, sx * math.radians(32), 0))
        _parent_keep(st, root)
        _parent_keep(bl, root)
        bells.append(bl)
    ham_stem = _add_cyl("HamStem", (0, 0, 0.60), 0.032, 0.22, mats["metal"], col, bevel=0.006)
    ham_head = _add_cyl("HamHead", (0, 0, 0.72), 0.065, 0.22, mats["amber"], col, rot=(0, math.pi / 2.0, 0), bevel=0.018)
    for o in (body, rim, face, h_hand, m_hand, pin, fl, fr, ham_stem, ham_head):
        _parent_keep(o, root)
    return root, bells, (ham_stem, ham_head)


def _build_hand_bell(mats, col):
    pivot = bpy.data.objects.new("BellPivot", None)
    pivot.location = Vector((0.0, 0.0, 0.42))
    col.objects.link(pivot)

    dome = _add_cone("BellDome", (0, 0, -0.08), 0.50, 0.20, 0.66, mats["sun_gold"], col, verts=36, bevel=0.04)
    lip = _add_torus("BellLip", (0, 0, -0.40), 0.50, 0.068, mats["amber"], col)
    top_cap = _add_sphere("BellTop", (0, 0, 0.25), 0.20, mats["sun_gold"], col, scale=(1.0, 1.0, 0.68))
    handle = _add_cyl("BellHandle", (0, 0, 0.52), 0.085, 0.40, mats["slate_teal_main"], col, bevel=0.024)
    knob = _add_sphere("BellKnob", (0, 0, 0.72), 0.11, mats["slate_teal_deep"], col)
    clapper = _add_sphere("BellClapper", (0, 0, -0.47), 0.125, mats["coral"], col)
    for o in (dome, lip, top_cap, handle, knob):
        _parent_keep(o, pivot)
    clap_piv = bpy.data.objects.new("ClapperPivot", None)
    clap_piv.location = Vector((0.0, 0.0, 0.10))
    col.objects.link(clap_piv)
    _parent_keep(clap_piv, pivot)
    _parent_keep(clapper, clap_piv)
    return pivot, clap_piv


# ---------------------------------------------------------------------------
# Target 1: 20 Standalone P5-C Props (256x256 RGBA)
# ---------------------------------------------------------------------------
def render_props(out_dir: Path, samples: int) -> None:
    p_dir = out_dir / "props"
    p_dir.mkdir(parents=True, exist_ok=True)

    def save(pid: str) -> None:
        bpy.context.scene.render.filepath = str(p_dir / f"{pid}.png")
        bpy.ops.render.render(write_still=True)
        print(f"[PROP_OK] {pid}.png", flush=True)

    # p003 boba_tea
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.55)
    col = sc.collection
    root = bpy.data.objects.new("Boba", None); col.objects.link(root)
    parts = [
        _add_cone("Cup", (0, 0, -0.10), 0.34, 0.45, 0.96, mats["milk_tea"], col, verts=36, bevel=0.03),
        _add_cyl("LidRim", (0, 0, 0.40), 0.47, 0.08, mats["cream"], col, verts=36, bevel=0.025),
        _add_sphere("Dome", (0, 0, 0.40), 0.44, mats["glass_clear"], col, scale=(1.0, 1.0, 0.72)),
        _add_cyl("Straw", (0.10, 0, 0.72), 0.068, 0.76, mats["coral"], col, verts=24, rot=(0, math.radians(10), 0), bevel=0.012),
        _add_cyl("Band", (0, 0, 0.02), 0.415, 0.14, mats["cream"], col, verts=36, bevel=0.01),
    ]
    for bx, by, bz in ((-0.16, -0.32, -0.42), (0.02, -0.35, -0.46), (0.18, -0.30, -0.38), (-0.06, -0.34, -0.28), (0.12, -0.32, -0.24)):
        parts.append(_add_sphere("Pearl", (bx, by, bz), 0.082, mats["chocolate"], col))
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-8), 0))
    save("p003")

    # p004 ramen_bowl
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.55)
    col = sc.collection
    root = bpy.data.objects.new("Ramen", None); col.objects.link(root)
    parts = [
        _add_sphere("BowlOuter", (0, 0, 0.02), 0.62, mats["slate_teal_main"], col, scale=(1.0, 1.0, 0.72)),
        _add_cyl("Foot", (0, 0, -0.39), 0.28, 0.14, mats["slate_teal_deep"], col, bevel=0.02),
        _add_torus("Rim", (0, 0, 0.18), 0.56, 0.065, mats["coral"], col),
        _add_cyl("Broth", (0, 0, 0.17), 0.52, 0.06, mats["amber"], col, bevel=0.01),
        _add_torus("Noodle1", (-0.08, -0.06, 0.22), 0.28, 0.065, mats["cheese_warm"], col, rot=(math.radians(10), 0, 0)),
        _add_torus("Noodle2", (0.10, 0.08, 0.24), 0.24, 0.06, mats["cream"], col, rot=(math.radians(-8), math.radians(12), 0)),
        _add_sphere("Egg", (-0.20, 0.14, 0.26), 0.14, mats["cream"], col, scale=(1.1, 0.9, 0.55)),
        _add_sphere("Yolk", (-0.20, 0.14, 0.31), 0.072, mats["sun_gold"], col, scale=(1.0, 1.0, 0.6)),
        _add_cyl("Chop1", (0.18, -0.10, 0.42), 0.032, 1.24, mats["wood_warm"], col, rot=(math.radians(18), math.radians(-58), math.radians(22)), bevel=0.008),
        _add_cyl("Chop2", (0.24, -0.04, 0.48), 0.030, 1.20, mats["amber"], col, rot=(math.radians(16), math.radians(-52), math.radians(18)), bevel=0.008),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(24), math.radians(-4), math.radians(-10)))
    save("p004")

    # p005 pizza_slice
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.40)
    col = sc.collection
    root = bpy.data.objects.new("Pizza", None); col.objects.link(root)
    bm = bmesh.new()
    pts = [Vector((-0.56, 0.36, 0)), Vector((0.56, 0.36, 0)), Vector((0.0, -0.64, 0))]
    v_bot = [bm.verts.new(p + Vector((0, 0, -0.07))) for p in pts]
    v_top = [bm.verts.new(p + Vector((0, 0, 0.08))) for p in pts]
    bm.faces.new(v_bot[::-1]); bm.faces.new(v_top)
    for k in range(3):
        kn = (k + 1) % 3
        bm.faces.new((v_bot[k], v_bot[kn], v_top[kn], v_top[k]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("SliceMesh"); bm.to_mesh(mesh); bm.free()
    slice_obj = bpy.data.objects.new("SliceCheese", mesh); slice_obj.data.materials.append(mats["cheese_warm"])
    _add_bevel(slice_obj, width=0.038, segments=3); _set_smooth(slice_obj); _link_to_col(slice_obj, col)
    crust = _add_cyl("Crust", (0, 0.42, 0.05), 0.14, 1.18, mats["crust_gold"], col, rot=(0, math.pi / 2.0, 0), bevel=0.04)
    p1 = _add_cyl("Pep1", (-0.14, 0.14, 0.095), 0.13, 0.045, mats["coral"], col, bevel=0.015)
    p2 = _add_cyl("Pep2", (0.18, 0.06, 0.095), 0.115, 0.045, mats["coral"], col, bevel=0.015)
    p3 = _add_cyl("Pep3", (-0.01, -0.22, 0.095), 0.105, 0.045, mats["coral"], col, bevel=0.015)
    for o in (slice_obj, crust, p1, p2, p3): _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(38), math.radians(-10), math.radians(-16)))
    save("p005")

    # p006 cake_slice
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    col = sc.collection
    root = bpy.data.objects.new("Cake", None); col.objects.link(root)
    def tri_layer(name, z0, h, mat):
        bm = bmesh.new()
        pts = [Vector((-0.52, -0.36, 0)), Vector((0.56, 0.0, 0)), Vector((-0.52, 0.36, 0))]
        vb = [bm.verts.new(p + Vector((0, 0, z0))) for p in pts]
        vt = [bm.verts.new(p + Vector((0, 0, z0 + h))) for p in pts]
        bm.faces.new(vb[::-1]); bm.faces.new(vt)
        for k in range(3):
            kn = (k + 1) % 3
            bm.faces.new((vb[k], vb[kn], vt[kn], vt[k]))
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        m = bpy.data.meshes.new(name); bm.to_mesh(m); bm.free()
        o = bpy.data.objects.new(name, m); o.data.materials.append(mat)
        _add_bevel(o, width=0.03, segments=3); _set_smooth(o); _link_to_col(o, col)
        return o
    parts = [
        tri_layer("SpongeBot", -0.32, 0.22, mats["crust_gold"]),
        tri_layer("CreamMid", -0.10, 0.14, mats["cream"]),
        tri_layer("SpongeTop", 0.04, 0.22, mats["crust_gold"]),
        tri_layer("IcingTop", 0.26, 0.12, mats["cream"]),
        _add_sphere("Berry", (-0.18, 0.0, 0.48), 0.15, mats["berry"], col, scale=(1.0, 1.0, 1.05)),
        _add_sphere("Whip", (-0.18, 0.0, 0.39), 0.20, mats["cream"], col, scale=(1.0, 1.0, 0.50)),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(16), math.radians(-6), math.radians(-30)))
    save("p006")

    # p007 donut
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.25)
    col = sc.collection
    root = bpy.data.objects.new("Donut", None); col.objects.link(root)
    dough = _add_torus("Dough", (0, 0, -0.02), 0.48, 0.24, mats["crust_gold"], col, maj_seg=44, min_seg=22)
    icing = _add_torus("Icing", (0, 0, 0.05), 0.48, 0.21, mats["coral"], col, maj_seg=44, min_seg=22)
    icing.scale = (1.01, 1.01, 0.90)
    parts = [dough, icing]
    for ang, r, col_k in ((15, 0.48, "sun_gold"), (75, 0.44, "cream"), (135, 0.52, "cyan"), (195, 0.46, "sun_gold"), (255, 0.50, "cream"), (315, 0.44, "cyan")):
        ar = math.radians(ang)
        parts.append(_add_cyl(f"Spr_{ang}", (math.cos(ar) * r, math.sin(ar) * r, 0.235), 0.036, 0.13, mats[col_k], col, rot=(0, math.pi / 2.0, ar + 0.6), bevel=0.015))
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(48), math.radians(-8), math.radians(-12)))
    save("p007")

    # p008 ice_cream
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.45)
    col = sc.collection
    root = bpy.data.objects.new("IceCream", None); col.objects.link(root)
    parts = [
        _add_cone("Cone", (0, 0, -0.24), 0.02, 0.36, 0.96, mats["crust_gold"], col, verts=32, bevel=0.01),
        _add_torus("ConeLip", (0, 0, 0.22), 0.34, 0.055, mats["wood_warm"], col),
        _add_sphere("Scoop", (0, 0, 0.44), 0.40, mats["coral"], col, scale=(1.0, 1.0, 0.96)),
        _add_sphere("Swirl", (0.10, -0.20, 0.40), 0.17, mats["cream"], col),
        _add_sphere("Cherry", (0.0, 0.0, 0.84), 0.11, mats["berry"], col),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-14), 0))
    save("p008")

    # p009 apple
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.25)
    col = sc.collection
    root = bpy.data.objects.new("Apple", None); col.objects.link(root)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=36, v_segments=24, radius=0.56)
    for v in bm.verts:
        r_xy = math.hypot(v.co.x, v.co.y)
        if v.co.z > 0.25:
            v.co.z -= 0.16 * max(0.0, 1.0 - r_xy / 0.34)
        if v.co.z < -0.25:
            v.co.z += 0.10 * max(0.0, 1.0 - r_xy / 0.32)
        if v.co.z < 0.0:
            s = 0.84 + 0.16 * (1.0 + v.co.z / 0.56)
            v.co.x *= s; v.co.y *= s
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    m = bpy.data.meshes.new("AppleMesh"); bm.to_mesh(m); bm.free()
    body = bpy.data.objects.new("AppleBody", m); body.data.materials.append(mats["coral"])
    _set_smooth(body); _link_to_col(body, col)
    stem = _add_cyl("Stem", (0.02, 0, 0.56), 0.045, 0.34, mats["chocolate"], col, rot=(0, math.radians(14), 0), bevel=0.015)
    leaf = _add_sphere("Leaf", (0.24, -0.02, 0.62), 0.22, mats["leaf_teal"], col, scale=(1.2, 0.55, 0.24), rot=(0, math.radians(-22), math.radians(12)))
    for o in (body, stem, leaf): _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-8), 0))
    save("p009")

    # p010 juice_box
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.45)
    col = sc.collection
    root = bpy.data.objects.new("Juice", None); col.objects.link(root)
    parts = [
        _add_box("Carton", (0, 0, -0.06), (0.68, 0.46, 0.94), mats["sun_gold"], col, bevel=0.055),
        _add_box("Stripe", (0, -0.23, -0.04), (0.62, 0.03, 0.24), mats["cream"], col, bevel=0.012),
        _add_sphere("Drop", (0, -0.25, -0.04), 0.12, mats["coral"], col, scale=(0.85, 0.35, 1.0)),
        _add_box("TopFold", (0, 0, 0.42), (0.66, 0.44, 0.10), mats["amber"], col, bevel=0.03),
        _add_cyl("StrawV", (0.14, 0, 0.62), 0.042, 0.42, mats["cyan"], col, bevel=0.01),
        _add_cyl("StrawH", (0.26, 0, 0.80), 0.042, 0.30, mats["cyan"], col, rot=(0, math.radians(66), 0), bevel=0.01),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(6), math.radians(-8), math.radians(-22)))
    save("p010")

    # p013 mouse
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.25)
    col = sc.collection
    root = bpy.data.objects.new("Mouse", None); col.objects.link(root)
    parts = [
        _add_sphere("Shell", (0, 0, 0), 0.56, mats["cream"], col, scale=(0.76, 1.18, 0.56)),
        _add_box("Base", (0, 0, -0.14), (0.80, 1.24, 0.18), mats["slate_teal_deep"], col, bevel=0.08),
        _add_box("Split", (0, -0.32, 0.22), (0.04, 0.46, 0.10), mats["slate_teal_mid"], col, bevel=0.01),
        _add_cyl("Wheel", (0, -0.30, 0.28), 0.10, 0.10, mats["amber"], col, rot=(0, math.pi / 2.0, 0), bevel=0.02),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(28), math.radians(-10), math.radians(-28)))
    save("p013")

    # p017 gear
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.25)
    col = sc.collection
    root = bpy.data.objects.new("Gear", None); col.objects.link(root)
    parts = [
        _add_cyl("Ring", (0, 0, 0), 0.54, 0.24, mats["slate_teal_main"], col, verts=36, rot=(math.pi / 2.0, 0, 0), bevel=0.03),
        _add_cyl("Hub", (0, 0, 0), 0.30, 0.29, mats["metal"], col, verts=32, rot=(math.pi / 2.0, 0, 0), bevel=0.025),
        _add_cyl("Hole", (0, 0, 0), 0.16, 0.32, mats["deep_dark"], col, verts=28, rot=(math.pi / 2.0, 0, 0), bevel=0.015),
    ]
    for k in range(8):
        ang = math.radians(k * 45.0)
        parts.append(_add_box(f"Tooth_{k}", (math.cos(ang) * 0.60, 0, math.sin(ang) * 0.60), (0.24, 0.24, 0.22), mats["slate_teal_main"], col, bevel=0.035, rot=(0, -ang, 0)))
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(10), math.radians(-12), math.radians(-12)))
    save("p017")

    # p018 wrench
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.45)
    col = sc.collection
    root = bpy.data.objects.new("Wrench", None); col.objects.link(root)
    parts = [
        _add_box("Handle", (0, 0, -0.06), (0.22, 0.13, 1.12), mats["metal"], col, bevel=0.045),
        _add_box("Grip", (0, 0, -0.26), (0.26, 0.15, 0.44), mats["slate_teal_main"], col, bevel=0.05),
        _add_cyl("HeadTop", (0, 0, 0.56), 0.30, 0.14, mats["metal"], col, verts=32, rot=(math.pi / 2.0, 0, 0), bevel=0.03),
        _add_box("JawNotch", (0, 0, 0.72), (0.22, 0.20, 0.32), mats["deep_dark"], col, bevel=0.01),
        _add_cyl("HeadBot", (0, 0, -0.62), 0.20, 0.14, mats["metal"], col, verts=28, rot=(math.pi / 2.0, 0, 0), bevel=0.03),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-38), math.radians(-6)))
    save("p018")

    # p019 usb_c
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    col = sc.collection
    root = bpy.data.objects.new("UsbC", None); col.objects.link(root)
    parts = [
        _add_box("Tip", (0, 0, 0.52), (0.34, 0.15, 0.34), mats["metal"], col, bevel=0.055),
        _add_box("TipSlot", (0, -0.08, 0.54), (0.20, 0.04, 0.08), mats["deep_dark"], col, bevel=0.01),
        _add_box("Body", (0, 0, 0.06), (0.48, 0.26, 0.62), mats["cream"], col, bevel=0.075),
        _add_box("Accent", (0, -0.13, 0.06), (0.28, 0.04, 0.14), mats["cyan"], col, bevel=0.018),
        _add_cyl("Strain", (0, 0, -0.34), 0.12, 0.28, mats["slate_teal_main"], col, bevel=0.03),
        _add_cyl("Cable", (0, 0, -0.66), 0.072, 0.44, mats["slate_teal_deep"], col, bevel=0.015),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-32), math.radians(-8)))
    save("p019")

    # p020 toolbox (hero 168x132)
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.55)
    col = sc.collection
    root = bpy.data.objects.new("Toolbox", None); col.objects.link(root)
    parts = [
        _add_box("BaseBox", (0, 0, -0.14), (1.36, 0.80, 0.64), mats["coral"], col, bevel=0.07),
        _add_box("Lid", (0, 0, 0.24), (1.40, 0.84, 0.24), mats["slate_teal_main"], col, bevel=0.06),
        _add_box("LatchL", (-0.36, -0.42, 0.12), (0.14, 0.08, 0.22), mats["metal"], col, bevel=0.02),
        _add_box("LatchR", (0.36, -0.42, 0.12), (0.14, 0.08, 0.22), mats["metal"], col, bevel=0.02),
        _add_box("HandleBar", (0, 0, 0.56), (0.56, 0.12, 0.12), mats["cream"], col, bevel=0.04),
        _add_box("PostL", (-0.24, 0, 0.44), (0.11, 0.12, 0.22), mats["dark_slate"], col, bevel=0.02),
        _add_box("PostR", (0.24, 0, 0.44), (0.11, 0.12, 0.22), mats["dark_slate"], col, bevel=0.02),
        _add_box("Stripe", (0, -0.405, -0.16), (1.16, 0.03, 0.12), mats["cream"], col, bevel=0.01),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-4), math.radians(-22)))
    save("p020")

    # p031 alarm_clock
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.55)
    clk, _, _ = _build_alarm_clock(mats, sc.collection)
    clk.rotation_euler = Euler((math.radians(6), math.radians(-6), math.radians(-12)))
    save("p031")

    # p032 bell
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.45)
    bell, _ = _build_hand_bell(mats, sc.collection)
    bell.location = Vector((0, 0, 0.22))
    bell.rotation_euler = Euler((math.radians(6), math.radians(-16), math.radians(-6)))
    save("p032")

    # p033 calendar (abstract rounded grid bars — ZERO text!)
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    col = sc.collection
    root = bpy.data.objects.new("Cal", None); col.objects.link(root)
    parts = [
        _add_box("Stand", (0, 0.08, -0.04), (1.06, 0.38, 0.94), mats["slate_teal_deep"], col, bevel=0.055),
        _add_box("Page", (0, -0.12, -0.02), (0.98, 0.10, 0.88), mats["cream"], col, bevel=0.04),
        _add_box("Hdr", (0, -0.16, 0.29), (0.98, 0.08, 0.26), mats["coral"], col, bevel=0.035),
        _add_cyl("RingL", (-0.28, -0.14, 0.44), 0.075, 0.18, mats["metal"], col, rot=(0, math.pi / 2.0, 0), bevel=0.02),
        _add_cyl("RingR", (0.28, -0.14, 0.44), 0.075, 0.18, mats["metal"], col, rot=(0, math.pi / 2.0, 0), bevel=0.02),
    ]
    for r in range(3):
        for c in range(3):
            is_hi = (r == 1 and c == 1)
            parts.append(_add_box(f"Dot_{r}_{c}", (-0.24 + c * 0.24, -0.175, 0.04 - r * 0.18), (0.14, 0.03, 0.11), mats["amber" if is_hi else "slate_teal_main"], col, bevel=0.02))
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-4), math.radians(-16)))
    save("p033")

    # p034 hourglass
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.45)
    col = sc.collection
    root = bpy.data.objects.new("Hourglass", None); col.objects.link(root)
    parts = [
        _add_cyl("CapTop", (0, 0, 0.56), 0.42, 0.11, mats["slate_teal_main"], col, bevel=0.03),
        _add_cyl("CapBot", (0, 0, -0.56), 0.42, 0.11, mats["slate_teal_main"], col, bevel=0.03),
        _add_cyl("PostL", (-0.34, 0, 0), 0.042, 1.06, mats["amber"], col, bevel=0.01),
        _add_cyl("PostR", (0.34, 0, 0), 0.042, 1.06, mats["amber"], col, bevel=0.01),
        _add_cone("BulbTop", (0, 0, 0.26), 0.07, 0.30, 0.52, mats["glass_clear"], col, bevel=0.01),
        _add_cone("BulbBot", (0, 0, -0.26), 0.30, 0.07, 0.52, mats["glass_clear"], col, bevel=0.01),
        _add_cone("SandTop", (0, 0, 0.19), 0.05, 0.21, 0.28, mats["sand_amber"], col, bevel=0.01),
        _add_cone("SandBot", (0, 0, -0.37), 0.25, 0.04, 0.28, mats["sand_amber"], col, bevel=0.01),
        _add_cyl("Stream", (0, 0, -0.05), 0.025, 0.38, mats["sand_amber"], col, bevel=0.005),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-10), 0))
    save("p034")

    # p036 clipboard
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.45)
    col = sc.collection
    root = bpy.data.objects.new("Clipboard", None); col.objects.link(root)
    parts = [
        _add_box("Board", (0, 0.02, -0.02), (0.94, 0.10, 1.24), mats["wood_warm"], col, bevel=0.05),
        _add_box("Paper", (0, -0.05, -0.04), (0.78, 0.05, 1.04), mats["cream"], col, bevel=0.025),
        _add_box("ClipBase", (0, -0.09, 0.52), (0.40, 0.10, 0.18), mats["metal"], col, bevel=0.03),
        _add_torus("ClipLoop", (0, -0.08, 0.62), 0.12, 0.035, mats["metal"], col, rot=(math.pi / 2.0, 0, 0)),
    ]
    for r in range(3):
        zc = 0.18 - r * 0.24
        parts.append(_add_box(f"Chk_{r}", (-0.22, -0.085, zc), (0.14, 0.03, 0.12), mats["cyan" if r < 2 else "slate_teal_mid"], col, bevel=0.02))
        parts.append(_add_box(f"Bar_{r}", (0.08, -0.085, zc), (0.36, 0.03, 0.08), mats["slate_teal_main"], col, bevel=0.02))
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-8), math.radians(-12)))
    save("p036")

    # p037 focus_timer
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    col = sc.collection
    root = bpy.data.objects.new("Timer", None); col.objects.link(root)
    parts = [
        _add_cyl("Case", (0, 0, 0), 0.56, 0.26, mats["slate_teal_main"], col, verts=40, rot=(math.pi / 2.0, 0, 0), bevel=0.045),
        _add_cyl("Face", (0, -0.13, 0), 0.46, 0.04, mats["cream"], col, verts=36, rot=(math.pi / 2.0, 0, 0), bevel=0.01),
        _add_cyl("TopKnob", (0, 0, 0.60), 0.11, 0.14, mats["amber"], col, bevel=0.025),
        _add_torus("RingProgress", (0, -0.155, 0), 0.34, 0.065, mats["cyan"], col, rot=(math.pi / 2.0, 0, 0)),
        _add_box("Hand", (0.10, -0.175, 0.10), (0.06, 0.03, 0.28), mats["coral"], col, bevel=0.015, rot=(0, math.radians(-45), 0)),
        _add_sphere("Center", (0, -0.185, 0), 0.07, mats["dark_slate"], col),
    ]
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-6), math.radians(-14)))
    save("p037")

    # p038 hour_clock
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    col = sc.collection
    root = bpy.data.objects.new("HourClock", None); col.objects.link(root)
    parts = [
        _add_cyl("Case", (0, 0, 0), 0.56, 0.24, mats["slate_teal_deep"], col, verts=40, rot=(math.pi / 2.0, 0, 0), bevel=0.04),
        _add_torus("Bezel", (0, -0.11, 0), 0.52, 0.055, mats["cream"], col, rot=(math.pi / 2.0, 0, 0)),
        _add_cyl("Face", (0, -0.115, 0), 0.48, 0.03, mats["sky"], col, verts=36, rot=(math.pi / 2.0, 0, 0), bevel=0.008),
        _add_box("Hour", (-0.11, -0.15, 0.08), (0.068, 0.03, 0.26), mats["dark_slate"], col, bevel=0.015, rot=(0, math.radians(52), 0)),
        _add_box("Min", (0.08, -0.16, 0.14), (0.05, 0.03, 0.36), mats["coral"], col, bevel=0.012, rot=(0, math.radians(-26), 0)),
        _add_sphere("Pin", (0, -0.175, 0), 0.06, mats["amber"], col),
    ]
    for a_deg in (0, 90, 180, 270):
        ar = math.radians(a_deg)
        parts.append(_add_cyl(f"Tick_{a_deg}", (math.sin(ar) * 0.36, -0.14, math.cos(ar) * 0.36), 0.04, 0.03, mats["slate_teal_main"], col, rot=(math.pi / 2.0, 0, 0), bevel=0.006))
    for o in parts: _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(8), math.radians(-6), math.radians(-12)))
    save("p038")


# ---------------------------------------------------------------------------
# Target 2: s09_alarm_wakeup (60 frames @ 20 FPS, 240x240)
# ---------------------------------------------------------------------------
def render_s09_alarm_wakeup(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s09_alarm_wakeup" / "l2_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    sc, mats = _fresh_scene(240, samples, ortho_scale=2.75)
    clk, bells, (h_stem, h_head) = _build_alarm_clock(mats, sc.collection)

    n = 60
    for i in range(n):
        t_ms = 400.0 + i * 50.0  # clip_start = 400 ms
        ring = 700.0 <= t_ms <= 2200.0
        if ring:
            ph = (t_ms - 700.0) * 0.075
            hop = abs(math.sin(ph * 0.5)) * 0.14
            roll = math.radians(10.0 * math.sin(ph))
            hw = math.radians(22.0 * math.sin(ph * 1.4))
            clk.location = Vector((0.03 * math.sin(ph), 0.0, hop))
            clk.rotation_euler = Euler((math.radians(6), math.radians(-4), roll))
            h_stem.rotation_euler = Euler((0, hw, 0))
            h_head.location = Vector((math.sin(hw) * 0.18, 0, 0.72))
            for bi, bl in enumerate(bells):
                bl.scale = (1.0 + 0.08 * math.sin(ph + bi * math.pi), 0.92, 0.72)
        else:
            clk.location = Vector((0, 0, 0))
            clk.rotation_euler = Euler((math.radians(6), math.radians(-6), math.radians(-6)))
            h_stem.rotation_euler = Euler((0, 0, 0))
            h_head.location = Vector((0, 0, 0.72))
            for bl in bells:
                bl.scale = (1.0, 0.92, 0.72)
        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s09_alarm_wakeup ({n} frames)", flush=True)


# ---------------------------------------------------------------------------
# Target 3: m10_notify (22 frames @ 20 FPS, 180x180)
# ---------------------------------------------------------------------------
def render_m10_notify(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "m10_notify" / "l2_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    sc, mats = _fresh_scene(180, samples, ortho_scale=2.55)
    pivot, clap_piv = _build_hand_bell(mats, sc.collection)
    pivot.location = Vector((0, 0, 0.24))

    n = 22
    for i in range(n):
        u = i / max(1, n - 1)
        damp = math.exp(-u * 2.8)
        swing = math.radians(24.0 * math.sin(u * math.pi * 4.5) * damp)
        lag = math.radians(16.0 * math.sin((u - 0.07) * math.pi * 4.5) * damp)
        pivot.rotation_euler = Euler((math.radians(6), swing, math.radians(-4)))
        clap_piv.rotation_euler = Euler((0, lag, 0))
        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] m10_notify ({n} frames)", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--samples", type=int, default=16)
    args = ap.parse_args(argv)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    for t in [x.strip() for x in args.target.split(",")]:
        if t == "props":
            render_props(args.out_dir, max(args.samples, 16))
        elif t == "s09_alarm_wakeup":
            render_s09_alarm_wakeup(args.out_dir, min(args.samples, 12))
        elif t == "m10_notify":
            render_m10_notify(args.out_dir, min(args.samples, 12))
        else:
            raise ValueError(f"Unknown target: {t}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
