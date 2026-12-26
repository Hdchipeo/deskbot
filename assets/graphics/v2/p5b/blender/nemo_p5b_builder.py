"""Unified Blender 5.3.1 builder for Nemo Graphics V2 — P5-B Signature Canary.

Reuses Rev.4's EXACT camera (ORTHO dist=6.5, pitch=12 deg, yaw=14 deg), 3-point matte
studio lighting, 20-color palette, Standard/None color management, and shared
`build_nemo_robot_hand` rig so all P5-B props and scenes match Rev.4 seamlessly.

Targets:
  --target props            Render 12 standalone 256x256 RGBA hero props
  --target s03_coding       Render s03_coding L2 (108f) + L3 (59f) @ 20 fps (320x320)
  --target s08_bedtime      Render s08_bedtime L2 (101f) @ 20 fps (320x320)
  --target s02_drink_water  Render s02_drink_water L2 (60f) @ 20 fps (320x320)
  --target all              Run all of the above
"""

from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path
from typing import Any

import bpy
from mathutils import Euler, Vector


# ==============================================================================
# Verbatim Rev.4 Stage Utilities (camera, lighting, palette, shared robot hand)
# ==============================================================================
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
    transmission: float = 0.0,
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
    if transmission > 0.0 and "Transmission Weight" in bsdf.inputs:
        bsdf.inputs["Transmission Weight"].default_value = transmission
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
        "cyan_subtle": _make_mat("CyanSubtleAccent", "#35DCFF", roughness=0.55, specular=0.32, emission_strength=0.14),
        "cyan_screen": _make_mat("CyanScreen", "#35DCFF", roughness=0.42, specular=0.20, emission_strength=0.45),
        "cream": _make_mat("CreamMatte", "#F2ECE0", roughness=0.74, specular=0.22),
        "canvas_sky": _make_mat("CanvasSkyWash", "#DCEEF5", roughness=0.78, specular=0.18),
        "glass_clear": _make_mat("GlassClear", "#DCEEF5", roughness=0.18, specular=0.45, alpha=0.36),
        "water_teal": _make_mat("WaterTeal", "#2B8CA8", roughness=0.25, specular=0.42, alpha=0.88, emission_strength=0.05),
        "sun_gold": _make_mat("SunGold", "#F4B63D", roughness=0.64, specular=0.24, emission_strength=0.06),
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
        "check_glow": _make_mat("CheckGlow", "#35DCFF", roughness=0.48, specular=0.30, emission_strength=0.22),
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
    rot: tuple[float, float, float] = (0.0, 0.0, 0.0),
) -> bpy.types.Object:
    bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=16, radius=radius, location=loc, rotation=rot)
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
    """Shared stylized Nemo matte robot hand rig (verbatim from Rev.4)."""
    hand_root = bpy.data.objects.new(f"{prefix}_HandRoot", None)
    col.objects.link(hand_root)
    sx = -1.0 if mirror_x else 1.0
    r = grip_radius

    palm = _add_box(f"{prefix}_Palm", (sx * (0.14 + r), 0.05, -0.02), (0.34, 0.27, 0.42), mats["hand"], col, bevel=0.10)
    cuff = _add_cyl(
        f"{prefix}_Cuff",
        (sx * (0.30 + r), 0.06, -0.24),
        0.15, 0.21, mats["cuff"], col, verts=24,
        rot=(0.0, sx * math.radians(66.0), 0.0), bevel=0.036,
    )
    ring = _add_cyl(
        f"{prefix}_CuffRing",
        (sx * (0.24 + r), 0.055, -0.17),
        0.156, 0.038, mats["cyan_subtle"], col, verts=24,
        rot=(0.0, sx * math.radians(66.0), 0.0), bevel=0.01,
    )
    f1 = _add_box(f"{prefix}_Finger1", (sx * 0.015, -(r + 0.01), 0.115), (0.25 + r * 0.8, 0.145, 0.108), mats["hand"], col, bevel=0.042)
    f2 = _add_box(f"{prefix}_Finger2", (sx * 0.015, -(r + 0.01), -0.015), (0.26 + r * 0.8, 0.145, 0.108), mats["hand"], col, bevel=0.042)
    f3 = _add_box(f"{prefix}_Finger3", (sx * 0.015, -(r + 0.01), -0.145), (0.24 + r * 0.8, 0.140, 0.104), mats["hand"], col, bevel=0.040)
    thumb = _add_box(
        f"{prefix}_Thumb",
        (sx * 0.035, r + 0.025, 0.145),
        (0.21, 0.145, 0.112), mats["hand"], col, bevel=0.042,
        rot=(0.0, sx * math.radians(16.0), 0.0),
    )

    for o in (palm, cuff, ring, f1, f2, f3, thumb):
        _parent_keep(o, hand_root)
    hand_root.scale = (scale_fac, scale_fac, scale_fac)
    if grip_axis == "X":
        hand_root.rotation_euler = Euler((0.0, math.pi / 2.0, 0.0))
    return hand_root


def _configure_render(scene: bpy.types.Scene, *, res_px: int, samples: int = 16, seed: int = 42, fps: int = 20) -> None:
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


def _setup_lighting_and_cam(scene: bpy.types.Scene, ortho_scale: float = 2.60) -> bpy.types.Object:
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


def _back_out(t: float, s: float = 1.65) -> float:
    t = max(0.0, min(1.0, t))
    u = t - 1.0
    return 1.0 + u * u * ((s + 1.0) * u + s)


def _fresh_scene(res_px: int, samples: int, ortho_scale: float = 2.60):
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = bpy.context.scene
    mats = _build_palette()
    _setup_lighting_and_cam(sc, ortho_scale=ortho_scale)
    _configure_render(sc, res_px=res_px, samples=samples, seed=42, fps=20)
    return sc, mats


# ==============================================================================
# Reusable 2.5D Prop Assemblies
# ==============================================================================
def _build_laptop(mats, col, *, lid_open_rad: float = math.radians(-104.0)):
    root = bpy.data.objects.new("LaptopRoot", None)
    col.objects.link(root)

    # Base deck (matte slate-teal outer, cream palmrest inset)
    base = _add_box("LapBase", (0.0, 0.0, -0.22), (1.68, 1.06, 0.14), mats["slate_teal_main"], col, bevel=0.045)
    deck = _add_box("LapDeck", (0.0, -0.02, -0.145), (1.46, 0.84, 0.03), mats["slate_teal_deep"], col, bevel=0.02)
    pad = _add_box("LapTrackpad", (0.0, -0.34, -0.132), (0.42, 0.20, 0.018), mats["metal"], col, bevel=0.012)
    _parent_keep(base, root)
    _parent_keep(deck, root)
    _parent_keep(pad, root)

    # Chunky readable keycaps (3 rows)
    keys = []
    for r_i, ky in enumerate((0.18, 0.02, -0.13)):
        cols = 7 if r_i < 2 else 5
        span = 1.24 if r_i < 2 else 1.18
        kw = (span / cols) * 0.82
        for c_i in range(cols):
            kx = -span * 0.5 + (c_i + 0.5) * (span / cols)
            is_enter = (r_i == 1 and c_i == cols - 1)
            kmat = mats["amber"] if is_enter else mats["cream"]
            k = _add_box(f"Key_{r_i}_{c_i}", (kx, ky, -0.118), (kw, 0.115, 0.045), kmat, col, bevel=0.015)
            _parent_keep(k, root)
            keys.append((k, is_enter))

    # Hinge pivot at back edge of base
    hinge = bpy.data.objects.new("LapHinge", None)
    hinge.location = Vector((0.0, 0.46, -0.16))
    col.objects.link(hinge)
    _parent_keep(hinge, root)
    h_bar = _add_cyl("HingeBar", (0.0, 0.46, -0.16), 0.055, 1.08, mats["weight_dark"], col, rot=(0.0, math.pi / 2.0, 0.0), bevel=0.012)
    _parent_keep(h_bar, root)

    # Lid mesh built upright in hinge local frame (open 0 deg = flat forward -Y, 90 deg = vertical +Z)
    lid_shell = _add_box("LapLid", (0.0, -0.49, 0.06), (1.68, 0.98, 0.10), mats["slate_teal_main"], col, bevel=0.042)
    lid_back_badge = _add_cyl("LapLogo", (0.0, -0.49, 0.115), 0.14, 0.025, mats["cyan_subtle"], col, verts=24, bevel=0.008)
    scr_bezel = _add_box("LapBezel", (0.0, -0.49, 0.005), (1.46, 0.80, 0.03), mats["slate_teal_deep"], col, bevel=0.02)
    scr_glow = _add_box("LapScreen", (0.0, -0.49, -0.012), (1.36, 0.70, 0.018), mats["weight_deep"], col, bevel=0.01)
    # Bold abstract code bars visible on open lid (-Z local face)
    c1 = _add_box("Code1", (-0.30, -0.70, -0.026), (0.50, 0.075, 0.014), mats["cyan_screen"], col, bevel=0.006)
    c2 = _add_box("Code2", (0.18, -0.70, -0.026), (0.36, 0.075, 0.014), mats["cream"], col, bevel=0.006)
    c3 = _add_box("Code3", (-0.14, -0.55, -0.026), (0.68, 0.075, 0.014), mats["sun_gold"], col, bevel=0.006)
    c4 = _add_box("Code4", (-0.22, -0.40, -0.026), (0.44, 0.075, 0.014), mats["coral"], col, bevel=0.006)
    c5 = _add_box("Code5", (0.20, -0.40, -0.026), (0.30, 0.075, 0.014), mats["cyan_screen"], col, bevel=0.006)
    # Re-parent cleanly from origin to hinge at (0,0,0) local
    for o in (lid_shell, lid_back_badge, scr_bezel, scr_glow, c1, c2, c3, c4, c5):
        o.parent = hinge
        o.matrix_parent_inverse.identity()
    hinge.rotation_euler = Euler((lid_open_rad, 0.0, 0.0))
    return root, hinge, keys, (c1, c2, c3, c4, c5)


def _build_bug(mats, col):
    root = bpy.data.objects.new("CodeBugRoot", None)
    col.objects.link(root)
    body = _add_sphere("BugBody", (0.0, 0.0, 0.0), 0.34, mats["coral"], col, scale=(1.15, 0.92, 0.72))
    shell_line = _add_box("BugSeam", (0.0, -0.02, 0.19), (0.045, 0.56, 0.08), mats["weight_dark"], col, bevel=0.015)
    head = _add_sphere("BugHead", (0.0, -0.34, -0.04), 0.18, mats["weight_dark"], col, scale=(1.05, 0.95, 0.85))
    eye_l = _add_sphere("BugEyeL", (-0.09, -0.46, 0.04), 0.065, mats["cream"], col)
    eye_r = _add_sphere("BugEyeR", (0.09, -0.46, 0.04), 0.065, mats["cream"], col)
    pup_l = _add_sphere("BugPupL", (-0.09, -0.51, 0.04), 0.032, mats["weight_deep"], col)
    pup_r = _add_sphere("BugPupR", (0.09, -0.51, 0.04), 0.032, mats["weight_deep"], col)
    spot_l = _add_sphere("BugSpotL", (-0.18, 0.04, 0.16), 0.085, mats["sun_gold"], col, scale=(1.0, 1.0, 0.45))
    spot_r = _add_sphere("BugSpotR", (0.18, -0.05, 0.16), 0.085, mats["sun_gold"], col, scale=(1.0, 1.0, 0.45))
    ant_l = _add_cyl("BugAntL", (-0.10, -0.46, 0.18), 0.022, 0.24, mats["amber"], col, rot=(math.radians(-35), math.radians(-22), 0.0), bevel=0.008)
    ant_r = _add_cyl("BugAntR", (0.10, -0.46, 0.18), 0.022, 0.24, mats["amber"], col, rot=(math.radians(-35), math.radians(22), 0.0), bevel=0.008)
    legs = []
    for side in (-1.0, 1.0):
        for ly in (-0.18, 0.0, 0.18):
            lg = _add_cyl(
                f"BugLeg_{int(side)}_{ly:.2f}",
                (side * 0.40, ly, -0.10),
                0.032, 0.26, mats["weight_dark"], col,
                rot=(0.0, side * math.radians(65), 0.0), bevel=0.01,
            )
            _parent_keep(lg, root)
            legs.append((lg, side, ly))
    for o in (body, shell_line, head, eye_l, eye_r, pup_l, pup_r, spot_l, spot_r, ant_l, ant_r):
        _parent_keep(o, root)
    return root, legs


def _build_check_badge(mats, col):
    root = bpy.data.objects.new("CheckBadgeRoot", None)
    col.objects.link(root)
    disk = _add_cyl("ChkDisk", (0.0, 0.0, 0.0), 0.56, 0.16, mats["check_glow"], col, verts=36, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.04)
    rim = _add_cyl("ChkRim", (0.0, 0.03, 0.0), 0.58, 0.10, mats["slate_teal_deep"], col, verts=36, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.03)
    # Chunky 2-bar checkmark facing camera (-Y)
    bar1 = _add_box("ChkBar1", (-0.15, -0.10, -0.06), (0.14, 0.09, 0.34), mats["cream"], col, bevel=0.035, rot=(0.0, math.radians(-42), 0.0))
    bar2 = _add_box("ChkBar2", (0.12, -0.10, 0.04), (0.14, 0.09, 0.58), mats["cream"], col, bevel=0.035, rot=(0.0, math.radians(40), 0.0))
    star = _add_sphere("ChkPop", (0.48, -0.10, 0.44), 0.11, mats["sun_gold"], col)
    for o in (disk, rim, bar1, bar2, star):
        _parent_keep(o, root)
    return root


def _build_water_glass(mats, col, *, water_level: float = 0.78):
    glass_root = bpy.data.objects.new("GlassRoot", None)
    col.objects.link(glass_root)
    # Outer glass tumbler shell + thick cream-tinted rim + base disk
    shell = _add_cyl("GlassBody", (0.0, 0.0, 0.0), 0.40, 0.96, mats["glass_clear"], col, verts=32, bevel=0.03)
    rim = _add_cyl("GlassRim", (0.0, 0.0, 0.47), 0.41, 0.06, mats["canvas_sky"], col, verts=32, bevel=0.02)
    base = _add_cyl("GlassBase", (0.0, 0.0, -0.44), 0.36, 0.12, mats["canvas_sky"], col, verts=32, bevel=0.03)
    # World-horizontal liquid mesh (separately oriented so meniscus stays level!)
    water = _add_cyl("WaterCore", (0.0, 0.0, -0.34 + 0.34 * water_level), 0.34, 0.68 * max(0.12, water_level), mats["water_teal"], col, verts=28, bevel=0.025)
    meniscus = _add_cyl("WaterTop", (0.0, 0.0, -0.34 + 0.68 * water_level), 0.342, 0.04, mats["cyan_subtle"], col, verts=28, bevel=0.015)
    for o in (shell, rim, base):
        _parent_keep(o, glass_root)
    return glass_root, water, meniscus


def _build_bed_bundle(mats, col):
    root = bpy.data.objects.new("BedRoot", None)
    col.objects.link(root)
    # Compact cozy bed frame + headboard
    frame = _add_box("BedFrame", (0.0, 0.0, -0.40), (1.96, 1.18, 0.30), mats["slate_teal_deep"], col, bevel=0.06)
    head = _add_box("BedHead", (0.0, 0.48, 0.04), (1.92, 0.22, 0.88), mats["slate_teal_main"], col, bevel=0.08)
    head_trim = _add_box("BedTrim", (0.0, 0.38, 0.38), (1.68, 0.08, 0.10), mats["crema"], col, bevel=0.03)
    mattress = _add_box("Mattress", (0.0, -0.02, -0.22), (1.82, 1.02, 0.20), mats["cream"], col, bevel=0.06)
    pillow = _add_box("Pillow", (-0.02, 0.22, -0.02), (0.96, 0.46, 0.24), mats["cream"], col, bevel=0.10)
    blanket = _add_box("Blanket", (0.0, -0.18, -0.06), (1.84, 0.72, 0.26), mats["slate_teal_main"], col, bevel=0.08)
    fold = _add_box("BlanketFold", (0.0, 0.15, 0.05), (1.86, 0.22, 0.14), mats["canvas_sky"], col, bevel=0.055)
    for o in (frame, head, head_trim, mattress, pillow, blanket, fold):
        _parent_keep(o, root)
    return root, pillow, blanket, fold


def _build_palette_prop(mats, col):
    root = bpy.data.objects.new("PaletteRoot", None)
    col.objects.link(root)
    board = _add_cyl("PalBoard", (0.0, 0.0, 0.0), 0.76, 0.11, mats["cream"], col, verts=32, bevel=0.04)
    board.scale = (1.18, 0.90, 1.0)
    bpy.ops.object.transform_apply(scale=True)
    hole = _add_cyl("PalThumb", (-0.42, -0.22, 0.02), 0.15, 0.14, mats["weight_deep"], col, verts=20, bevel=0.02)
    d1 = _add_sphere("DotGold", (-0.28, 0.28, 0.09), 0.16, mats["sun_gold"], col, scale=(1.1, 1.0, 0.52))
    d2 = _add_sphere("DotCoral", (0.14, 0.34, 0.09), 0.16, mats["coral"], col, scale=(1.05, 1.05, 0.52))
    d3 = _add_sphere("DotTeal", (0.48, 0.10, 0.09), 0.16, mats["wave_teal"], col, scale=(1.0, 1.1, 0.52))
    d4 = _add_sphere("DotCyan", (0.34, -0.28, 0.09), 0.14, mats["cyan_subtle"], col, scale=(1.05, 1.0, 0.52))
    for o in (board, hole, d1, d2, d3, d4):
        _parent_keep(o, root)
    root.rotation_euler = Euler((math.radians(52.0), math.radians(-10.0), math.radians(14.0)))
    return root


# ==============================================================================
# Target 1: 12 Standalone P5-B 2.5D Props (256x256 RGBA)
# ==============================================================================
def render_standalone_props(out_dir: Path, samples: int) -> None:
    p_dir = out_dir / "props"
    p_dir.mkdir(parents=True, exist_ok=True)

    def save(pid: str, res_px: int = 256) -> None:
        bpy.context.scene.render.filepath = str(p_dir / f"{pid}.png")
        bpy.ops.render.render(write_still=True)
        print(f"[PROP_OK] {pid}.png", flush=True)

    # p002 water_glass
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    g, w, m = _build_water_glass(mats, sc.collection, water_level=0.72)
    hand = build_nemo_robot_hand("GHand", mats, sc.collection, grip_radius=0.43, scale_fac=0.78)
    hand.location = Vector((0.08, 0.02, -0.04))
    save("p002")

    # p011 laptop (open upward toward viewer)
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.75)
    root, *_ = _build_laptop(mats, sc.collection, lid_open_rad=math.radians(-104.0))
    root.location = Vector((0.0, 0.0, -0.22))
    root.rotation_euler = Euler((math.radians(4.0), 0.0, math.radians(-12.0)))
    save("p011")

    # p012 keyboard
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    kb = _add_box("KbBody", (0.0, 0.0, -0.06), (1.76, 0.86, 0.16), mats["slate_teal_main"], sc.collection, bevel=0.05)
    for r_i, ky in enumerate((0.20, 0.0, -0.20)):
        cols = 6 if r_i < 2 else 4
        span = 1.44 if r_i < 2 else 1.36
        kw = (span / cols) * 0.80
        for c_i in range(cols):
            kx = -span * 0.5 + (c_i + 0.5) * (span / cols)
            kmat = mats["amber"] if (r_i == 1 and c_i == cols - 1) else (mats["cyan_subtle"] if (r_i == 2 and c_i == 1) else mats["cream"])
            _add_box(f"KB_{r_i}_{c_i}", (kx, ky, 0.05), (kw, 0.14, 0.09), kmat, sc.collection, bevel=0.022)
    bpy.ops.object.empty_add(location=(0, 0, 0))
    empty = bpy.context.active_object
    for o in list(sc.collection.objects):
        if o.type == "MESH":
            _parent_keep(o, empty)
    empty.rotation_euler = Euler((math.radians(38.0), 0.0, math.radians(-12.0)))
    save("p012")

    # p015 code_bug
    sc, mats = _fresh_scene(256, samples, ortho_scale=1.65)
    b, _ = _build_bug(mats, sc.collection)
    b.rotation_euler = Euler((math.radians(24.0), math.radians(-8.0), math.radians(-22.0)))
    save("p015")

    # p042 pencil
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.20)
    pr = bpy.data.objects.new("PencilRoot", None)
    sc.collection.objects.link(pr)
    shaft = _add_cyl("PenShaft", (0.0, 0.0, 0.0), 0.15, 1.36, mats["sun_gold"], sc.collection, verts=6, bevel=0.022)
    ferr = _add_cyl("PenFerr", (0.0, 0.0, 0.72), 0.156, 0.16, mats["metal"], sc.collection, verts=24, bevel=0.015)
    eras = _add_cyl("PenEras", (0.0, 0.0, 0.87), 0.148, 0.18, mats["coral"], sc.collection, verts=24, bevel=0.04)
    wood = _add_cyl("PenWood", (0.0, 0.0, -0.78), 0.145, 0.28, mats["crema"], sc.collection, verts=24, bevel=0.01)
    # Taper wood + lead tip
    bpy.ops.mesh.primitive_cone_add(vertices=24, radius1=0.145, radius2=0.02, depth=0.34, location=(0.0, 0.0, -0.85), rotation=(math.pi, 0.0, 0.0))
    cone = bpy.context.active_object
    cone.data.materials.append(mats["crema"])
    _set_smooth(cone)
    bpy.ops.mesh.primitive_cone_add(vertices=20, radius1=0.055, radius2=0.008, depth=0.13, location=(0.0, 0.0, -0.96), rotation=(math.pi, 0.0, 0.0))
    tip = bpy.context.active_object
    tip.data.materials.append(mats["weight_dark"])
    _set_smooth(tip)
    bpy.data.objects.remove(wood, do_unlink=True)
    for o in (shaft, ferr, eras, cone, tip):
        _parent_keep(o, pr)
    pr.rotation_euler = Euler((math.radians(18.0), math.radians(42.0), math.radians(-16.0)))
    save("p042")

    # p045 palette
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.25)
    _build_palette_prop(mats, sc.collection)
    save("p045")

    # p061 heart
    sc, mats = _fresh_scene(256, samples, ortho_scale=1.95)
    hr = bpy.data.objects.new("HeartRoot", None)
    sc.collection.objects.link(hr)
    lobe_l = _add_sphere("HeartL", (-0.28, 0.0, 0.20), 0.36, mats["coral"], sc.collection, scale=(1.0, 0.72, 1.0))
    lobe_r = _add_sphere("HeartR", (0.28, 0.0, 0.20), 0.36, mats["coral"], sc.collection, scale=(1.0, 0.72, 1.0))
    bot = _add_box("HeartBot", (0.0, 0.0, -0.14), (0.64, 0.44, 0.64), mats["coral"], sc.collection, bevel=0.15, rot=(0.0, math.radians(45.0), 0.0))
    hl = _add_sphere("HeartHi", (-0.30, -0.22, 0.30), 0.12, mats["cream"], sc.collection, scale=(1.2, 0.45, 0.8))
    for o in (lobe_l, lobe_r, bot, hl):
        _parent_keep(o, hr)
    hr.rotation_euler = Euler((0.0, 0.0, math.radians(-6.0)))
    save("p061")

    # p062 star
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.05)
    sr = bpy.data.objects.new("StarRoot", None)
    sc.collection.objects.link(sr)
    core = _add_cyl("StarCore", (0.0, 0.0, 0.0), 0.34, 0.22, mats["sun_gold"], sc.collection, verts=10, rot=(math.pi / 2.0, 0.0, 0.0), bevel=0.05)
    _parent_keep(core, sr)
    for k in range(5):
        ang = math.radians(k * 72.0)
        arm = _add_sphere(
            f"StarArm_{k}",
            (math.sin(ang) * 0.44, 0.0, math.cos(ang) * 0.44),
            0.22, mats["sun_gold"], sc.collection,
            scale=(0.82, 0.56, 1.38),
            rot=(0.0, ang, 0.0),
        )
        _parent_keep(arm, sr)
    save("p062")

    # p068 exclamation
    sc, mats = _fresh_scene(256, samples, ortho_scale=1.95)
    er = bpy.data.objects.new("ExclRoot", None)
    sc.collection.objects.link(er)
    stem = _add_box("ExclStem", (0.0, 0.0, 0.20), (0.30, 0.24, 0.88), mats["amber"], sc.collection, bevel=0.09)
    dot = _add_sphere("ExclDot", (0.0, 0.0, -0.52), 0.19, mats["coral"], sc.collection, scale=(1.0, 0.85, 1.0))
    for o in (stem, dot):
        _parent_keep(o, er)
    er.rotation_euler = Euler((0.0, math.radians(-10.0), math.radians(-6.0)))
    save("p068")

    # p081 bed
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.75)
    bed, *_ = _build_bed_bundle(mats, sc.collection)
    bed.rotation_euler = Euler((math.radians(8.0), 0.0, math.radians(-10.0)))
    save("p081")

    # p082 pillow
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.10)
    pil = _add_box("PillowHero", (0.0, 0.0, 0.0), (1.36, 0.86, 0.36), mats["cream"], sc.collection, bevel=0.14)
    seam = _add_box("PillowTrim", (0.0, 0.0, 0.0), (1.42, 0.90, 0.06), mats["canvas_sky"], sc.collection, bevel=0.025)
    _parent_keep(seam, pil)
    pil.rotation_euler = Euler((math.radians(34.0), math.radians(-6.0), math.radians(-12.0)))
    save("p082")

    # p083 blanket
    sc, mats = _fresh_scene(256, samples, ortho_scale=2.35)
    br = bpy.data.objects.new("BlanketRoot", None)
    sc.collection.objects.link(br)
    b1 = _add_box("BnkBot", (0.0, 0.0, -0.18), (1.56, 1.02, 0.24), mats["slate_teal_deep"], sc.collection, bevel=0.08)
    b2 = _add_box("BnkMid", (0.0, -0.02, 0.04), (1.52, 0.98, 0.22), mats["slate_teal_main"], sc.collection, bevel=0.08)
    b3 = _add_box("BnkTop", (0.0, 0.06, 0.24), (1.48, 0.84, 0.18), mats["canvas_sky"], sc.collection, bevel=0.07)
    for o in (b1, b2, b3):
        _parent_keep(o, br)
    br.rotation_euler = Euler((math.radians(24.0), 0.0, math.radians(-12.0)))
    save("p083")


# ==============================================================================
# Target 2: s03_coding L2 (108f) + L3 (59f: bug -> checkmark) @ 20 fps
# ==============================================================================
def render_s03_coding(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s03_coding" / "l2_frames"
    l3_dir = out_dir / "s03_coding" / "l3_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    l3_dir.mkdir(parents=True, exist_ok=True)

    sc, mats = _fresh_scene(300, samples, ortho_scale=2.82)
    root, hinge, keys, code_bars = _build_laptop(mats, sc.collection, lid_open_rad=0.0)
    root.location = Vector((0.0, 0.0, -0.26))
    root.rotation_euler = Euler((math.radians(4.0), 0.0, math.radians(-10.0)))
    key_rest_z = {k: k.location.z for k, _ in keys}

    n_l2 = 108  # 5400 ms @ 20fps (240..5640 ms)
    for i in range(n_l2):
        t_ms = 240.0 + i * 50.0
        # Hinge open 240..840, close 5040..5600 (negative X opens -Y lid UPWARD facing camera!)
        if t_ms < 840.0:
            open_u = _smoothstep((t_ms - 240.0) / 600.0)
        elif t_ms > 5040.0:
            open_u = 1.0 - _smoothstep((t_ms - 5040.0) / 560.0)
        else:
            open_u = 1.0
        hinge.rotation_euler = Euler((-open_u * math.radians(104.0), 0.0, 0.0))

        # Typing subtle key bounce 840..2160
        for idx, (k, is_enter) in enumerate(keys):
            dz = 0.0
            if 840.0 <= t_ms <= 2160.0 and not is_enter:
                phase = ((t_ms - 840.0) * 0.018 + idx * 1.37) % (2.0 * math.pi)
                if phase < 0.7:
                    dz = -0.028 * math.sin(phase / 0.7 * math.pi)
            if is_enter and 3180.0 <= t_ms <= 3400.0:
                dz = -0.048 * math.sin((t_ms - 3180.0) / 220.0 * math.pi)
            k.location.z = key_rest_z[k] + dz

        # Gentle chassis recoil on decisive Enter hit
        dip = 0.0
        if 3190.0 <= t_ms <= 3420.0:
            dip = -0.055 * math.sin((t_ms - 3190.0) / 230.0 * math.pi)
        root.location = Vector((0.0, 0.0, -0.26 + dip))

        # Code bars progress reveal during typing
        for bi, cb in enumerate(code_bars):
            vis = 1.0 if t_ms >= 840.0 + bi * 210.0 else 0.15
            cb.scale = (vis, 1.0, 1.0)

        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s03_coding L2 ({n_l2} frames)", flush=True)

    # L3 sequential overlay: 2200..5150 ms -> 59 frames (0..28 bug, 29..30 blank, 31..58 checkmark)
    sc, mats = _fresh_scene(180, samples, ortho_scale=1.95)
    bug, legs = _build_bug(mats, sc.collection)
    chk = _build_check_badge(mats, sc.collection)
    n_l3 = 59
    for i in range(n_l3):
        t_ms = 2200.0 + i * 50.0
        show_bug = t_ms <= 3620.0
        show_chk = t_ms >= 3740.0
        bug.hide_render = not show_bug
        for c in bug.children:
            c.hide_render = not show_bug
        chk.hide_render = not show_chk
        for c in chk.children:
            c.hide_render = not show_chk

        if show_bug:
            if t_ms < 2700.0:
                u = _smoothstep((t_ms - 2200.0) / 500.0)
                bx, bz = -0.65 + 0.65 * u, -0.30 + 0.36 * u
                yaw = math.radians(-18.0 + 28.0 * u)
            elif t_ms < 3210.0:
                u = (t_ms - 2700.0) / 510.0
                bx, bz = 0.08 * math.sin(u * math.pi * 2.0), 0.06 + 0.04 * math.sin(u * math.pi * 4.0)
                yaw = math.radians(10.0 + 14.0 * math.sin(u * math.pi * 2.0))
            else:
                u = _smoothstep((t_ms - 3210.0) / 400.0)
                bx, bz = 0.95 * u, 0.06 + 0.55 * u
                yaw = math.radians(52.0)
            bug.location = Vector((bx, 0.0, bz))
            bug.rotation_euler = Euler((math.radians(24.0), 0.0, yaw))
            wiggle = math.sin(t_ms * 0.045) * 0.14
            for lg, side, ly in legs:
                lg.rotation_euler = Euler((wiggle * side, side * math.radians(65.0), 0.0))

        if show_chk:
            u = _back_out((t_ms - 3740.0) / 360.0)
            s = max(0.08, u * 0.95)
            chk.scale = (s, s, s)
            chk.location = Vector((0.0, 0.0, 0.08))
            chk.rotation_euler = Euler((0.0, 0.0, math.radians(-6.0 * (1.0 - min(1.0, (t_ms - 3740.0) / 360.0)))))

        sc.render.filepath = str(l3_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s03_coding L3 ({n_l3} frames)", flush=True)


# ==============================================================================
# Target 3: s08_bedtime L2 (101f) @ 20 fps (L3 Zzz animated from p080 SVG!)
# ==============================================================================
def render_s08_bedtime(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s08_bedtime" / "l2_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    sc, mats = _fresh_scene(300, samples, ortho_scale=3.24)
    bed, pillow, blanket, fold = _build_bed_bundle(mats, sc.collection)
    bed.location = Vector((0.0, 0.0, -0.06))
    bed.rotation_euler = Euler((math.radians(8.0), 0.0, math.radians(-8.0)))
    pil_base_z = pillow.location.z
    bnk_base_y = blanket.location.y
    fld_base_y = fold.location.y

    n_l2 = 101  # 5050 ms @ 20fps (350..5350 ms)
    for i in range(n_l2):
        t_ms = 350.0 + i * 50.0
        # Pillow gentle squash settle around 1180 ms
        sq = 0.0
        if 1050.0 <= t_ms <= 1650.0:
            sq = 0.14 * math.sin(_smoothstep((t_ms - 1050.0) / 600.0) * math.pi)
        pillow.scale = (1.0 + sq * 0.4, 1.0 + sq * 0.3, 1.0 - sq)
        pillow.location.z = pil_base_z - sq * 0.08

        # Blanket pulls smoothly upward 1620..2450 ms, then calm slow breathing
        if t_ms < 1620.0:
            tuck = 0.0
        elif t_ms < 2450.0:
            tuck = _smoothstep((t_ms - 1620.0) / 830.0)
        else:
            tuck = 1.0
        breath = 0.0
        if t_ms > 2450.0:
            breath = 0.04 * math.sin((t_ms - 2450.0) / 1450.0 * math.pi * 2.0)
        blanket.location.y = bnk_base_y + tuck * 0.22
        fold.location.y = fld_base_y + tuck * 0.22
        blanket.scale = (1.0, 1.0, 1.0 + breath * 1.8)
        fold.location.z = 0.05 + breath * 0.28

        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s08_bedtime L2 ({n_l2} frames)", flush=True)


# ==============================================================================
# Target 4: s02_drink_water L2 (60f) @ 20 fps
# ==============================================================================
def render_s02_drink_water(out_dir: Path, samples: int) -> None:
    l2_dir = out_dir / "s02_drink_water" / "l2_frames"
    l2_dir.mkdir(parents=True, exist_ok=True)
    sc, mats = _fresh_scene(280, samples, ortho_scale=2.55)
    glass, water, meniscus = _build_water_glass(mats, sc.collection, water_level=0.80)
    hand = build_nemo_robot_hand("WaterHand", mats, sc.collection, grip_radius=0.43, scale_fac=0.78)
    _parent_keep(hand, glass)
    hand.location = Vector((0.08, 0.02, -0.04))

    n_l2 = 60  # 3000 ms @ 20fps (320..3270 ms)
    for i in range(n_l2):
        t_ms = 320.0 + i * 50.0
        # Lift 320..920, tilt sip 920..1820, cheers mini-toast 1950..2650, lower 2650..3270
        if t_ms < 920.0:
            u = _smoothstep((t_ms - 320.0) / 600.0)
            z = -0.32 + 0.34 * u
            tilt = 0.0
            lvl = 0.80
        elif t_ms < 1820.0:
            u = _smoothstep((t_ms - 920.0) / 450.0) if t_ms < 1370.0 else 1.0 - _smoothstep((t_ms - 1370.0) / 450.0)
            z = 0.02 + 0.16 * u
            tilt = math.radians(-28.0 * u)
            drain_u = _smoothstep((t_ms - 1020.0) / 720.0)
            lvl = 0.80 - 0.36 * drain_u
        elif t_ms < 2650.0:
            u = math.sin(_smoothstep((t_ms - 1950.0) / 700.0) * math.pi) if t_ms >= 1950.0 else 0.0
            z = 0.02 + 0.22 * u
            tilt = math.radians(8.0 * u)
            lvl = 0.44
        else:
            u = _smoothstep((t_ms - 2650.0) / 620.0)
            z = 0.02 - 0.34 * u
            tilt = 0.0
            lvl = 0.44

        glass.location = Vector((-0.08, 0.0, z))
        glass.rotation_euler = Euler((0.0, tilt, 0.0))
        # Keep water visually horizontal & anchored inside tumbler bottom
        water.location = Vector((-0.08 + math.sin(tilt) * 0.06, 0.0, z - 0.34 + 0.34 * lvl))
        water.scale = (1.0, 1.0, max(0.18, lvl / 0.80))
        water.rotation_euler = Euler((0.0, 0.0, 0.0))
        meniscus.location = Vector((-0.08 + math.sin(tilt) * 0.08, 0.0, z - 0.34 + 0.68 * lvl))
        meniscus.rotation_euler = Euler((0.0, 0.0, 0.0))

        sc.render.filepath = str(l2_dir / f"frame_{i:04d}.png")
        bpy.ops.render.render(write_still=True)
    print(f"[SCENE_OK] s02_drink_water L2 ({n_l2} frames)", flush=True)


def main() -> int:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--target", choices=("props", "s03_coding", "s08_bedtime", "s02_drink_water", "all"), default="all")
    ap.add_argument("--out-dir", type=Path, required=True)
    ap.add_argument("--samples", type=int, default=16)
    args = ap.parse_args(argv)
    args.out_dir.mkdir(parents=True, exist_ok=True)

    if args.target in ("props", "all"):
        render_standalone_props(args.out_dir, args.samples)
    if args.target in ("s03_coding", "all"):
        render_s03_coding(args.out_dir, args.samples)
    if args.target in ("s08_bedtime", "all"):
        render_s08_bedtime(args.out_dir, args.samples)
    if args.target in ("s02_drink_water", "all"):
        render_s02_drink_water(args.out_dir, args.samples)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
