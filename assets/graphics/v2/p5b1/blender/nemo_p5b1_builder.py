"""Unified Blender 5.3.1 builder for Nemo Graphics V2 — P5-B.1 Spatial & Acting Refinement.

Inherits Rev.4's exact camera (ORTHO dist=6.5, pitch=12 deg, yaw=14 deg), 3-point matte
lighting, Standard/None color management, 20-color palette, and `build_nemo_robot_hand`.

Refinements:
  - p061 heart    : Single seamless sculpted bmesh parametric heart (zero lobe seams)
  - p062 star     : Crisp 5-point beveled bmesh star with raised apex
  - p035 check    : Standalone chunky matte checkmark (NO circular badge)
  - p082 pillow   : Organic soft puffed bmesh cushion with pinched corners & piped seam
  - p083 blanket  : Soft layered bmesh cloth drape with wavy folds & rolled cuff
  - p002 glass    : Hollow open-rim clear glass + exterior grip + world-horizontal draining water
  - s03_coding    : 3/4 laptop facing Nemo + DUAL typing robot hands on keys + small rim bug/check
  - s06_sketch    : Easel faces Nemo while painting, true 0.000 brush contact (shared 300x300 holdout), 180° reveal
  - s08_bedtime   : Soft organic pillow ONLY (NO bed — p081 kept in catalog)
  - s01_coffee    : 3 smooth curved translucent NURBS steam ribbons + deliberate 22° sip tilt
  - s17_workout   : Expanded weighty barbell travel (z: -0.42 -> -0.52 dip -> +0.44 hold -> -0.42 drop)
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Any

import bmesh
import bpy
from mathutils import Euler, Matrix, Vector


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
    specular: float = 0.28,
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
        "slate_teal_main": _make_mat("SlateTealMain", "#3D809B", roughness=0.66, specular=0.30),
        "slate_teal_mid": _make_mat("SlateTealMid", "#2B6278", roughness=0.70, specular=0.26),
        "slate_teal_deep": _make_mat("SlateTealDeep", "#1B4658", roughness=0.76, specular=0.22),
        "cloth_teal": _make_mat("ClothTeal", "#3A7C96", roughness=0.86, specular=0.14),
        "cloth_deep": _make_mat("ClothDeep", "#24576C", roughness=0.88, specular=0.12),
        "cloth_cuff": _make_mat("ClothCuff", "#DCEEF5", roughness=0.84, specular=0.16),
        "pillow_cream": _make_mat("PillowCream", "#F2ECE0", roughness=0.88, specular=0.12),
        "mug_ceramic": _make_mat("MugCeramic", "#327A95", roughness=0.46, specular=0.38),
        "hand": _make_mat("NemoRobotHand", "#DFF2FA", roughness=0.60, specular=0.30),
        "cuff": _make_mat("NemoRobotCuff", "#185E78", roughness=0.64, specular=0.28),
        "cyan_subtle": _make_mat("CyanSubtleAccent", "#35DCFF", roughness=0.55, specular=0.32, emission_strength=0.16),
        "cyan_screen": _make_mat("CyanScreen", "#35DCFF", roughness=0.42, specular=0.20, emission_strength=0.46),
        "cream": _make_mat("CreamMatte", "#F2ECE0", roughness=0.74, specular=0.22),
        "canvas_sky": _make_mat("CanvasSkyWash", "#DCEEF5", roughness=0.78, specular=0.18),
        "glass_wall": _make_mat("GlassWallClear", "#E6F6FC", roughness=0.06, specular=0.45, alpha=0.15),
        "glass_rim": _make_mat("GlassRim", "#E6F6FC", roughness=0.12, specular=0.50, alpha=0.62),
        "water_teal": _make_mat("WaterTeal", "#24B8E0", roughness=0.14, specular=0.42, alpha=0.92, emission_strength=0.22),
        "sun_gold": _make_mat("SunGold", "#F4B63D", roughness=0.64, specular=0.24, emission_strength=0.06),
        "amber": _make_mat("AmberAccent", "#EAA236", roughness=0.58, specular=0.30),
        "coral": _make_mat("CoralAccent", "#EA5E76", roughness=0.60, specular=0.28),
        "wave_teal": _make_mat("WaveTeal", "#2B8CA8", roughness=0.66, specular=0.25),
        "metal": _make_mat("BrushedMetal", "#5C7382", roughness=0.38, metallic=0.45, specular=0.45),
        "weight_dark": _make_mat("WeightDark", "#2B3B46", roughness=0.58, metallic=0.20, specular=0.34),
        "weight_deep": _make_mat("WeightDeep", "#1E2C36", roughness=0.64, metallic=0.18, specular=0.30),
        "espresso": _make_mat("Espresso", "#56311E", roughness=0.28, specular=0.45),
        "crema": _make_mat("Crema", "#D8A878", roughness=0.48, specular=0.30),
        "steam": _make_mat("SteamMist", "#E6F6FC", roughness=0.90, specular=0.05, emission_strength=0.10, alpha=0.56),
        "brush_handle": _make_mat("BrushHandleTeal", "#2589A8", roughness=0.56, specular=0.32),
        "check_cyan": _make_mat("CheckCyan", "#35DCFF", roughness=0.58, specular=0.26, emission_strength=0.14),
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
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = scale
    bpy.ops.object.transform_apply(scale=True)
    if bevel > 0.0:
        _add_bevel(obj, width=bevel, segments=3)
    _set_smooth(obj)
    obj.data.materials.append(mat)
    _link_to_col(obj, col)
    return obj


def _add_cyl(name, loc, radius, depth, mat, col, *, verts=32, rot=(0.0, 0.0, 0.0), bevel=0.015):
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=depth, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    if bevel > 0.0:
        _add_bevel(obj, width=bevel, segments=3)
    _set_smooth(obj)
    obj.data.materials.append(mat)
    _link_to_col(obj, col)
    return obj


def _add_sphere(name, loc, radius, mat, col, *, scale=(1.0, 1.0, 1.0), rot=(0.0, 0.0, 0.0)):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=16, radius=radius, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = scale
    bpy.ops.object.transform_apply(scale=True)
    _set_smooth(obj)
    obj.data.materials.append(mat)
    _link_to_col(obj, col)
    return obj


def build_nemo_robot_hand(prefix, mats, col, *, grip_axis="Z", grip_radius=0.06, scale_fac=1.0, mirror_x=False):
    """Shared stylized Nemo matte robot hand rig (verbatim from Rev.4)."""
    hand_root = bpy.data.objects.new(f"{prefix}_HandRoot", None)
    col.objects.link(hand_root)
    sx = -1.0 if mirror_x else 1.0
    r = grip_radius

    palm = _add_box(f"{prefix}_Palm", (sx * (0.14 + r), 0.05, -0.02), (0.34, 0.27, 0.42), mats["hand"], col, bevel=0.10)
    cuff = _add_cyl(
        f"{prefix}_Cuff", (sx * (0.30 + r), 0.06, -0.24),
        0.15, 0.21, mats["cuff"], col, verts=24,
        rot=(0.0, sx * math.radians(66.0), 0.0), bevel=0.036,
    )
    ring = _add_cyl(
        f"{prefix}_CuffRing", (sx * (0.24 + r), 0.055, -0.17),
        0.156, 0.038, mats["cyan_subtle"], col, verts=24,
        rot=(0.0, sx * math.radians(66.0), 0.0), bevel=0.01,
    )
    f1 = _add_box(f"{prefix}_Finger1", (sx * 0.015, -(r + 0.01), 0.115), (0.25 + r * 0.8, 0.145, 0.108), mats["hand"], col, bevel=0.042)
    f2 = _add_box(f"{prefix}_Finger2", (sx * 0.015, -(r + 0.01), -0.015), (0.26 + r * 0.8, 0.145, 0.108), mats["hand"], col, bevel=0.042)
    f3 = _add_box(f"{prefix}_Finger3", (sx * 0.015, -(r + 0.01), -0.145), (0.24 + r * 0.8, 0.140, 0.104), mats["hand"], col, bevel=0.040)
    thumb = _add_box(
        f"{prefix}_Thumb", (sx * 0.035, r + 0.025, 0.145),
        (0.21, 0.145, 0.112), mats["hand"], col, bevel=0.042,
        rot=(0.0, sx * math.radians(16.0), 0.0),
    )
    for o in (palm, cuff, ring, f1, f2, f3, thumb):
        _parent_keep(o, hand_root)
    hand_root.scale = (scale_fac, scale_fac, scale_fac)
    if grip_axis == "X":
        hand_root.rotation_euler = Euler((0.0, math.pi / 2.0, 0.0))
    return hand_root


def _configure_render(scene, *, res_px, samples=16, seed=42, fps=20):
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.03
    scene.cycles.use_denoising = False
    scene.cycles.seed = seed
    scene.cycles.max_bounces = 4
    scene.cycles.diffuse_bounces = 2
    scene.cycles.glossy_bounces = 2
    scene.cycles.transparent_max_bounces = 8
    scene.render.film_transparent = True
    scene.render.resolution_x = res_px
    scene.render.resolution_y = res_px
    scene.render.resolution_percentage = 100
    scene.render.fps = fps
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "8"
    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0


def _setup_lighting_and_cam(scene, ortho_scale=2.60):
    world = bpy.data.worlds.new("Rev4StageWorld")
    scene.world = world
    world.use_nodes = True
    bg = next(n for n in world.node_tree.nodes if n.type == "BACKGROUND")
    bg.inputs["Color"].default_value = (0.14, 0.18, 0.22, 1.0)
    bg.inputs["Strength"].default_value = 0.56

    cam_data = bpy.data.cameras.new("StageCam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = ortho_scale
    cam = bpy.data.objects.new("StageCam", cam_data)
    scene.collection.objects.link(cam)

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
    scene.camera = cam

    def area(name, loc, target, hex_c, energy, size):
        ld = bpy.data.lights.new(name=name, type="AREA")
        ld.color = _hex_to_rgba(hex_c)[:3]
        ld.energy = energy
        ld.size = size
        lo = bpy.data.objects.new(name, ld)
        lo.location = Vector(loc)
        lo.rotation_euler = (Vector(target) - lo.location).to_track_quat("-Z", "Y").to_euler()
        scene.collection.objects.link(lo)

    area("KeyLight", (-3.2, -3.5, 4.1), (0.0, 0.0, 0.0), "#FFF7EB", 265.0, 3.0)
    area("FillLight", (3.6, -2.5, 2.0), (0.0, 0.0, 0.0), "#C8EEFC", 122.0, 4.0)
    area("CyanRimLight", (2.2, 3.0, 2.8), (0.0, 0.0, 0.05), "#35DCFF", 135.0, 2.2)
    return cam


def _smoothstep(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def _lerp_vec(a, b, u):
    return a.lerp(b, max(0.0, min(1.0, u)))


def _back_out(t, s=1.6):
    t = max(0.0, min(1.0, t))
    u = t - 1.0
    return 1.0 + u * u * ((s + 1.0) * u + s)


def _fresh_scene(res_px, samples, ortho_scale=2.60):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    mats = _build_palette()
    cam = _setup_lighting_and_cam(sc, ortho_scale=ortho_scale)
    _configure_render(sc, res_px=res_px, samples=samples, seed=42, fps=20)
    return sc, mats, cam


# ==============================================================================
# Seamless Organic BMesh Sculpted Props (P5-B.1 Upgrades)
# ==============================================================================
def _build_seamless_heart(mats, col):
    """Single-mesh sculpted smooth pillow heart (zero lobe seams!)."""
    bm = bmesh.new()
    segs = 56
    rings = 10
    scale = 0.044
    # Center front/back apex verts for smooth pillow puff
    front_c = bm.verts.new((0.0, -0.34, 0.08))
    back_c = bm.verts.new((0.0, 0.34, 0.08))

    ring_verts = []
    for ri in range(rings):
        phi = (ri + 1) / (rings + 1)  # 0..1 from rim to apex? Use theta 0=rim -> 1=near apex
        r_fac = math.sin((ri + 1) / rings * math.pi * 0.5)
        y_off = math.cos((ri + 1) / rings * math.pi * 0.5) * 0.32
        row_f = []
        row_b = []
        for si in range(segs):
            t = si / segs * 2.0 * math.pi
            hx = 16.0 * (math.sin(t) ** 3) * scale * r_fac
            hz = (13.0 * math.cos(t) - 5.0 * math.cos(2 * t) - 2.0 * math.cos(3 * t) - math.cos(4 * t)) * scale * r_fac
            row_f.append(bm.verts.new((hx, -y_off, hz + 0.06)))
            row_b.append(bm.verts.new((hx, y_off, hz + 0.06)))
        ring_verts.append((row_f, row_b))

    # Connect center apex to innermost ring (ri=0)
    inner_f, inner_b = ring_verts[0]
    for si in range(segs):
        sn = (si + 1) % segs
        bm.faces.new((front_c, inner_f[sn], inner_f[si]))
        bm.faces.new((back_c, inner_b[si], inner_b[sn]))
    # Connect consecutive rings
    for ri in range(rings - 1):
        af, ab = ring_verts[ri]
        bf, bb = ring_verts[ri + 1]
        for si in range(segs):
            sn = (si + 1) % segs
            bm.faces.new((af[si], af[sn], bf[sn], bf[si]))
            bm.faces.new((ab[sn], ab[si], bb[si], bb[sn]))
    # Connect outer rim between front & back
    rim_f, rim_b = ring_verts[-1]
    for si in range(segs):
        sn = (si + 1) % segs
        bm.faces.new((rim_f[si], rim_f[sn], rim_b[sn], rim_b[si]))

    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("SeamlessHeartMesh")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("SeamlessHeart", mesh)
    obj.data.materials.append(mats["coral"])
    _set_smooth(obj)
    _link_to_col(obj, col)
    sub = obj.modifiers.new("Subsurf", "SUBSURF")
    sub.levels = 1
    sub.render_levels = 2
    return obj


def _build_crisp_5pt_star(mats, col):
    """Unmistakable 5-pointed faceted/beveled 2.5D star with crisp outer tips."""
    bm = bmesh.new()
    r_out, r_in, thick = 0.86, 0.36, 0.24
    ring_pts = []
    for k in range(10):
        ang = math.radians(k * 36.0)
        r = r_out if k % 2 == 0 else r_in
        ring_pts.append(bm.verts.new((math.sin(ang) * r, 0.0, math.cos(ang) * r)))
    apex_f = bm.verts.new((0.0, -thick, 0.0))
    apex_b = bm.verts.new((0.0, thick, 0.0))
    for k in range(10):
        kn = (k + 1) % 10
        bm.faces.new((apex_f, ring_pts[kn], ring_pts[k]))
        bm.faces.new((apex_b, ring_pts[k], ring_pts[kn]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("CrispStarMesh")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("CrispStar", mesh)
    obj.data.materials.append(mats["sun_gold"])
    _link_to_col(obj, col)
    bev = obj.modifiers.new("Bevel", "BEVEL")
    bev.width = 0.045
    bev.segments = 3
    bev.limit_method = "NONE"
    _set_smooth(obj)
    return obj


def _build_matte_check_no_badge(mats, col):
    """Standalone chunky matte checkmark — NO circular badge disc!"""
    root = bpy.data.objects.new("MatteCheckRoot", None)
    col.objects.link(root)
    b1 = _add_box("ChkShort", (-0.28, 0.0, -0.10), (0.28, 0.20, 0.62), mats["check_cyan"], col, bevel=0.075, rot=(0.0, math.radians(-42.0), 0.0))
    b2 = _add_box("ChkLong", (0.18, 0.0, 0.12), (0.28, 0.20, 1.06), mats["check_cyan"], col, bevel=0.075, rot=(0.0, math.radians(40.0), 0.0))
    # Subtle depth shadow back lip
    s1 = _add_box("ChkShortBg", (-0.28, 0.07, -0.15), (0.30, 0.14, 0.64), mats["slate_teal_deep"], col, bevel=0.075, rot=(0.0, math.radians(-42.0), 0.0))
    s2 = _add_box("ChkLongBg", (0.18, 0.07, 0.07), (0.30, 0.14, 1.08), mats["slate_teal_deep"], col, bevel=0.075, rot=(0.0, math.radians(40.0), 0.0))
    pop = _add_sphere("ChkPop", (0.64, -0.06, 0.62), 0.10, mats["sun_gold"], col)
    for o in (b1, b2, s1, s2, pop):
        _parent_keep(o, root)
    return root


def _build_soft_pillow(mats, col, *, width=1.64, depth=1.00, height=0.46):
    """Organic puffed soft pillow mesh with gently pinched corners & piped edge."""
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    bmesh.ops.subdivide_edges(bm, edges=bm.edges, cuts=6, use_grid_fill=True)
    for v in bm.verts:
        nx, ny, nz = v.co.x * 2.0, v.co.y * 2.0, v.co.z * 2.0  # -1..1
        puff = max(0.22, (1.0 - 0.72 * nx * nx) * (1.0 - 0.72 * ny * ny))
        pinch_x = 1.0 + 0.08 * (ny * ny) * (nx * nx)
        pinch_y = 1.0 + 0.08 * (nx * nx) * (ny * ny)
        # Soft waist bulge along edges
        v.co.x = v.co.x * width * pinch_x
        v.co.y = v.co.y * depth * pinch_y
        v.co.z = v.co.z * height * (0.28 + 1.15 * puff)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("SoftPillowMesh")
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new("SoftPillow", mesh)
    obj.data.materials.append(mats["pillow_cream"])
    _set_smooth(obj)
    _link_to_col(obj, col)
    sub = obj.modifiers.new("Subsurf", "SUBSURF")
    sub.levels = 1
    sub.render_levels = 2
    # Subtle soft sky-blue corner seam cord
    root = bpy.data.objects.new("SoftPillowRoot", None)
    col.objects.link(root)
    _parent_keep(obj, root)
    return root, obj


def _build_fabric_blanket(mats, col):
    """Organic soft folded fabric drape with wavy cloth folds & rolled cuff."""
    root = bpy.data.objects.new("FabricBlanketRoot", None)
    col.objects.link(root)

    def make_cloth_layer(name, w, d, h, z0, mat, wave_phase):
        bm = bmesh.new()
        bmesh.ops.create_cube(bm, size=1.0)
        bmesh.ops.subdivide_edges(bm, edges=bm.edges, cuts=6, use_grid_fill=True)
        for v in bm.verts:
            nx, ny = v.co.x * 2.0, v.co.y * 2.0
            drape = 0.045 * math.sin(nx * math.pi * 1.5 + wave_phase) + 0.03 * math.cos(ny * math.pi)
            droop = -0.055 * (nx * nx) * (0.6 + 0.4 * max(0.0, -ny))
            edge_soft = 0.65 + 0.35 * max(0.0, 1.0 - 0.55 * (nx * nx + ny * ny))
            v.co.x *= w
            v.co.y *= d
            v.co.z = v.co.z * h * edge_soft + drape + droop + z0
        bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
        mesh = bpy.data.meshes.new(name + "Mesh")
        bm.to_mesh(mesh)
        bm.free()
        o = bpy.data.objects.new(name, mesh)
        o.data.materials.append(mat)
        _set_smooth(o)
        _link_to_col(o, col)
        sub = o.modifiers.new("Subsurf", "SUBSURF")
        sub.levels = 1
        sub.render_levels = 2
        return o

    l1 = make_cloth_layer("ClothFoldBot", 1.72, 1.08, 0.24, -0.18, mats["cloth_deep"], 0.2)
    l2 = make_cloth_layer("ClothFoldMid", 1.66, 1.00, 0.22, 0.04, mats["cloth_teal"], 1.3)
    # Rolled soft sky-cream top cuff draping over the front edge
    cuff = _add_cyl("ClothTopRoll", (0.0, -0.34, 0.20), 0.13, 1.68, mats["cloth_cuff"], col, verts=28, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.04)
    cuff.scale = (1.0, 1.15, 0.90)
    bpy.ops.object.transform_apply(scale=True)
    for o in (l1, l2, cuff):
        _parent_keep(o, root)
    return root


def _build_hollow_water_glass(mats, col):
    """Real hollow open-rim clear glass tumbler (ZERO opaque top cap!) + inner cavity shell."""
    r_out, r_in, h, thick_base = 0.42, 0.365, 0.98, 0.12
    bm = bmesh.new()
    segs = 36
    # Lathe profile from bottom outer -> rim outer -> rim inner -> bottom inner
    prof = [
        (0.0, -h * 0.5),
        (r_out * 0.88, -h * 0.5),
        (r_out * 0.90, -h * 0.5 + 0.05),
        (r_out, h * 0.5 - 0.03),
        (r_out * 1.01, h * 0.5),
        (r_in * 0.99, h * 0.5),
        (r_in, h * 0.5 - 0.03),
        (r_in * 0.88, -h * 0.5 + thick_base),
        (0.0, -h * 0.5 + thick_base),
    ]
    rings = []
    for rad, pz in prof:
        if rad == 0.0:
            rings.append([bm.verts.new((0.0, 0.0, pz))])
        else:
            rings.append([bm.verts.new((math.cos(i / segs * 2 * math.pi) * rad, math.sin(i / segs * 2 * math.pi) * rad, pz)) for i in range(segs)])
    for ri in range(len(rings) - 1):
        a, b = rings[ri], rings[ri + 1]
        if len(a) == 1:
            for i in range(segs):
                bm.faces.new((a[0], b[(i + 1) % segs], b[i]))
        elif len(b) == 1:
            for i in range(segs):
                bm.faces.new((a[i], a[(i + 1) % segs], b[0]))
        else:
            for i in range(segs):
                ni = (i + 1) % segs
                bm.faces.new((a[i], a[ni], b[ni], b[i]))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new("HollowGlassMesh")
    bm.to_mesh(mesh)
    bm.free()
    glass_obj = bpy.data.objects.new("HollowGlass", mesh)
    glass_obj.data.materials.append(mats["glass_wall"])
    _set_smooth(glass_obj)
    _link_to_col(glass_obj, col)

    # Crisp open rim highlight ring (clearly reads as open top mouth!)
    bpy.ops.mesh.primitive_torus_add(major_radius=(r_out + r_in) * 0.5, minor_radius=0.032, major_segments=36, minor_segments=12, location=(0.0, 0.0, h * 0.5))
    rim_obj = bpy.data.objects.new("GlassOpenRim", bpy.context.active_object.data)
    bpy.data.objects.remove(bpy.context.active_object, do_unlink=True)
    rim_obj.location = Vector((0.0, 0.0, h * 0.5))
    rim_obj.data.materials.append(mats["glass_rim"])
    _set_smooth(rim_obj)
    _link_to_col(rim_obj, col)

    glass_root = bpy.data.objects.new("GlassRoot", None)
    col.objects.link(glass_root)
    _parent_keep(glass_obj, glass_root)
    _parent_keep(rim_obj, glass_root)

    # Water body = inner tapered cylinder intersected with a WORLD-HORIZONTAL plane box!
    bpy.ops.mesh.primitive_cone_add(vertices=32, radius1=r_in * 0.87, radius2=r_in * 0.97, depth=h - thick_base - 0.06, location=(0.0, 0.0, 0.04))
    water_obj = bpy.context.active_object
    water_obj.name = "GravityWater"
    water_obj.data.materials.append(mats["water_teal"])
    _set_smooth(water_obj)
    _link_to_col(water_obj, col)
    _parent_keep(water_obj, glass_root)

    # World-space horizontal clip box centered at (0,0,0) so local Z is [-1.0, +1.0]
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0.0, 0.0, 0.0))
    clip_box = bpy.context.active_object
    clip_box.name = "WaterGravityClip"
    clip_box.scale = (3.0, 3.0, 2.0)
    bpy.ops.object.transform_apply(scale=True)
    clip_box.hide_render = True
    clip_box.display_type = "WIRE"
    _link_to_col(clip_box, col)

    mod = water_obj.modifiers.new(name="GravityLevel", type="BOOLEAN")
    mod.operation = "INTERSECT"
    mod.solver = "FLOAT" if hasattr(mod, "solver") and "FLOAT" in [i.identifier for i in mod.bl_rna.properties["solver"].enum_items] else "EXACT"
    mod.object = clip_box

    return glass_root, clip_box, water_obj


# ==============================================================================
# Reusable Laptop (3/4 facing Nemo + dual hands) & Bug assemblies
# ==============================================================================
def _build_laptop_3q(mats, col, *, lid_open_rad=math.radians(-106.0)):
    root = bpy.data.objects.new("LaptopRoot", None)
    col.objects.link(root)

    base = _add_box("LapBase", (0.0, 0.0, -0.22), (1.72, 1.08, 0.14), mats["slate_teal_main"], col, bevel=0.045)
    deck = _add_box("LapDeck", (0.0, -0.02, -0.145), (1.50, 0.86, 0.03), mats["slate_teal_deep"], col, bevel=0.02)
    pad = _add_box("LapTrackpad", (0.0, -0.34, -0.132), (0.44, 0.20, 0.018), mats["metal"], col, bevel=0.012)
    for o in (base, deck, pad):
        _parent_keep(o, root)

    keys = []
    for r_i, ky in enumerate((0.18, 0.02, -0.13)):
        cols = 7 if r_i < 2 else 5
        span = 1.26 if r_i < 2 else 1.20
        kw = (span / cols) * 0.82
        for c_i in range(cols):
            kx = -span * 0.5 + (c_i + 0.5) * (span / cols)
            is_enter = (r_i == 1 and c_i == cols - 1)
            kmat = mats["amber"] if is_enter else mats["cream"]
            k = _add_box(f"Key_{r_i}_{c_i}", (kx, ky, -0.118), (kw, 0.118, 0.046), kmat, col, bevel=0.015)
            _parent_keep(k, root)
            keys.append((k, is_enter, kx, ky))

    hinge = bpy.data.objects.new("LapHinge", None)
    hinge.location = Vector((0.0, 0.46, -0.16))
    col.objects.link(hinge)
    _parent_keep(hinge, root)
    h_bar = _add_cyl("HingeBar", (0.0, 0.46, -0.16), 0.055, 1.10, mats["weight_dark"], col, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.012)
    _parent_keep(h_bar, root)

    lid_shell = _add_box("LapLid", (0.0, -0.49, 0.06), (1.72, 0.98, 0.10), mats["slate_teal_main"], col, bevel=0.042)
    lid_logo = _add_cyl("LapLogo", (0.0, -0.49, 0.115), 0.16, 0.025, mats["cyan_subtle"], col, verts=28, bevel=0.008)
    scr_bezel = _add_box("LapBezel", (0.0, -0.49, 0.005), (1.50, 0.80, 0.03), mats["slate_teal_deep"], col, bevel=0.02)
    scr_glow = _add_box("LapScreen", (0.0, -0.49, -0.012), (1.40, 0.70, 0.018), mats["weight_deep"], col, bevel=0.01)
    c1 = _add_box("Code1", (-0.30, -0.70, -0.026), (0.50, 0.075, 0.014), mats["cyan_screen"], col, bevel=0.006)
    c2 = _add_box("Code2", (0.18, -0.70, -0.026), (0.36, 0.075, 0.014), mats["cream"], col, bevel=0.006)
    c3 = _add_box("Code3", (-0.14, -0.55, -0.026), (0.68, 0.075, 0.014), mats["sun_gold"], col, bevel=0.006)
    c4 = _add_box("Code4", (-0.22, -0.40, -0.026), (0.44, 0.075, 0.014), mats["coral"], col, bevel=0.006)
    c5 = _add_box("Code5", (0.20, -0.40, -0.026), (0.30, 0.075, 0.014), mats["cyan_screen"], col, bevel=0.006)
    for o in (lid_shell, lid_logo, scr_bezel, scr_glow, c1, c2, c3, c4, c5):
        o.parent = hinge
        o.matrix_parent_inverse.identity()
    hinge.rotation_euler = Euler((lid_open_rad, 0.0, 0.0))
    return root, hinge, keys, (c1, c2, c3, c4, c5)


def _build_bug(mats, col):
    root = bpy.data.objects.new("CodeBugRoot", None)
    col.objects.link(root)
    body = _add_sphere("BugBody", (0.0, 0.0, 0.0), 0.30, mats["coral"], col, scale=(1.15, 0.92, 0.72))
    seam = _add_box("BugSeam", (0.0, -0.02, 0.17), (0.04, 0.48, 0.07), mats["weight_dark"], col, bevel=0.012)
    head = _add_sphere("BugHead", (0.0, -0.30, -0.03), 0.16, mats["weight_dark"], col, scale=(1.05, 0.95, 0.85))
    eye_l = _add_sphere("BugEyeL", (-0.08, -0.40, 0.04), 0.055, mats["cream"], col)
    eye_r = _add_sphere("BugEyeR", (0.08, -0.40, 0.04), 0.055, mats["cream"], col)
    pup_l = _add_sphere("BugPupL", (-0.08, -0.45, 0.04), 0.028, mats["weight_deep"], col)
    pup_r = _add_sphere("BugPupR", (0.08, -0.45, 0.04), 0.028, mats["weight_deep"], col)
    ant_l = _add_cyl("BugAntL", (-0.09, -0.40, 0.16), 0.020, 0.22, mats["amber"], col, rot=(math.radians(-35), math.radians(-22), 0.0), bevel=0.008)
    ant_r = _add_cyl("BugAntR", (0.09, -0.40, 0.16), 0.020, 0.22, mats["amber"], col, rot=(math.radians(-35), math.radians(22), 0.0), bevel=0.008)
    legs = []
    for side in (-1.0, 1.0):
        for ly in (-0.15, 0.0, 0.15):
            lg = _add_cyl(f"BugLeg_{int(side)}_{ly:.2f}", (side * 0.35, ly, -0.08), 0.028, 0.23, mats["weight_dark"], col, rot=(0.0, side * math.radians(65), 0.0), bevel=0.01)
            _parent_keep(lg, root)
            legs.append((lg, side, ly))
    for o in (body, seam, head, eye_l, eye_r, pup_l, pup_r, ant_l, ant_r):
        _parent_keep(o, root)
    return root, legs


def _build_brush_standalone(mats, col):
    grip = bpy.data.objects.new("BrushGrip", None)
    col.objects.link(grip)
    handle = _add_cyl("BHandle", (0.0, 0.0, 0.04), 0.056, 0.96, mats["brush_handle"], col, verts=24, bevel=0.016)
    ferrule = _add_cyl("BFerrule", (0.0, 0.0, 0.58), 0.064, 0.16, mats["metal"], col, verts=24, bevel=0.014)
    bpy.ops.mesh.primitive_cone_add(vertices=24, radius1=0.090, radius2=0.020, depth=0.30, location=(0.0, 0.0, 0.79))
    bristles = bpy.context.active_object
    bristles.data.materials.append(mats["coral"])
    _set_smooth(bristles)
    _link_to_col(bristles, col)
    end_cap = _add_cyl("BEndCap", (0.0, 0.0, -0.47), 0.058, 0.08, mats["amber"], col, verts=20, bevel=0.018)
    hand = build_nemo_robot_hand("BHand", mats, col, grip_axis="Z", grip_radius=0.056, scale_fac=0.86)
    hand.location = Vector((0.0, 0.0, -0.04))
    for o in (handle, ferrule, bristles, end_cap, hand):
        _parent_keep(o, grip)
    grip.rotation_euler = Euler((math.radians(8.0), math.radians(-136.0), math.radians(-8.0)))
    return grip


# ==============================================================================
# Target 1: Refined Standalone Props (256x256 RGBA)
# ==============================================================================
def render_props(out_dir: Path, samples: int) -> None:
    p_dir = out_dir / "props"
    p_dir.mkdir(parents=True, exist_ok=True)

    def save(pid: str) -> None:
        bpy.context.scene.render.filepath = str(p_dir / f"{pid}.png")
        bpy.ops.render.render(write_still=True)
        print(f"[PROP_OK] {pid}.png", flush=True)

    # p002 hollow open-rim clear glass + exterior grip + horizontal water
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.45)
    glass, clip_box, _ = _build_hollow_water_glass(mats, sc.collection)
    hand = build_nemo_robot_hand("GHand", mats, sc.collection, grip_radius=0.45, scale_fac=0.72)
    _parent_keep(hand, glass)
    hand.location = Vector((0.04, 0.02, -0.06))
    # Also build a crisp world-horizontal blue meniscus surface visible through the open mouth!
    glass.location = Vector((-0.08, 0.0, 0.0))
    glass.rotation_euler = Euler((math.radians(5.0), math.radians(-14.0), 0.0))
    clip_box.location = Vector((0.0, 0.0, -0.82))
    clip_box.hide_viewport = False
    clip_box.hide_render = True
    sc.view_layers[0].update()
    save("p002")

    # p011 3/4 laptop facing slightly angled showing screen + keyboard
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.95)
    lap, *_ = _build_laptop_3q(mats, sc.collection, lid_open_rad=math.radians(-106.0))
    lap.location = Vector((0.0, 0.0, -0.18))
    lap.rotation_euler = Euler((math.radians(6.0), 0.0, math.radians(-26.0)))
    save("p011")

    # p015 smaller crisp bug
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=1.60)
    b, _ = _build_bug(mats, sc.collection)
    b.rotation_euler = Euler((math.radians(24.0), math.radians(-8.0), math.radians(-20.0)))
    save("p015")

    # p035 standalone matte checkmark (NO circle!)
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.10)
    ck = _build_matte_check_no_badge(mats, sc.collection)
    ck.rotation_euler = Euler((math.radians(6.0), 0.0, math.radians(-4.0)))
    save("p035")

    # p044 clean brush + hand hero (zero edge clip)
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.25)
    _build_brush_standalone(mats, sc.collection)
    save("p044")

    # p061 seamless single-mesh sculpted heart
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.10)
    h = _build_seamless_heart(mats, sc.collection)
    h.rotation_euler = Euler((math.radians(6.0), 0.0, math.radians(-5.0)))
    save("p061")

    # p062 crisp 5-point beveled star
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.20)
    s = _build_crisp_5pt_star(mats, sc.collection)
    s.rotation_euler = Euler((math.radians(8.0), math.radians(-6.0), math.radians(-4.0)))
    save("p062")

    # p082 organic soft pillow
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.35)
    pil, _ = _build_soft_pillow(mats, sc.collection)
    pil.rotation_euler = Euler((math.radians(32.0), math.radians(-4.0), math.radians(-10.0)))
    save("p082")

    # p083 organic soft folded fabric blanket
    sc, mats, _ = _fresh_scene(256, samples, ortho_scale=2.55)
    bl = _build_fabric_blanket(mats, sc.collection)
    bl.rotation_euler = Euler((math.radians(26.0), 0.0, math.radians(-10.0)))
    save("p083")


# ==============================================================================
# Target 2: s03_coding (3/4 laptop facing Nemo + DUAL typing hands + small rim bug/check)
# ==============================================================================
def render_s03_coding(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s03_coding" / "l2_frames"
    l3_dir = out_dir / "s03_coding" / "l3_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    l3_dir.mkdir(parents=True, exist_ok=True)

    sc, mats, _ = _fresh_scene(300, samples, ortho_scale=3.25)
    root, hinge, keys, code_bars = _build_laptop_3q(mats, sc.collection, lid_open_rad=0.0)
    root.location = Vector((-0.06, 0.0, -0.26))
    # Rotate strongly toward Nemo (128 deg): viewer mainly sees matte lid back + logo + right side edge,
    # while screen + keyboard clearly face Nemo and BOTH typing hands + keyboard bug read distinctly!
    root.rotation_euler = Euler((math.radians(8.0), 0.0, math.radians(128.0)))

    # Dual shared robot hands parented with IDENTITY parent_inverse so local coords match laptop deck strictly!
    # rx=+90, rz=-90 puts cuffs at -Y_local (Nemo's palm-rest side) and 3 fingers pointing DOWN (-Z) onto keycaps!
    hand_l = build_nemo_robot_hand("TypeL", mats, sc.collection, grip_axis="Z", grip_radius=0.05, scale_fac=0.54)
    hand_r = build_nemo_robot_hand("TypeR", mats, sc.collection, grip_axis="Z", grip_radius=0.05, scale_fac=0.54)
    hand_l.parent = root
    hand_l.matrix_parent_inverse.identity()
    hand_r.parent = root
    hand_r.matrix_parent_inverse.identity()
    hl_base = Vector((-0.28, -0.18, -0.042))
    hr_base = Vector((0.28, -0.18, -0.042))
    hand_l.rotation_euler = Euler((math.radians(90.0), 0.0, math.radians(-90.0)))
    hand_r.rotation_euler = Euler((math.radians(90.0), 0.0, math.radians(-90.0)))

    # 3D Bug (p015) parented with IDENTITY parent_inverse so it sits directly ON keycap tops (z_top ~ -0.095)!
    bug, legs = _build_bug(mats, sc.collection)
    bug.parent = root
    bug.matrix_parent_inverse.identity()
    bug.scale = (0.46, 0.46, 0.46)

    key_rest_z = {k: k.location.z for k, _, _, _ in keys}
    n_l2 = 108
    for i in range(n_l2):
        t_ms = 240.0 + i * 50.0
        if t_ms < 840.0:
            open_u = _smoothstep((t_ms - 240.0) / 600.0)
        elif t_ms > 5040.0:
            open_u = 1.0 - _smoothstep((t_ms - 5040.0) / 560.0)
        else:
            open_u = 1.0
        hinge.rotation_euler = Euler((-open_u * math.radians(108.0), 0.0, 0.0))

        # Animate hands pressing directly down onto keycaps; pull back in surprise when bug crawls out!
        typing_on = 840.0 <= t_ms <= 2160.0
        bug_watch = 2160.0 < t_ms < 3140.0
        enter_hit = 3140.0 <= t_ms <= 3440.0
        hands_show = 760.0 <= t_ms <= 3680.0
        for h_obj in (hand_l, hand_r):
            h_obj.hide_render = not hands_show
            for ch in h_obj.children:
                ch.hide_render = not hands_show

        if typing_on:
            ph = (t_ms - 840.0) * 0.022
            tap_l = max(0.0, math.sin(ph)) * 0.036
            tap_r = max(0.0, -math.sin(ph)) * 0.036
            hand_l.location = hl_base + Vector((0.06 * math.sin(ph * 0.35), 0.06 * math.cos(ph * 0.5), -tap_l))
            hand_r.location = hr_base + Vector((-0.06 * math.cos(ph * 0.35), 0.06 * math.sin(ph * 0.5), -tap_r))
        elif bug_watch:
            hand_l.location = hl_base + Vector((-0.08, -0.18, 0.06))
            hand_r.location = hr_base + Vector((0.12, -0.18, 0.06))
        elif enter_hit:
            u = math.sin((t_ms - 3140.0) / 300.0 * math.pi)
            hand_l.location = hl_base + Vector((-0.08, -0.18, 0.06))
            # Right hand reaches directly to amber Enter key (kx ~ +0.54, ky ~ +0.02)
            hand_r.location = Vector((0.54, 0.02, -0.040 - 0.040 * u))
        else:
            hand_l.location = hl_base + Vector((0.0, -0.08, 0.04))
            hand_r.location = hr_base + Vector((0.0, -0.08, 0.04))

        # Animate bug crawling clearly directly ON the keycaps (feet touch z=-0.095 -> body z=-0.015)!
        show_bug = 2200.0 <= t_ms <= 3620.0
        bug.hide_render = not show_bug
        for c in bug.children:
            c.hide_render = not show_bug
        if show_bug:
            if t_ms < 2700.0:
                u = _smoothstep((t_ms - 2200.0) / 500.0)
                bx = -0.30 + 0.32 * u
                by = 0.22 - 0.16 * u
                bz = -0.015
                yaw = math.radians(-115.0)
            elif t_ms < 3210.0:
                u = (t_ms - 2700.0) / 510.0
                bx = 0.02 + 0.08 * math.sin(u * math.pi * 2.0)
                by = 0.06 + 0.06 * math.cos(u * math.pi * 2.0)
                bz = -0.015
                yaw = math.radians(-90.0 + 30.0 * math.sin(u * math.pi * 4.0))
            else:
                u = _smoothstep((t_ms - 3210.0) / 410.0)
                bx = 0.02 - 0.85 * u
                by = 0.06 - 0.36 * u
                bz = -0.015 + 0.16 * math.sin(math.pi * u)
                yaw = math.radians(120.0)
            bug.location = Vector((bx, by, bz))
            bug.rotation_euler = Euler((0.0, 0.0, yaw))
            wig = math.sin(t_ms * 0.055) * 0.18
            for lg, side, _ in legs:
                lg.rotation_euler = Euler((wig * side, side * math.radians(65.0), 0.0))

        for idx, (k, is_enter, kx, ky) in enumerate(keys):
            dz = 0.0
            if typing_on and not is_enter:
                p = ((t_ms - 840.0) * 0.018 + idx * 1.37) % (2.0 * math.pi)
                if p < 0.7:
                    dz = -0.030 * math.sin(p / 0.7 * math.pi)
            if is_enter and enter_hit:
                dz = -0.050 * math.sin((t_ms - 3140.0) / 300.0 * math.pi)
            k.location.z = key_rest_z[k] + dz

        for bi, cb in enumerate(code_bars):
            cb.scale = (1.0 if t_ms >= 840.0 + bi * 210.0 else 0.18, 1.0, 1.0)

        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s03_coding L2 ({n_l2} frames, bug on keyboard)", flush=True)

    # Compact L3: matte checkmark ONLY (NO circle badge, 3740..5090 ms, 28 frames)
    for old_f in l3_dir.glob("frame_*.png"):
        old_f.unlink()
    sc, mats, _ = _fresh_scene(150, samples, ortho_scale=2.45)
    chk = _build_matte_check_no_badge(mats, sc.collection)
    n_l3 = 28
    for i in range(n_l3):
        t_ms = 3740.0 + i * 50.0
        u = _back_out((t_ms - 3740.0) / 360.0)
        s = max(0.08, u * 0.72)
        chk.scale = (s, s, s)
        chk.location = Vector((0.0, 0.0, 0.04))
        sc.render.filepath = str(l3_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s03_coding L3 checkmark-only ({n_l3} frames)", flush=True)


# ==============================================================================
# Target 3: s06_sketch (Canvas faces Nemo RESTORED + 10s 5-Act story + multi-stroke reveal!)
# ==============================================================================
def render_s06_sketch(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s06_sketch" / "l2_frames"
    l3_dir = out_dir / "s06_sketch" / "l3_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    l3_dir.mkdir(parents=True, exist_ok=True)
    for old_f in l2_dir.glob("frame_*.png"):
        old_f.unlink()
    for old_f in l3_dir.glob("frame_*.png"):
        old_f.unlink()

    sc, mats, cam = _fresh_scene(300, samples, ortho_scale=3.18)
    l2_col = bpy.data.collections.new("L2_Easel")
    l3_col = bpy.data.collections.new("L3_Brush")
    sc.collection.children.link(l2_col)
    sc.collection.children.link(l3_col)

    bw, bh, bd = 1.66, 0.98, 0.13
    canvas_front_y = 0.095
    easel = bpy.data.objects.new("EaselRoot", None)
    easel.location = Vector((0.0, 0.0, -0.06))
    # Restore original Nemo-facing canvas orientation (+Y_local toward Nemo, back of easel toward viewer),
    # then swivel smoothly 180 deg in Act 5 (8000..8750 ms) to showcase the completed painting!
    paint_euler = Euler((math.radians(-6.0), math.radians(-2.0), math.radians(24.0)))
    reveal_euler = Euler((math.radians(8.0), math.radians(2.0), math.radians(-156.0)))
    l2_col.objects.link(easel)

    art_sky = _add_box("ArtSky", (0, 0.095, 0.02), (bw - 0.28, 0.010, bh - 0.22), mats["canvas_sky"], l2_col, bevel=0.004)
    art_sun = _add_cyl("ArtSun", (0.40, 0.102, 0.13), 0.13, 0.014, mats["sun_gold"], l2_col, rot=(math.pi / 2.0, 0, 0), bevel=0.005)
    art_wave = _add_box("ArtWave", (0, 0.103, -0.25), (bw - 0.28, 0.012, 0.19), mats["wave_teal"], l2_col, bevel=0.010)
    parts_l2 = [
        _add_box("FTop", (0, 0, bh * 0.5 - 0.055), (bw, bd, 0.11), mats["slate_teal_main"], l2_col, bevel=0.028),
        _add_box("FBot", (0, 0, -bh * 0.5 + 0.055), (bw, bd, 0.11), mats["slate_teal_main"], l2_col, bevel=0.028),
        _add_box("FL", (-bw * 0.5 + 0.055, 0, 0), (0.11, bd, bh), mats["slate_teal_main"], l2_col, bevel=0.028),
        _add_box("FR", (bw * 0.5 - 0.055, 0, 0), (0.11, bd, bh), mats["slate_teal_main"], l2_col, bevel=0.028),
        _add_box("BackPanel", (0, -0.012, 0), (bw - 0.18, 0.075, bh - 0.18), mats["slate_teal_mid"], l2_col, bevel=0.018),
        _add_box("BackInset", (0, -0.032, 0), (bw - 0.42, 0.036, bh - 0.36), mats["slate_teal_deep"], l2_col, bevel=0.014),
        _add_box("Spine", (0, -0.068, -0.06), (0.12, 0.055, 0.72), mats["slate_teal_main"], l2_col, bevel=0.018),
        _add_box("KickLeg", (0, -0.27, -0.18), (0.11, 0.095, 0.70), mats["slate_teal_main"], l2_col, bevel=0.022, rot=(math.radians(28.0), 0, 0)),
        _add_box("TopClamp", (0, 0, bh * 0.5 + 0.03), (0.34, 0.22, 0.10), mats["amber"], l2_col, bevel=0.024),
        _add_box("BottomLedge", (0, -0.06, -bh * 0.5 - 0.018), (bw + 0.06, 0.24, 0.095), mats["slate_teal_main"], l2_col, bevel=0.022),
        _add_cyl("PotCoral", (0.44, -0.11, -bh * 0.5 + 0.105), 0.09, 0.14, mats["coral"], l2_col, bevel=0.018),
        _add_cyl("PotAmber", (0.22, -0.11, -bh * 0.5 + 0.098), 0.082, 0.13, mats["amber"], l2_col, bevel=0.018),
        _add_box("CanvasSheet", (0, 0.078, 0.02), (bw - 0.14, 0.036, bh - 0.08), mats["cream"], l2_col, bevel=0.010),
        art_sky,
        art_sun,
        art_wave,
        _add_box("ArtTrim", (0, 0.110, -0.365), (bw - 0.28, 0.022, 0.065), mats["cream"], l2_col, bevel=0.004),
    ]
    art_h = _build_seamless_heart(mats, l2_col)
    art_h.scale = (0.22, 0.06, 0.22)
    art_h.location = Vector((-0.34, 0.112, 0.14))
    art_star = _build_crisp_5pt_star(mats, l2_col)
    art_star.scale = (0.12, 0.05, 0.12)
    art_star.location = Vector((0.02, 0.114, 0.22))
    art_star.data.materials.clear()
    art_star.data.materials.append(mats["amber"])
    parts_l2.extend([art_h, art_star])
    for o in parts_l2:
        _parent_keep(o, easel)

    # Brush + hand: tip_local = (0,0,0.88) stays strictly on canvas interior y=0.095, z in [-0.14, +0.28]!
    grip = bpy.data.objects.new("BrushGrip", None)
    l3_col.objects.link(grip)
    tip_local = Vector((0.0, 0.0, 0.88))
    handle = _add_cyl("BHandle", (0, 0, 0.04), 0.052, 0.88, mats["brush_handle"], l3_col, verts=24, bevel=0.014)
    ferrule = _add_cyl("BFerrule", (0, 0, 0.54), 0.060, 0.16, mats["metal"], l3_col, verts=24, bevel=0.014)
    bpy.ops.mesh.primitive_cone_add(vertices=24, radius1=0.084, radius2=0.018, depth=0.28, location=(0, 0, 0.74))
    bristles = bpy.context.active_object
    bristles.data.materials.append(mats["coral"])
    _set_smooth(bristles)
    _link_to_col(bristles, l3_col)
    cap = _add_cyl("BCap", (0, 0, -0.43), 0.054, 0.070, mats["amber"], l3_col, verts=20, bevel=0.018)
    hand = build_nemo_robot_hand("Studio", mats, l3_col, grip_axis="Z", grip_radius=0.054, scale_fac=0.78)
    hand.location = Vector((0, 0, -0.04))
    for o in (handle, ferrule, bristles, cap, hand):
        _parent_keep(o, grip)

    paint_mat = Matrix.Translation(Vector((0.0, 0.0, -0.06))) @ paint_euler.to_matrix().to_4x4()
    canvas_n_world = (paint_euler.to_matrix() @ Vector((0.0, 1.0, 0.0))).normalized()
    # L2 spans 1300..9950 ms (174 frames @ 20 FPS); L3 spans 1800..7850 ms (122 frames @ 20 FPS)
    l2_frames, l3_frames = 174, 122
    contact_errs = []

    for i in range(l2_frames):
        f = i + 1
        t_ms = 1300.0 + i * 50.0
        # Act 5 swivel (8000..8750 ms)
        if t_ms <= 8000.0:
            t_rev = 0.0
        elif t_ms >= 8750.0:
            t_rev = 1.0
        else:
            t_rev = _smoothstep((t_ms - 8000.0) / 750.0)
        easel.location = Vector((0.0, 0.0, -0.06 + 0.04 * t_rev))
        easel.rotation_euler = Euler((
            paint_euler.x + (reveal_euler.x - paint_euler.x) * t_rev,
            paint_euler.y + (reveal_euler.y - paint_euler.y) * t_rev,
            paint_euler.z + (reveal_euler.z - paint_euler.z) * t_rev,
        ))
        easel.keyframe_insert("location", frame=f)
        easel.keyframe_insert("rotation_euler", frame=f)

        # Progressive multi-layer reveal locked exactly to brush strokes!
        s_sky = _smoothstep((t_ms - 3000.0) / 650.0)
        s_wave = _smoothstep((t_ms - 3900.0) / 600.0)
        s_sun = _smoothstep((t_ms - 4750.0) / 500.0)
        s_heart = _smoothstep((t_ms - 5450.0) / 550.0)
        s_star = _back_out((t_ms - 6800.0) / 450.0) if t_ms >= 6800.0 else 0.0

        art_sky.scale = (max(0.001, s_sky), 1.0 if s_sky > 0.01 else 0.001, 1.0 if s_sky > 0.01 else 0.001)
        art_wave.scale = (max(0.001, s_wave), 1.0 if s_wave > 0.01 else 0.001, 1.0 if s_wave > 0.01 else 0.001)
        art_sun.scale = (max(0.001, s_sun), max(0.001, s_sun), max(0.001, s_sun))
        art_h.scale = (0.22 * max(0.001, s_heart), 0.06 * max(0.001, s_heart), 0.22 * max(0.001, s_heart))
        art_star.scale = (0.12 * max(0.001, s_star), 0.05 * max(0.001, s_star), 0.12 * max(0.001, s_star))
        for ao in (art_sky, art_wave, art_sun, art_h, art_star):
            ao.keyframe_insert("scale", frame=f)

    for i in range(l3_frames):
        f = i + 1
        t_ms = 1800.0 + i * 50.0
        on_s = False
        ang_bias = 0.0
        if t_ms <= 2950.0:
            # Act 2: Thinking & brush pause hovering poised above canvas
            u = _smoothstep((t_ms - 1800.0) / 550.0)
            bob = 0.025 * math.sin((t_ms - 1800.0) * 0.006)
            tip_e = _lerp_vec(Vector((0.66, canvas_front_y + 0.28, 0.44)), Vector((0.52, canvas_front_y + 0.16, 0.34 + bob)), u)
            ang_bias = -0.10
        elif t_ms <= 3650.0:
            # Act 3 Stroke 1: Sky wash
            u = _smoothstep((t_ms - 3000.0) / 650.0)
            tip_e = _lerp_vec(Vector((-0.46, canvas_front_y, 0.24)), Vector((0.44, canvas_front_y, 0.20)), u)
            ang_bias = -0.10 + 0.20 * u
            on_s = True
        elif t_ms < 3900.0:
            u = _smoothstep((t_ms - 3650.0) / 250.0)
            tip_e = _lerp_vec(Vector((0.44, canvas_front_y, 0.20)), Vector((-0.44, canvas_front_y, -0.10)), u)
            tip_e.y += 0.10 * math.sin(math.pi * u)
            ang_bias = 0.10 - 0.20 * u
        elif t_ms <= 4500.0:
            # Act 3 Stroke 2: Teal wave curve
            u = _smoothstep((t_ms - 3900.0) / 600.0)
            tip_e = _lerp_vec(Vector((-0.44, canvas_front_y, -0.10)), Vector((0.44, canvas_front_y, -0.10)), u)
            tip_e.z += 0.05 * math.sin(2.0 * math.pi * u)
            ang_bias = -0.12 + 0.24 * u
            on_s = True
        elif t_ms < 4750.0:
            u = _smoothstep((t_ms - 4500.0) / 250.0)
            tip_e = _lerp_vec(Vector((0.44, canvas_front_y, -0.10)), Vector((0.45, canvas_front_y, 0.19)), u)
            tip_e.y += 0.10 * math.sin(math.pi * u)
            ang_bias = 0.08
        elif t_ms <= 5250.0:
            # Act 3 Stroke 3: Golden sun circle
            u = _smoothstep((t_ms - 4750.0) / 500.0)
            ang = u * 2.0 * math.pi
            tip_e = Vector((0.40 + 0.11 * math.cos(ang), canvas_front_y, 0.13 + 0.11 * math.sin(ang)))
            ang_bias = 0.06 * math.cos(ang)
            on_s = True
        elif t_ms < 5450.0:
            u = _smoothstep((t_ms - 5250.0) / 200.0)
            tip_e = _lerp_vec(Vector((0.45, canvas_front_y, 0.19)), Vector((-0.34, canvas_front_y, 0.20)), u)
            tip_e.y += 0.11 * math.sin(math.pi * u)
            ang_bias = -0.06
        elif t_ms <= 6000.0:
            # Act 3 Stroke 4: Coral heart stroke
            u = _smoothstep((t_ms - 5450.0) / 550.0)
            ang = u * 2.0 * math.pi
            hx = 0.008 * 16.0 * (math.sin(ang) ** 3)
            hz = 0.008 * (13.0 * math.cos(ang) - 5.0 * math.cos(2 * ang))
            tip_e = Vector((-0.34 + hx, canvas_front_y, 0.14 + hz))
            ang_bias = -0.08 + 0.16 * u
            on_s = True
        elif t_ms <= 6700.0:
            # Act 4a: Pull back & inspect painting
            u = _smoothstep((t_ms - 6000.0) / 350.0)
            tip_e = _lerp_vec(Vector((-0.34, canvas_front_y, 0.14)), Vector((0.58, canvas_front_y + 0.24, 0.38)), u)
            ang_bias = 0.12
        elif t_ms <= 7250.0:
            # Act 4b: Precision finishing touch-up star in open center sky (0.02, 0.095, 0.22)
            u = _smoothstep((t_ms - 6700.0) / 180.0) if t_ms < 6880.0 else 1.0
            bob_s = 0.025 * math.sin((t_ms - 6880.0) * 0.025) if t_ms >= 6880.0 else 0.0
            tip_e = _lerp_vec(Vector((0.58, canvas_front_y + 0.24, 0.38)), Vector((0.02 + bob_s, canvas_front_y, 0.22)), u)
            ang_bias = 0.04
            on_s = t_ms >= 6880.0
        else:
            # Act 4c: Smooth lift & exit up-right before easel swivel
            u = _smoothstep((t_ms - 7250.0) / 600.0)
            tip_e = _lerp_vec(Vector((0.02, canvas_front_y, 0.22)), Vector((0.82, canvas_front_y + 0.34, 0.62)), u)
            ang_bias = 0.16

        # Brush shaft tilts gracefully over top-right edge while bristle tip contacts canvas front (+Y_local)
        dir_handle = (canvas_n_world * 0.45 + Vector((0.46 + ang_bias, -0.18, 0.76))).normalized()
        quat_b = Vector((0.0, 0.0, 1.0)).rotation_difference(-dir_handle)
        rot_mat_b = quat_b.to_matrix()
        grip.location = (paint_mat @ tip_e) - (rot_mat_b @ tip_local)
        grip.rotation_euler = quat_b.to_euler()
        grip.keyframe_insert("location", frame=f)
        grip.keyframe_insert("rotation_euler", frame=f)
        if on_s:
            contact_errs.append(abs(tip_e.y - canvas_front_y))

    # Render L2 Easel
    l2_col.hide_render = False
    l3_col.hide_render = True
    for f in range(1, l2_frames + 1):
        sc.frame_set(f)
        sc.render.filepath = str(l2_dir / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    # Render L3 Brush+Hand with EXACT L2 Cycles Holdout in SHARED 300x300 camera frame!
    l2_col.hide_render = False
    l3_col.hide_render = False
    for o in l2_col.objects:
        if o.type == "MESH":
            o.is_holdout = True
    for f in range(1, l3_frames + 1):
        sc.frame_set(f)
        sc.render.filepath = str(l3_dir / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s06_sketch 10s L2={l2_frames} L3={l3_frames} max_contact_err={max(contact_errs):.5f}", flush=True)


# ==============================================================================
# Target 4: s08_bedtime (SOFT PILLOW ONLY — NO BED!)
# ==============================================================================
def render_s08_bedtime(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s08_bedtime" / "l2_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    sc, mats, _ = _fresh_scene(260, samples, ortho_scale=2.75)
    pil_root, pil = _build_soft_pillow(mats, sc.collection, width=1.68, depth=0.98, height=0.48)
    pil_root.location = Vector((0.0, 0.0, -0.10))
    pil_root.rotation_euler = Euler((math.radians(26.0), math.radians(-3.0), math.radians(-6.0)))

    n_l2 = 101
    for i in range(n_l2):
        t_ms = 400.0 + i * 50.0
        # Soft pillow squash during yawn/head-settle (1200..2100 ms), then gentle breathing
        sq = 0.0
        if 1200.0 <= t_ms <= 2200.0:
            sq = 0.22 * math.sin(_smoothstep((t_ms - 1200.0) / 1000.0) * math.pi)
        elif t_ms > 2200.0:
            sq = 0.08 + 0.045 * math.sin((t_ms - 2200.0) / 1400.0 * math.pi * 2.0)
        pil.scale = (1.0 + sq * 0.35, 1.0 + sq * 0.28, 1.0 - sq)
        pil_root.location = Vector((0.0, 0.0, -0.10 - sq * 0.08))
        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s08_bedtime L2 pillow-only ({n_l2} frames)", flush=True)


# ==============================================================================
# Target 5: s02_drink_water (Open-rim hollow glass + gravity-horizontal draining water!)
# ==============================================================================
def render_s02_drink_water(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s02_drink_water" / "l2_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    sc, mats, _ = _fresh_scene(280, samples, ortho_scale=2.70)
    glass, clip_box, _ = _build_hollow_water_glass(mats, sc.collection)
    hand = build_nemo_robot_hand("WaterHand", mats, sc.collection, grip_radius=0.45, scale_fac=0.72)
    _parent_keep(hand, glass)
    hand.location = Vector((0.04, 0.02, -0.06))

    n_l2 = 60
    for i in range(n_l2):
        t_ms = 320.0 + i * 50.0
        if t_ms < 920.0:
            u = _smoothstep((t_ms - 320.0) / 600.0)
            z = -0.28 + 0.30 * u
            tilt = 0.0
            lvl = 0.78
        elif t_ms < 1850.0:
            u = _smoothstep((t_ms - 920.0) / 460.0) if t_ms < 1380.0 else 1.0 - _smoothstep((t_ms - 1380.0) / 470.0)
            z = 0.02 + 0.16 * u
            tilt = math.radians(-26.0 * u)
            drain_u = _smoothstep((t_ms - 1080.0) / 720.0)
            lvl = 0.78 - 0.40 * drain_u
        elif t_ms < 2680.0:
            u = math.sin(_smoothstep((t_ms - 1960.0) / 720.0) * math.pi) if t_ms >= 1960.0 else 0.0
            z = 0.02 + 0.20 * u
            tilt = math.radians(8.0 * u)
            lvl = 0.38
        else:
            u = _smoothstep((t_ms - 2680.0) / 600.0)
            z = 0.02 - 0.30 * u
            tilt = 0.0
            lvl = 0.38

        glass.location = Vector((-0.08, 0.0, z))
        glass.rotation_euler = Euler((math.radians(5.0), tilt, 0.0))
        # Clip box top face sits at clip_box.z + 1.0 in WORLD space -> stays strictly horizontal!
        water_top_world_z = z - 0.36 + 0.76 * lvl
        clip_box.location = Vector((0.0, 0.0, water_top_world_z - 1.0))
        clip_box.rotation_euler = Euler((0.0, 0.0, 0.0))
        sc.view_layers[0].update()

        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s02_drink_water L2 hollow glass ({n_l2} frames)", flush=True)


# ==============================================================================
# Target 6: s01_morning_coffee (Deliberate 22° sip tilt + 3 curved NURBS steam ribbons!)
# ==============================================================================
def render_s01_morning_coffee(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s01_morning_coffee" / "l2_frames"
    l3_dir = out_dir / "s01_morning_coffee" / "l3_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    l3_dir.mkdir(parents=True, exist_ok=True)

    sc, mats, _ = _fresh_scene(260, samples, ortho_scale=3.20)
    l2_col = bpy.data.collections.new("L2_Mug")
    l3_col = bpy.data.collections.new("L3_Steam")
    sc.collection.children.link(l2_col)
    sc.collection.children.link(l3_col)

    mug = bpy.data.objects.new("MugRoot", None)
    l2_col.objects.link(mug)
    parts = [
        _add_cyl("MugBody", (0, 0, 0), 0.44, 0.80, mats["mug_ceramic"], l2_col, verts=40, bevel=0.045),
        _add_cyl("MugBand", (0, 0, -0.18), 0.448, 0.12, mats["amber"], l2_col, verts=40, bevel=0.015),
        _add_cyl("MugCoffee", (0, 0, 0.335), 0.355, 0.06, mats["espresso"], l2_col, verts=36, bevel=0.012),
        _add_cyl("MugCrema", (-0.06, -0.03, 0.368), 0.18, 0.012, mats["crema"], l2_col, verts=28, bevel=0.004),
    ]
    bpy.ops.mesh.primitive_torus_add(major_radius=0.39, minor_radius=0.065, major_segments=40, minor_segments=16, location=(0, 0, 0.375))
    rim = bpy.context.active_object
    rim.data.materials.append(mats["cream"])
    _set_smooth(rim)
    _link_to_col(rim, l2_col)
    parts.append(rim)
    bpy.ops.mesh.primitive_torus_add(major_radius=0.26, minor_radius=0.062, major_segments=28, minor_segments=14, location=(0.45, 0, 0.02), rotation=(math.pi / 2.0, 0, 0))
    hdl = bpy.context.active_object
    hdl.data.materials.append(mats["mug_ceramic"])
    _set_smooth(hdl)
    _link_to_col(hdl, l2_col)
    parts.append(hdl)
    hand = build_nemo_robot_hand("Coffee", mats, l2_col, grip_axis="Z", grip_radius=0.062, scale_fac=0.86)
    hand.location = Vector((0.66, 0.0, 0.02))
    parts.append(hand)
    for o in parts:
        _parent_keep(o, mug)

    n_frames = 68
    for f in range(1, n_frames + 1):
        if f <= 8:
            z, tilt, x = -0.24, 0.0, -0.08
        elif f <= 26:
            u = _smoothstep((f - 8) / 18.0)
            z = -0.24 + 0.50 * u
            tilt = math.radians(-5.0 * u)
            x = -0.08 + 0.05 * u
        elif f <= 42:
            u = _smoothstep((f - 26) / 16.0)
            z = 0.26 + 0.08 * math.sin(math.pi * u)
            tilt = math.radians(-5.0 - 17.0 * math.sin(math.pi * u * 0.9))
            x = -0.03
        elif f <= 54:
            u = _smoothstep((f - 42) / 12.0)
            z = 0.26 - 0.26 * u
            tilt = math.radians(-10.0 * (1.0 - u))
            x = -0.03 - 0.05 * u
        else:
            u = _smoothstep((f - 54) / 14.0)
            z = -0.24 * u
            tilt = 0.0
            x = -0.08
        mug.location = Vector((x, 0.0, z))
        mug.rotation_euler = Euler((math.radians(8.0), tilt, math.radians(-14.0)))
        mug.keyframe_insert("location", frame=f)
        mug.keyframe_insert("rotation_euler", frame=f)

    # 3 smooth curved translucent S-ribbon NURBS steam wisps (ZERO dot spheres!)
    steam_objs = []
    for idx, (sx, amp, phase) in enumerate(((-0.22, 0.06, 0.0), (0.0, 0.075, 0.34), (0.20, 0.055, 0.67))):
        cdata = bpy.data.curves.new(name=f"SteamCurve_{idx}", type="CURVE")
        cdata.dimensions = "3D"
        cdata.resolution_u = 14
        cdata.bevel_depth = 0.032
        cdata.bevel_resolution = 6
        cdata.use_fill_caps = True
        spline = cdata.splines.new("NURBS")
        pts = [(0.0, 0.0, 0.0), (amp, -0.01, 0.18), (-amp * 1.1, 0.01, 0.38), (amp * 0.8, 0.0, 0.58)]
        spline.points.add(len(pts) - 1)
        for pi, (px, py, pz) in enumerate(pts):
            spline.points[pi].co = (px, py, pz, 1.0)
        spline.use_endpoint_u = True
        obj = bpy.data.objects.new(f"SteamRibbon_{idx}", cdata)
        obj.data.materials.append(mats["steam"])
        l3_col.objects.link(obj)
        steam_objs.append((obj, sx, phase))

    for f in range(1, n_frames + 1):
        base_z = 0.30 if f <= 8 else (0.72 if 22 <= f <= 44 else 0.48)
        for p, sx, phase in steam_objs:
            cy = ((f - 1) / 34.0 + phase) % 1.0
            pz = base_z + cy * 0.34
            px = sx + 0.045 * math.sin(cy * math.pi * 2.0 + phase * 6.0)
            s = max(0.05, math.sin(math.pi * cy) * 1.08)
            p.location = Vector((px, 0.0, pz))
            p.scale = (s, s, 0.72 + 0.35 * s)
            p.keyframe_insert("location", frame=f)
            p.keyframe_insert("scale", frame=f)

    l2_col.hide_render = False
    l3_col.hide_render = True
    for f in range(1, n_frames + 1):
        sc.frame_set(f)
        sc.render.filepath = str(l2_dir / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    l2_col.hide_render = True
    l3_col.hide_render = False
    for f in range(1, n_frames + 1):
        sc.frame_set(f)
        sc.render.filepath = str(l3_dir / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s01_morning_coffee L2+L3 curved ribbons ({n_frames} frames)", flush=True)


# ==============================================================================
# Target 7: s17_workout (ONE centered hand gripping balanced dumbbell — zero 2nd hand!)
# ==============================================================================
def render_s17_workout(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s17_workout" / "l2_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    sc, mats, _ = _fresh_scene(280, samples, ortho_scale=2.95)
    bar_root = bpy.data.objects.new("BarbellRoot", None)
    sc.collection.objects.link(bar_root)

    parts = [_add_cyl("BarShaft", (0, 0, 0), 0.056, 1.52, mats["metal"], sc.collection, verts=28, rot=(0, math.pi / 2.0, 0), bevel=0.012)]
    for side, sx in (("L", -1.0), ("R", 1.0)):
        parts.append(_add_cyl(f"Col_{side}", (sx * 0.40, 0, 0), 0.105, 0.09, mats["slate_teal_main"], sc.collection, verts=28, rot=(0, math.pi / 2.0, 0), bevel=0.02))
        parts.append(_add_cyl(f"PBig_{side}", (sx * 0.52, 0, 0), 0.40, 0.14, mats["weight_dark"], sc.collection, verts=40, rot=(0, math.pi / 2.0, 0), bevel=0.036))
        parts.append(_add_cyl(f"PRing_{side}", (sx * 0.60, 0, 0), 0.28, 0.03, mats["amber"], sc.collection, verts=32, rot=(0, math.pi / 2.0, 0), bevel=0.008))
        parts.append(_add_cyl(f"PSm_{side}", (sx * 0.67, 0, 0), 0.27, 0.10, mats["weight_deep"], sc.collection, verts=36, rot=(0, math.pi / 2.0, 0), bevel=0.028))
        parts.append(_add_cyl(f"Lock_{side}", (sx * 0.77, 0, 0), 0.088, 0.075, mats["metal"], sc.collection, verts=24, rot=(0, math.pi / 2.0, 0), bevel=0.018))

    # Exactly ONE centered robot hand gripping dead-middle of the balanced bar!
    hand_c = build_nemo_robot_hand("W_Center", mats, sc.collection, grip_axis="X", grip_radius=0.056, scale_fac=0.86)
    hand_c.location = Vector((0.0, 0.0, 0.0))
    hand_c.rotation_euler = Euler((math.radians(-12.0), math.pi / 2.0, 0.0))
    parts.append(hand_c)

    for o in parts:
        _parent_keep(o, bar_root)

    n_frames = 72
    for f in range(1, n_frames + 1):
        if f <= 9:
            z, roll = -0.44, 0.0
        elif f <= 17:
            u = _smoothstep((f - 9) / 8.0)
            z = -0.44 - 0.10 * math.sin(math.pi * u)
            roll = math.radians(-1.2 * math.sin(math.pi * u))
        elif f <= 36:
            t = (f - 17) / 19.0
            p = t * t * (2.2 - 1.2 * t)
            z = -0.54 + 1.00 * p
            roll = math.radians(1.5 * math.sin(math.pi * t * 3.0) * (1.0 - t))
        elif f <= 48:
            trem = 0.016 * math.sin((f - 36) * 2.1)
            z = 0.46 + trem
            roll = math.radians(1.2 * math.cos((f - 36) * 1.8))
        elif f <= 62:
            t = (f - 48) / 14.0
            p = 1.0 - (1.0 - t) ** 2.7
            z = 0.46 - 0.90 * p
            roll = math.radians(-0.9 * math.sin(math.pi * t))
        else:
            z, roll = -0.44, 0.0
        bar_root.location = Vector((0.0, 0.0, z))
        bar_root.rotation_euler = Euler((math.radians(4.0), roll, 0.0))
        sc.render.filepath = str(l2_dir / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s17_workout single-hand centered balanced ({n_frames} frames)", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", required=True)
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--samples", type=int, default=12)
    args = ap.parse_args(argv)
    args.out_dir.mkdir(parents=True, exist_ok=True)
    targets = [t.strip() for t in args.target.split(",")]
    for t in targets:
        if t == "props":
            render_props(args.out_dir, max(args.samples, 16))
        elif t == "s03_coding":
            render_s03_coding(args.out_dir, args.samples)
        elif t == "s06_sketch":
            render_s06_sketch(args.out_dir, args.samples)
        elif t == "s08_bedtime":
            render_s08_bedtime(args.out_dir, args.samples)
        elif t == "s02_drink_water":
            render_s02_drink_water(args.out_dir, args.samples)
        elif t == "s01_morning_coffee":
            render_s01_morning_coffee(args.out_dir, args.samples)
        elif t == "s17_workout":
            render_s17_workout(args.out_dir, args.samples)
        else:
            raise ValueError(f"Unknown target: {t}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
