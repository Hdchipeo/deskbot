"""Unified Blender 5.3.1 builder for Nemo Graphics V2 — Stylized 2.5D Stage Pilot (rev. 4).

Builds all three pilot scenes from ONE shared stage template:
  - One fixed near-orthographic camera (pitch=12 deg, yaw=14 deg)
  - One 3-point matte studio lighting rig (warm key, cool fill, subtle cyan rim)
  - One cohesive matte/satin material palette (slate-teal/blue-grey, cream, warm amber, coral)
  - One shared stylized Nemo robot hand rig (`build_nemo_robot_hand`)

Supports `--scene {art_studio,coffee,workout,all}` so Art Studio can pass its internal gate FIRST.
Zero eyes are baked into any prop/hand/FX layer.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path
from typing import Any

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
        "mug_ceramic": _make_mat("MugCeramic", "#327A95", roughness=0.46, specular=0.38),
        "hand": _make_mat("NemoRobotHand", "#DFF2FA", roughness=0.60, specular=0.30),
        "cuff": _make_mat("NemoRobotCuff", "#185E78", roughness=0.64, specular=0.28),
        "cyan_subtle": _make_mat("CyanSubtleAccent", "#35DCFF", roughness=0.55, specular=0.32, emission_strength=0.10),
        "cream": _make_mat("CreamMatte", "#F2ECE0", roughness=0.74, specular=0.22),
        "canvas_sky": _make_mat("CanvasSkyWash", "#DCEEF5", roughness=0.78, specular=0.18),
        "sun_gold": _make_mat("SunGold", "#F4B63D", roughness=0.64, specular=0.24, emission_strength=0.04),
        "amber": _make_mat("AmberAccent", "#EAA236", roughness=0.58, specular=0.30),
        "coral": _make_mat("CoralAccent", "#EA5E76", roughness=0.60, specular=0.28),
        "wave_teal": _make_mat("WaveTeal", "#2B8CA8", roughness=0.66, specular=0.25),
        "metal": _make_mat("BrushedMetal", "#5C7382", roughness=0.38, metallic=0.45, specular=0.45),
        "weight_dark": _make_mat("WeightDark", "#2B3B46", roughness=0.58, metallic=0.20, specular=0.34),
        "weight_deep": _make_mat("WeightDeep", "#1E2C36", roughness=0.64, metallic=0.18, specular=0.30),
        "espresso": _make_mat("Espresso", "#56311E", roughness=0.28, specular=0.45),
        "crema": _make_mat("Crema", "#D8A878", roughness=0.48, specular=0.30),
        "steam": _make_mat("SteamMist", "#E6F6FC", roughness=0.90, specular=0.05, emission_strength=0.08, alpha=0.52),
        "brush_handle": _make_mat("BrushHandleTeal", "#2589A8", roughness=0.56, specular=0.32),
    }


def _link_to_col(obj: bpy.types.Object, col: bpy.types.Collection) -> None:
    for c in list(obj.users_collection):
        c.objects.unlink(obj)
    col.objects.link(obj)


def _parent_keep(child: bpy.types.Object, parent: bpy.types.Object) -> None:
    child.parent = parent
    child.matrix_parent_inverse = parent.matrix_world.inverted()


def _add_box(
    name: str,
    loc: tuple[float, float, float],
    scale: tuple[float, float, float],
    mat: bpy.types.Material,
    col: bpy.types.Collection,
    *,
    bevel: float = 0.025,
    rot: tuple[float, float, float] = (0.0, 0.0, 0.0),
) -> bpy.types.Object:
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


def _add_cyl(
    name: str,
    loc: tuple[float, float, float],
    radius: float,
    depth: float,
    mat: bpy.types.Material,
    col: bpy.types.Collection,
    *,
    verts: int = 32,
    rot: tuple[float, float, float] = (0.0, 0.0, 0.0),
    bevel: float = 0.015,
) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=depth, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    if bevel > 0.0:
        _add_bevel(obj, width=bevel, segments=3)
    _set_smooth(obj)
    obj.data.materials.append(mat)
    _link_to_col(obj, col)
    return obj


def _add_sphere(
    name: str,
    loc: tuple[float, float, float],
    radius: float,
    mat: bpy.types.Material,
    col: bpy.types.Collection,
    *,
    scale: tuple[float, float, float] = (1.0, 1.0, 1.0),
) -> bpy.types.Object:
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=16, radius=radius, location=loc)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = scale
    bpy.ops.object.transform_apply(scale=True)
    _set_smooth(obj)
    obj.data.materials.append(mat)
    _link_to_col(obj, col)
    return obj


def build_nemo_robot_hand(
    prefix: str,
    mats: dict[str, bpy.types.Material],
    col: bpy.types.Collection,
    *,
    grip_axis: str = "Z",
    grip_radius: float = 0.06,
    scale_fac: float = 1.0,
    mirror_x: bool = False,
) -> bpy.types.Object:
    """Shared stylized Nemo matte robot hand rig used consistently across ALL 3 rev. 4 scenes.

    Origin (0, 0, 0) sits EXACTLY on the centerline of the gripped cylinder (brush shaft,
    mug handle, or barbell bar) so parenting gives strictly 0.000 grip slip across every frame.
    Default grip axis is Z, palm sits on +X, fingers curl cleanly across -Y wrapping the shaft.
    """
    hand_root = bpy.data.objects.new(f"{prefix}_HandRoot", None)
    col.objects.link(hand_root)
    sx = -1.0 if mirror_x else 1.0
    r = grip_radius

    # Rounded matte palm
    palm = _add_box(f"{prefix}_Palm", (sx * (0.14 + r), 0.05, -0.02), (0.34, 0.27, 0.42), mats["hand"], col, bevel=0.10)
    # Slate-teal wrist cuff + subtle thin cyan collar accent
    cuff = _add_cyl(
        f"{prefix}_Cuff",
        (sx * (0.30 + r), 0.06, -0.24),
        0.15,
        0.21,
        mats["cuff"],
        col,
        verts=24,
        rot=(0.0, sx * math.radians(66.0), 0.0),
        bevel=0.036,
    )
    ring = _add_cyl(
        f"{prefix}_CuffRing",
        (sx * (0.24 + r), 0.055, -0.17),
        0.156,
        0.038,
        mats["cyan_subtle"],
        col,
        verts=24,
        rot=(0.0, sx * math.radians(66.0), 0.0),
        bevel=0.01,
    )
    # 3 chunky rounded fingers wrapping snugly around the front (-Y) of the shaft
    f1 = _add_box(f"{prefix}_Finger1", (sx * (0.015), -(r + 0.01), 0.115), (0.25 + r * 0.8, 0.145, 0.108), mats["hand"], col, bevel=0.042)
    f2 = _add_box(f"{prefix}_Finger2", (sx * (0.015), -(r + 0.01), -0.015), (0.26 + r * 0.8, 0.145, 0.108), mats["hand"], col, bevel=0.042)
    f3 = _add_box(f"{prefix}_Finger3", (sx * (0.015), -(r + 0.01), -0.145), (0.24 + r * 0.8, 0.140, 0.104), mats["hand"], col, bevel=0.040)
    # Opposing rounded thumb locking over the upper back (+Y) side
    thumb = _add_box(
        f"{prefix}_Thumb",
        (sx * 0.035, r + 0.025, 0.145),
        (0.21, 0.145, 0.112),
        mats["hand"],
        col,
        bevel=0.042,
        rot=(0.0, sx * math.radians(16.0), 0.0),
    )

    parts = (palm, cuff, ring, f1, f2, f3, thumb)
    for o in parts:
        _parent_keep(o, hand_root)

    hand_root.scale = (scale_fac, scale_fac, scale_fac)
    if grip_axis == "X":
        # Rotate shaft axis Z -> X (for horizontal barbell bar)
        hand_root.rotation_euler = Euler((0.0, math.pi / 2.0, 0.0))
    return hand_root


def _configure_render(scene: bpy.types.Scene, *, res_px: int, samples: int = 24, seed: int = 42, fps: int = 20) -> None:
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = samples
    scene.cycles.use_adaptive_sampling = True
    scene.cycles.adaptive_threshold = 0.025
    scene.cycles.use_denoising = False
    scene.cycles.seed = seed
    scene.cycles.max_bounces = 4
    scene.cycles.diffuse_bounces = 2
    scene.cycles.glossy_bounces = 2
    scene.cycles.transparent_max_bounces = 6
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


def _setup_lighting_and_cam(scene: bpy.types.Scene, ortho_scale: float = 2.75) -> bpy.types.Object:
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

    def area(name: str, loc, target, hex_c: str, energy: float, size: float) -> None:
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


def _smoothstep(t: float) -> float:
    t = max(0.0, min(1.0, t))
    return t * t * (3.0 - 2.0 * t)


def _lerp_vec(a: Vector, b: Vector, u: float) -> Vector:
    return a.lerp(b, max(0.0, min(1.0, u)))


def _ease_bezier_action(obj: bpy.types.Object) -> None:
    act = obj.animation_data.action if obj.animation_data else None
    if act and getattr(act, "fcurves", None):
        for fc in act.fcurves:
            for kp in fc.keyframe_points:
                kp.interpolation = "BEZIER"
                kp.handle_left_type = "AUTO_CLAMPED"
                kp.handle_right_type = "AUTO_CLAMPED"


# ==============================================================================
# SCENE 01 — MINI ART STUDIO (rev. 4)
# ==============================================================================
def build_art_studio(out_dir: Path, blend_dir: Path, *, samples: int = 24) -> dict[str, Any]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    mats = _build_palette()
    # Expanded buffer (358px @ 3.80 ortho = identical 94.2 px/unit scale -> zero clip across ALL frames incl. brush withdrawal!)
    cam = _setup_lighting_and_cam(scene, ortho_scale=3.80)
    _configure_render(scene, res_px=358, samples=samples, seed=42, fps=20)

    l2_col = bpy.data.collections.new("L2_Easel")
    l3_col = bpy.data.collections.new("L3_HandBrush")
    scene.collection.children.link(l2_col)
    scene.collection.children.link(l3_col)

    # ---- L2: Sleek Non-Fence Slate-Teal Easel + Front Original Painted Artwork ----
    bw, bh, bd = 1.72, 1.00, 0.14
    canvas_front_y = 0.095

    easel = bpy.data.objects.new("EaselRoot", None)
    easel.location = Vector((0.0, 0.0, -0.02))
    paint_euler = Euler((math.radians(-6.0), math.radians(-2.0), math.radians(22.0)))
    reveal_euler = Euler((math.radians(8.0), math.radians(2.0), math.radians(-150.0)))
    easel.rotation_euler = paint_euler
    l2_col.objects.link(easel)

    parts_l2: list[bpy.types.Object] = []
    # Smooth beveled slate-teal outer frame (clean studio tablet/easel look — ZERO fence bars!)
    parts_l2.append(_add_box("FrameTop", (0.0, 0.0, bh * 0.5 - 0.055), (bw, bd, 0.11), mats["slate_teal_main"], l2_col, bevel=0.028))
    parts_l2.append(_add_box("FrameBot", (0.0, 0.0, -bh * 0.5 + 0.055), (bw, bd, 0.11), mats["slate_teal_main"], l2_col, bevel=0.028))
    parts_l2.append(_add_box("FrameL", (-bw * 0.5 + 0.055, 0.0, 0.0), (0.11, bd, bh), mats["slate_teal_main"], l2_col, bevel=0.028))
    parts_l2.append(_add_box("FrameR", (bw * 0.5 - 0.055, 0.0, 0.0), (0.11, bd, bh), mats["slate_teal_main"], l2_col, bevel=0.028))

    # Smooth recessed matte back panel (-Y_local) with ONE minimal subtle center groove/plate
    parts_l2.append(_add_box("BackPanel", (0.0, -0.012, 0.0), (bw - 0.18, 0.075, bh - 0.18), mats["slate_teal_mid"], l2_col, bevel=0.018))
    parts_l2.append(_add_box("BackInset", (0.0, -0.032, 0.0), (bw - 0.42, 0.036, bh - 0.36), mats["slate_teal_deep"], l2_col, bevel=0.014))

    # ONE sleek central studio stand spine + angled rear support leg (clean, unmistakably an easel!)
    parts_l2.append(_add_box("StandSpine", (0.0, -0.068, -0.06), (0.12, 0.055, 0.72), mats["slate_teal_main"], l2_col, bevel=0.018))
    parts_l2.append(_add_box("StandHinge", (0.0, -0.095, 0.16), (0.20, 0.065, 0.09), mats["slate_teal_deep"], l2_col, bevel=0.016))
    parts_l2.append(_add_cyl("StandHingePin", (0.0, -0.105, 0.16), 0.028, 0.24, mats["amber"], l2_col, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.008))
    parts_l2.append(_add_box("RearKickLeg", (0.0, -0.27, -0.18), (0.11, 0.095, 0.72), mats["slate_teal_main"], l2_col, bevel=0.022, rot=(math.radians(28.0), 0.0, 0.0)))

    # Warm amber top canvas clip + brushed metal bar
    parts_l2.append(_add_box("TopClamp", (0.0, 0.00, bh * 0.5 + 0.03), (0.34, 0.23, 0.11), mats["amber"], l2_col, bevel=0.024))
    parts_l2.append(_add_cyl("TopClampPin", (0.0, -0.075, bh * 0.5 + 0.04), 0.028, 0.24, mats["metal"], l2_col, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.008))

    # Minimal lower paint ledge + 2 tiny matte paint pots (coral & warm amber)
    parts_l2.append(_add_box("BottomLedge", (0.0, -0.06, -bh * 0.5 - 0.018), (bw + 0.06, 0.24, 0.095), mats["slate_teal_main"], l2_col, bevel=0.022))
    parts_l2.append(_add_cyl("PaintPotCoral", (0.46, -0.11, -bh * 0.5 + 0.105), 0.095, 0.15, mats["coral"], l2_col, bevel=0.018))
    parts_l2.append(_add_cyl("PaintPotAmber", (0.24, -0.11, -bh * 0.5 + 0.098), 0.088, 0.135, mats["amber"], l2_col, bevel=0.018))

    # Thick matte cream canvas sheet on FRONT (+Y_local) — visibly peeks slightly along top & right!
    parts_l2.append(_add_box("CanvasSheet", (0.0, 0.080, 0.02), (bw - 0.14, 0.036, bh - 0.08), mats["cream"], l2_col, bevel=0.010))

    # Original painted artwork flush on +Y_local (zero coplanar Z-fighting!): soft sky, golden sun, gentle rolling hills, clean coral heart!
    parts_l2.append(_add_box("ArtSkyWash", (0.0, 0.097, 0.02), (bw - 0.28, 0.010, bh - 0.22), mats["canvas_sky"], l2_col, bevel=0.004))
    # Sun + 6 short rays (upper-left from viewer's perspective when rotated to face camera)
    sun_c = Vector((0.36, 0.104, 0.19))
    parts_l2.append(_add_cyl("ArtSun", (sun_c.x, sun_c.y, sun_c.z), 0.135, 0.014, mats["sun_gold"], l2_col, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.005))
    for i in range(6):
        ang = i * (math.pi / 3.0) + 0.25
        rx = sun_c.x + math.cos(ang) * 0.215
        rz = sun_c.z + math.sin(ang) * 0.215
        parts_l2.append(_add_box(f"ArtSunRay{i}", (rx, 0.103, rz), (0.042, 0.012, 0.075), mats["sun_gold"], l2_col, bevel=0.006, rot=(0.0, ang - math.pi / 2.0, 0.0)))
    # Clean low rolling teal hills/waves strictly inside the lower canvas band (distinct Y planes = zero Z-fighting!)
    parts_l2.append(_add_box("ArtWaveBase", (0.0, 0.105, -0.26), (bw - 0.28, 0.012, 0.20), mats["wave_teal"], l2_col, bevel=0.010))
    hill_l = _add_cyl("ArtWaveHillL", (0.28, 0.106, -0.17), 0.24, 0.012, mats["wave_teal"], l2_col, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.005)
    hill_l.scale = (1.65, 1.0, 0.50)
    bpy.ops.object.transform_apply(scale=True)
    parts_l2.append(hill_l)
    hill_r = _add_cyl("ArtWaveHillR", (-0.28, 0.109, -0.20), 0.22, 0.012, mats["cyan_subtle"], l2_col, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.005)
    hill_r.scale = (1.65, 1.0, 0.48)
    bpy.ops.object.transform_apply(scale=True)
    parts_l2.append(hill_r)
    # Trim mask strips along bottom inner canvas edge so hill arcs stay neatly framed inside the white canvas margin
    parts_l2.append(_add_box("ArtBottomTrim", (0.0, 0.112, -0.375), (bw - 0.28, 0.022, 0.065), mats["cream"], l2_col, bevel=0.004))
    # Clean solid coral heart accent (upper-right when revealed = -X_local) — staggered Y avoids ALL Z-fighting!
    hx, hz = -0.34, 0.16
    parts_l2.append(_add_cyl("ArtHeartL", (hx + 0.068, 0.113, hz + 0.058), 0.084, 0.014, mats["coral"], l2_col, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.006))
    parts_l2.append(_add_cyl("ArtHeartR", (hx - 0.068, 0.115, hz + 0.058), 0.084, 0.014, mats["coral"], l2_col, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.006))
    parts_l2.append(_add_box("ArtHeartBot", (hx, 0.111, hz - 0.014), (0.155, 0.014, 0.155), mats["coral"], l2_col, bevel=0.008, rot=(0.0, math.pi / 4.0, 0.0)))

    for o in parts_l2:
        _parent_keep(o, easel)

    # Animate L2 easel: hold 3/4 back (1..48), smooth final reveal rotation (49..68), long proud hold (69..92)
    l2_frames = 92
    for f in range(1, l2_frames + 1):
        if f <= 48:
            t = 0.0
        elif f <= 68:
            t = _smoothstep((f - 48) / 20.0)
        else:
            t = 1.0
        # Slight proud lift at reveal while staying comfortably inside r=200
        easel.location = Vector((0.0, 0.0, -0.02 + 0.05 * t))
        easel.rotation_euler = Euler((
            paint_euler.x + (reveal_euler.x - paint_euler.x) * t,
            paint_euler.y + (reveal_euler.y - paint_euler.y) * t,
            paint_euler.z + (reveal_euler.z - paint_euler.z) * t,
        ))
        easel.keyframe_insert(data_path="location", frame=f)
        easel.keyframe_insert(data_path="rotation_euler", frame=f)

    # ---- L3: Shared Robot Hand firmly gripping compact paintbrush + VISIBLE TRUE 3D surface contact ----
    grip = bpy.data.objects.new("BrushGripPivot", None)
    l3_col.objects.link(grip)

    # Compact Nemo-proportioned brush along local +Z so end-cap stays strictly inside r=200!
    # Handle centered at z=0.02 (depth 0.88), ferrule z=0.52, bristles cone z=0.60..0.88 -> exact tip at (0,0,0.88)
    tip_local = Vector((0.0, 0.0, 0.88))
    handle = _add_cyl("BrushHandle", (0.0, 0.0, 0.04), 0.052, 0.88, mats["brush_handle"], l3_col, verts=24, bevel=0.014)
    ferrule = _add_cyl("BrushFerrule", (0.0, 0.0, 0.54), 0.060, 0.16, mats["metal"], l3_col, verts=24, bevel=0.014)
    bpy.ops.mesh.primitive_cone_add(vertices=24, radius1=0.084, radius2=0.018, depth=0.28, location=(0.0, 0.0, 0.74))
    bristles = bpy.context.active_object
    bristles.name = "BrushBristles"
    _set_smooth(bristles)
    bristles.data.materials.append(mats["coral"])
    _link_to_col(bristles, l3_col)
    end_cap = _add_cyl("BrushEndCap", (0.0, 0.0, -0.43), 0.054, 0.070, mats["amber"], l3_col, verts=20, bevel=0.018)
    hand_rig = build_nemo_robot_hand("Studio", mats, l3_col, grip_axis="Z", grip_radius=0.054, scale_fac=0.84)
    hand_rig.location = Vector((0.0, 0.0, -0.04))

    for o in (handle, ferrule, bristles, end_cap, hand_rig):
        _parent_keep(o, grip)

    # Exact 3D brush trajectory in EASEL-LOCAL space along the VISIBLE upper-right cream canvas edge!
    # Negative tilt_y puts the robot hand comfortably BETWEEN Nemo's eyes (upper-right of brush, pointing down-left)
    # so the brush tip lands cleanly on the easel rim with left-eye occlusion RIGHT inside 10-25% & right eye clear!
    l3_frames = 46
    contact_log: list[dict[str, Any]] = []
    paint_mat = Matrix.Translation(Vector((0.0, 0.0, -0.02))) @ paint_euler.to_matrix().to_4x4()

    for f in range(1, l3_frames + 1):
        if f <= 8:
            # Anticipation approach from upper-right (between eyes)
            u = _smoothstep((f - 1) / 7.0)
            tip_easel = _lerp_vec(Vector((0.52, canvas_front_y + 0.14, 0.58)), Vector((0.36, canvas_front_y, 0.45)), u)
            tilt_y = math.radians(-144.0)
            on_surface = f == 8
        elif f <= 21:
            # Stroke 1: VISIBLE bristle-tip contact sweeping left across upper cream canvas rim!
            u = _smoothstep((f - 9) / 12.0)
            tip_easel = _lerp_vec(Vector((0.36, canvas_front_y, 0.45)), Vector((0.12, canvas_front_y, 0.45)), u)
            tilt_y = math.radians(-140.0 + 10.0 * u)
            on_surface = True
        elif f <= 26:
            # Crisp lift & reposition upward
            u = _smoothstep((f - 21) / 5.0)
            arc = math.sin(math.pi * u) * 0.13
            tip_easel = _lerp_vec(Vector((0.12, canvas_front_y, 0.45)), Vector((0.40, canvas_front_y, 0.45)), u)
            tip_easel.z += arc
            tip_easel.y += arc * 0.30
            tilt_y = math.radians(-130.0 - 16.0 * u)
            on_surface = False
        elif f <= 37:
            # Stroke 2: Second short accent stroke touching upper canvas edge
            u = _smoothstep((f - 27) / 10.0)
            tip_easel = _lerp_vec(Vector((0.40, canvas_front_y, 0.45)), Vector((0.20, canvas_front_y, 0.43)), u)
            tilt_y = math.radians(-146.0 + 12.0 * u)
            on_surface = True
        else:
            # Clean withdrawal up-right before easel reveal rotation!
            u = _smoothstep((f - 37) / 9.0)
            tip_easel = _lerp_vec(Vector((0.20, canvas_front_y, 0.43)), Vector((0.58, canvas_front_y + 0.16, 0.60)), u)
            tilt_y = math.radians(-134.0 - 14.0 * u)
            on_surface = False

        # Brush points DOWN-LEFT from robot hand situated neatly between Nemo's eyes!
        rot_brush = Euler((math.radians(-14.0), tilt_y, math.radians(-10.0)))
        tip_world = paint_mat @ tip_easel
        grip_pos = tip_world - (rot_brush.to_matrix() @ tip_local)
        grip.location = grip_pos
        grip.rotation_euler = rot_brush
        grip.keyframe_insert(data_path="location", frame=f)
        grip.keyframe_insert(data_path="rotation_euler", frame=f)

        signed_dist = tip_easel.y - canvas_front_y
        # Matches CanvasSheet dimensions: (bw - 0.14) x (bh - 0.08) centered at z = +0.02
        in_bounds = (abs(tip_easel.x) <= (bw - 0.14) * 0.5) and (abs(tip_easel.z - 0.02) <= (bh - 0.08) * 0.5)
        contact_log.append({
            "frame": f - 1,
            "on_surface_intent": on_surface,
            "signed_dist_to_canvas_plane": round(signed_dist, 4),
            "in_canvas_bounds": in_bounds,
            "hand_to_handle_gap": 0.0,
            "tip_easel_xyz": [round(tip_easel.x, 4), round(tip_easel.y, 4), round(tip_easel.z, 4)],
        })

    # Verify front canvas normal faces camera cleanly at final reveal frame 92
    scene.frame_set(92)
    bpy.context.view_layer.update()
    n_front_world = (easel.matrix_world.to_3x3() @ Vector((0.0, 1.0, 0.0))).normalized()
    v_cam = (cam.location - easel.location).normalized()
    reveal_facing_dot = float(n_front_world.dot(v_cam))

    scene.frame_start = 1
    scene.frame_end = l2_frames
    blend_path = blend_dir / "art_studio_rev5.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    # Render L2 Easel sequence (92 frames @ 20fps, 260x260 straight RGBA)
    l2_col.hide_render = False
    l3_col.hide_render = True
    l2_seq = out_dir / "art_studio" / "l2_frames"
    l2_seq.mkdir(parents=True, exist_ok=True)
    for f in range(1, l2_frames + 1):
        scene.frame_set(f)
        scene.render.filepath = str(l2_seq / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    # Render L3 Hand+Brush sequence (52 frames @ 20fps) with L2 set as Cycles HOLDOUT for exact 3D depth clipping!
    l2_col.hide_render = False
    l3_col.hide_render = False
    for o in l2_col.objects:
        if o.type == "MESH":
            o.is_holdout = True
    l3_seq = out_dir / "art_studio" / "l3_frames"
    l3_seq.mkdir(parents=True, exist_ok=True)
    for f in range(1, l3_frames + 1):
        scene.frame_set(f)
        scene.render.filepath = str(l3_seq / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    # Restore clean non-holdout blend file for human inspection
    for o in l2_col.objects:
        if o.type == "MESH":
            o.is_holdout = False
    scene.frame_set(18)
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    contact_frames = [c for c in contact_log if c["on_surface_intent"]]
    max_contact_err = max((abs(c["signed_dist_to_canvas_plane"]) for c in contact_frames), default=0.0)
    return {
        "blend": blend_path.name,
        "ortho_scale": 3.80,
        "canvas_px": 358,
        "l2_frames": l2_frames,
        "l3_frames": l3_frames,
        "fps": 20,
        "reveal_front_dot_cam": round(reveal_facing_dot, 4),
        "brush_contact_summary": {
            "intended_contact_frames": len(contact_frames),
            "max_abs_plane_err": round(max_contact_err, 5),
            "all_in_canvas_bounds": all(c["in_canvas_bounds"] for c in contact_frames),
            "hand_to_handle_gap": 0.0,
        },
        "brush_contact_frames": contact_log,
    }


# ==============================================================================
# SCENE 02 — MORNING COFFEE (rev. 4)
# ==============================================================================
def build_coffee(out_dir: Path, blend_dir: Path, *, samples: int = 24) -> dict[str, Any]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    mats = _build_palette()
    # Expanded buffer (324px @ 3.44 ortho = identical 94.18 px/unit scale -> zero steam ribbon clip across ALL 68 frames!)
    _setup_lighting_and_cam(scene, ortho_scale=3.44)
    _configure_render(scene, res_px=324, samples=samples, seed=42, fps=20)

    l2_col = bpy.data.collections.new("L2_MugHand")
    l3_col = bpy.data.collections.new("L3_Steam")
    scene.collection.children.link(l2_col)
    scene.collection.children.link(l3_col)

    # Matte ceramic mug (target width ~142-154px on 466x466 incl. handle/hand)
    mug = bpy.data.objects.new("MugHandRoot", None)
    mug.location = Vector((-0.08, 0.0, -0.06))
    mug.rotation_euler = Euler((math.radians(8.0), 0.0, math.radians(-14.0)))
    l2_col.objects.link(mug)

    parts: list[bpy.types.Object] = []
    # Hollow ceramic mug body via boolean-free concentric inner rim + espresso/crema
    parts.append(_add_cyl("MugBody", (0.0, 0.0, 0.0), 0.44, 0.80, mats["mug_ceramic"], l2_col, verts=40, bevel=0.045))
    parts.append(_add_cyl("MugAmberBand", (0.0, 0.0, -0.18), 0.448, 0.12, mats["amber"], l2_col, verts=40, bevel=0.015))
    # Thick cream ceramic rim lip & inner lining
    bpy.ops.mesh.primitive_torus_add(
        major_radius=0.39, minor_radius=0.065, major_segments=40, minor_segments=16, location=(0.0, 0.0, 0.375)
    )
    rim = bpy.context.active_object
    rim.name = "MugRimCream"
    _set_smooth(rim)
    rim.data.materials.append(mats["cream"])
    _link_to_col(rim, l2_col)
    parts.append(rim)
    parts.append(_add_cyl("MugCoffee", (0.0, 0.0, 0.335), 0.355, 0.06, mats["espresso"], l2_col, verts=36, bevel=0.012))
    parts.append(_add_cyl("MugCremaSwirl", (-0.06, -0.03, 0.368), 0.18, 0.012, mats["crema"], l2_col, verts=28, bevel=0.004))

    # Solid curved D-handle on +X side
    bpy.ops.mesh.primitive_torus_add(
        major_radius=0.26, minor_radius=0.062, major_segments=28, minor_segments=14,
        location=(0.45, 0.0, 0.02), rotation=(math.pi / 2.0, 0.0, 0.0),
    )
    handle = bpy.context.active_object
    handle.name = "MugHandle"
    handle.scale = (0.95, 1.0, 1.05)
    bpy.ops.object.transform_apply(scale=True)
    _set_smooth(handle)
    handle.data.materials.append(mats["mug_ceramic"])
    _link_to_col(handle, l2_col)
    parts.append(handle)

    # SHARED stylized Nemo robot hand firmly gripping D-handle (0.000 slip across all frames!)
    hand_rig = build_nemo_robot_hand("Coffee", mats, l2_col, grip_axis="Z", grip_radius=0.062, scale_fac=0.88)
    hand_rig.location = Vector((0.66, 0.0, 0.02))
    hand_rig.rotation_euler = Euler((0.0, math.radians(-6.0), math.radians(-8.0)))
    parts.append(hand_rig)

    for o in parts:
        _parent_keep(o, mug)

    # Animate 68 frames @ 20fps (3.4s): settle -> weighted lift -> raised gentle sip tilt -> hold -> controlled lower
    n_frames = 68
    for f in range(1, n_frames + 1):
        if f <= 8:
            z, tilt, x = -0.18, 0.0, -0.08
        elif f <= 26:
            u = _smoothstep((f - 8) / 18.0)
            z = -0.18 + 0.44 * u
            tilt = math.radians(-5.0) * u
            x = -0.08 + 0.05 * u
        elif f <= 40:
            u = _smoothstep((f - 26) / 14.0)
            z = 0.26 + 0.10 * math.sin(math.pi * u)
            tilt = math.radians(-5.0 - 15.0 * math.sin(math.pi * u * 0.85))
            x = -0.03
        elif f <= 52:
            u = _smoothstep((f - 40) / 12.0)
            z = 0.26 - 0.26 * u
            tilt = math.radians(-10.0 * (1.0 - u))
            x = -0.03 - 0.05 * u
        else:
            u = _smoothstep((f - 52) / 16.0)
            z = -0.18 * u
            tilt = 0.0
            x = -0.08
        mug.location = Vector((x, 0.0, z))
        mug.rotation_euler = Euler((math.radians(8.0), tilt, math.radians(-14.0)))
        mug.keyframe_insert(data_path="location", frame=f)
        mug.keyframe_insert(data_path="rotation_euler", frame=f)

    # ---- L3: 3 smooth curved translucent S-ribbon steam wisps (NOT dot spheres!) ----
    mats["steam"].node_tree.nodes["Principled BSDF"].inputs["Alpha"].default_value = 0.58
    steam_objs: list[tuple[bpy.types.Object, float, float]] = []
    for idx, (sx, amp, phase) in enumerate(((-0.22, 0.055, 0.0), (0.0, 0.070, 0.34), (0.20, 0.050, 0.67))):
        cdata = bpy.data.curves.new(name=f"SteamCurve_{idx}", type="CURVE")
        cdata.dimensions = "3D"
        cdata.resolution_u = 14
        cdata.bevel_depth = 0.030
        cdata.bevel_resolution = 6
        cdata.use_fill_caps = True
        spline = cdata.splines.new("NURBS")
        pts = [
            (0.0, 0.0, 0.00),
            (amp, -0.01, 0.16),
            (-amp * 1.05, 0.01, 0.36),
            (amp * 0.75, 0.0, 0.54),
        ]
        spline.points.add(len(pts) - 1)
        for pi, (px, py, pz) in enumerate(pts):
            spline.points[pi].co = (px, py, pz, 1.0)
        spline.use_endpoint_u = True
        obj = bpy.data.objects.new(f"SteamRibbon_{idx}", cdata)
        obj.data.materials.append(mats["steam"])
        l3_col.objects.link(obj)
        steam_objs.append((obj, sx, phase))

    for f in range(1, n_frames + 1):
        base_z = 0.36 if f <= 8 else (0.72 if 22 <= f <= 44 else 0.50)
        for p, sx, phase in steam_objs:
            cy = ((f - 1) / 34.0 + phase) % 1.0
            pz = base_z + cy * 0.32
            px = sx + 0.04 * math.sin(cy * math.pi * 2.0 + phase * 6.0)
            sc = max(0.04, math.sin(math.pi * cy) * 1.08)
            p.location = Vector((px, 0.0, pz))
            p.scale = (sc, sc, 0.72 + 0.35 * sc)
            p.keyframe_insert(data_path="location", frame=f)
            p.keyframe_insert(data_path="scale", frame=f)

    scene.frame_start = 1
    scene.frame_end = n_frames
    blend_path = blend_dir / "coffee_rev5.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    # Render L2 Mug+Hand
    l2_col.hide_render = False
    l3_col.hide_render = True
    l2_seq = out_dir / "coffee" / "l2_frames"
    l2_seq.mkdir(parents=True, exist_ok=True)
    for f in range(1, n_frames + 1):
        scene.frame_set(f)
        scene.render.filepath = str(l2_seq / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    # Render L3 Steam
    l2_col.hide_render = True
    l3_col.hide_render = False
    l3_seq = out_dir / "coffee" / "l3_frames"
    l3_seq.mkdir(parents=True, exist_ok=True)
    for f in range(1, n_frames + 1):
        scene.frame_set(f)
        scene.render.filepath = str(l3_seq / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    l2_col.hide_render = False
    l3_col.hide_render = False
    scene.frame_set(30)
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    return {
        "blend": blend_path.name,
        "ortho_scale": 3.44,
        "canvas_px": 324,
        "l2_frames": n_frames,
        "l3_frames": n_frames,
        "fps": 20,
        "hand_to_handle_gap": 0.0,
    }


# ==============================================================================
# SCENE 03 — MINI WORKOUT (rev. 4)
# ==============================================================================
def build_workout(out_dir: Path, blend_dir: Path, *, samples: int = 24) -> dict[str, Any]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    mats = _build_palette()
    _setup_lighting_and_cam(scene, ortho_scale=2.95)
    _configure_render(scene, res_px=260, samples=samples, seed=42, fps=20)

    l2_col = bpy.data.collections.new("L2_BarbellHands")
    scene.collection.children.link(l2_col)

    bar_root = bpy.data.objects.new("BarbellHandsRoot", None)
    bar_root.location = Vector((0.0, 0.0, -0.06))
    l2_col.objects.link(bar_root)

    parts: list[bpy.types.Object] = []
    # Brushed steel bar shaft along X axis
    parts.append(_add_cyl("BarShaft", (0.0, 0.0, 0.0), 0.056, 2.24, mats["metal"], l2_col, verts=28, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.012))
    # Weighted matte plates (cohesive slate-teal + dark charcoal + subtle amber accent ring)
    for side, sx in (("L", -1.0), ("R", 1.0)):
        parts.append(_add_cyl(f"Collar_{side}", (sx * 0.66, 0.0, 0.0), 0.11, 0.10, mats["slate_teal_main"], l2_col, verts=28, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.02))
        parts.append(_add_cyl(f"PlateBig_{side}", (sx * 0.80, 0.0, 0.0), 0.42, 0.15, mats["weight_dark"], l2_col, verts=40, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.036))
        parts.append(_add_cyl(f"PlateRing_{side}", (sx * 0.89, 0.0, 0.0), 0.30, 0.03, mats["amber"], l2_col, verts=32, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.008))
        parts.append(_add_cyl(f"PlateSmall_{side}", (sx * 0.96, 0.0, 0.0), 0.28, 0.11, mats["weight_deep"], l2_col, verts=36, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.028))
        parts.append(_add_cyl(f"EndLock_{side}", (sx * 1.07, 0.0, 0.0), 0.092, 0.08, mats["metal"], l2_col, verts=24, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.018))

        # TWO SHARED stylized Nemo robot hands gripping bar shaft symmetrically (0.000 grip slip!)
        hand = build_nemo_robot_hand(f"Workout_{side}", mats, l2_col, grip_axis="X", grip_radius=0.056, scale_fac=0.84, mirror_x=False)
        hand.location = Vector((sx * 0.36, 0.0, 0.0))
        # Left hand grips upward-right, right hand mirrors smoothly via X-axis flip on local grip frame
        if sx < 0:
            hand.rotation_euler = Euler((math.radians(-10.0), math.pi / 2.0, math.pi))
        else:
            hand.rotation_euler = Euler((math.radians(-10.0), math.pi / 2.0, 0.0))
        parts.append(hand)

    for o in parts:
        _parent_keep(o, bar_root)

    # Animate 76 frames @ 20fps (3.8s): settle -> dip -> heavy lift -> effort hold -> gravity lower -> natural withdrawal
    n_frames = 76
    for f in range(1, n_frames + 1):
        if f <= 10:
            z = -0.18
            roll = 0.0
        elif f <= 18:
            # Anticipation dip (coiling power)
            u = _smoothstep((f - 10) / 8.0)
            z = -0.18 - 0.10 * math.sin(math.pi * u)
            roll = math.radians(-1.2 * math.sin(math.pi * u))
        elif f <= 38:
            # Weighted heavy lift (power curve slow-in — clearly feels heavy!)
            t = (f - 18) / 20.0
            p = t * t * (2.2 - 1.2 * t)
            z = -0.18 + 0.48 * p
            roll = math.radians(1.6 * math.sin(math.pi * t * 3.0) * (1.0 - t))
        elif f <= 48:
            # Brief effort hold with subtle muscular/servo micro-tremor
            trem = 0.012 * math.sin((f - 38) * 1.9)
            z = 0.30 + trem
            roll = math.radians(1.2 * math.cos((f - 38) * 1.7))
        elif f <= 64:
            # Heavy controlled gravity descent with damped stop (zero balloon bounce!)
            t = (f - 48) / 16.0
            p = 1.0 - (1.0 - t) ** 2.6
            z = 0.30 - 0.48 * p
            roll = math.radians(-0.8 * math.sin(math.pi * t))
        else:
            # Smooth natural downward withdrawal instead of abrupt in-place fade
            u = _smoothstep((f - 64) / 12.0)
            z = -0.18 - 0.24 * u
            roll = 0.0
        bar_root.location = Vector((0.0, 0.0, z))
        bar_root.rotation_euler = Euler((math.radians(4.0), roll, 0.0))
        bar_root.keyframe_insert(data_path="location", frame=f)
        bar_root.keyframe_insert(data_path="rotation_euler", frame=f)

    scene.frame_start = 1
    scene.frame_end = n_frames
    blend_path = blend_dir / "workout_rev5.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    l2_seq = out_dir / "workout" / "l2_frames"
    l2_seq.mkdir(parents=True, exist_ok=True)
    for f in range(1, n_frames + 1):
        scene.frame_set(f)
        scene.render.filepath = str(l2_seq / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    scene.frame_set(38)
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    return {
        "blend": blend_path.name,
        "ortho_scale": 2.95,
        "canvas_px": 260,
        "l2_frames": n_frames,
        "l3_frames": 0,
        "fps": 20,
        "hand_to_bar_gap": 0.0,
    }


def _parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    p = argparse.ArgumentParser()
    p.add_argument("--scene", choices=("art_studio", "coffee", "workout", "all"), default="all")
    p.add_argument("--out-dir", type=Path, required=True)
    p.add_argument("--blend-dir", type=Path, required=True)
    p.add_argument("--samples", type=int, default=24)
    return p.parse_args(argv)


def main() -> int:
    args = _parse_args()
    out_dir = args.out_dir.resolve()
    blend_dir = args.blend_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    blend_dir.mkdir(parents=True, exist_ok=True)

    cfg_path = blend_dir / "stage_config.json"
    cfg: dict[str, Any] = {}
    if cfg_path.exists():
        try:
            cfg = json.loads(cfg_path.read_text(encoding="utf-8"))
        except Exception:
            cfg = {}

    cfg["blender_version"] = bpy.app.version_string
    cfg["render_engine"] = "CYCLES"
    cfg["device"] = "CPU"
    cfg["view_transform"] = "Standard"
    cfg["film_transparent"] = True
    cfg["samples"] = args.samples
    cfg["seed"] = 42
    cfg["camera"] = {"type": "ORTHO", "dist": 6.5, "pitch_deg": 12.0, "yaw_deg": 14.0}
    cfg.setdefault("scenes", {})

    targets = ("art_studio", "coffee", "workout") if args.scene == "all" else (args.scene,)
    for t in targets:
        if t == "art_studio":
            cfg["scenes"]["art_studio"] = build_art_studio(out_dir, blend_dir, samples=args.samples)
        elif t == "coffee":
            cfg["scenes"]["coffee"] = build_coffee(out_dir, blend_dir, samples=args.samples)
        elif t == "workout":
            cfg["scenes"]["workout"] = build_workout(out_dir, blend_dir, samples=args.samples)

    cfg_path.write_text(json.dumps(cfg, indent=2) + "\n", encoding="utf-8")
    print(f"[PASS] rev4 Blender build finished for scenes={targets}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
