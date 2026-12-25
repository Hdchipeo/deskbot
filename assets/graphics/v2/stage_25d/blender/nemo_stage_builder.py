"""Canonical Blender 5.3.1 Stylized 2.5D Stage builder for Nemo Graphics V2 (rev. 2).

Builds:
  - nemo_stage_template.blend (fixed ortho camera, 3-point matte stage lighting, palette)
  - scene_01_coffee.blend     (p001 matte ceramic mug + steam curls + weighted lift)
  - scene_02_workout.blend    (p089 matte barbell + minimal robot hands + heavy lift)
  - scene_03_art_studio.blend (stage_s03_art_studio wooden easel + brush + painting reveal)

All geometry is original procedural low/mid-poly with soft bevels and matte/satin shaders.
Zero eyes are baked into prop assets; props output straight RGBA PNG frames with transparent bg.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Euler, Vector


def _hex_to_rgba(hex_str: str, alpha: float = 1.0) -> tuple[float, float, float, float]:
    h = hex_str.lstrip("#")
    r, g, b = (int(h[i : i + 2], 16) / 255.0 for i in (0, 2, 4))

    def srgb_to_lin(c: float) -> float:
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

    return (srgb_to_lin(r), srgb_to_lin(g), srgb_to_lin(b), alpha)


def _clear_scene() -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)


def _set_smooth(obj: bpy.types.Object) -> None:
    if obj.type != "MESH" or not obj.data.polygons:
        return
    obj.data.polygons.foreach_set("use_smooth", [True] * len(obj.data.polygons))
    obj.data.update()


def _add_bevel(obj: bpy.types.Object, width: float = 0.04, segments: int = 3) -> None:
    mod = obj.modifiers.new(name="Bevel", type="BEVEL")
    mod.width = width
    mod.segments = segments
    mod.limit_method = "ANGLE"
    mod.angle_limit = math.radians(32.0)


def _make_mat(
    name: str,
    color_hex: str,
    *,
    roughness: float = 0.72,
    metallic: float = 0.0,
    specular: float = 0.28,
    alpha: float = 1.0,
    emission_strength: float = 0.0,
) -> bpy.types.Material:
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    nt = mat.node_tree
    bsdf = next(n for n in nt.nodes if n.type == "BSDF_PRINCIPLED")
    rgba = _hex_to_rgba(color_hex, alpha=1.0)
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
    if alpha < 0.999 and hasattr(mat, "blend_method"):
        mat.blend_method = "BLEND"
    return mat


def _build_palette() -> dict[str, bpy.types.Material]:
    return {
        "teal": _make_mat("Nemo_Matte_Teal", "#248FAD", roughness=0.68, specular=0.30),
        "teal_dark": _make_mat("Nemo_Deep_Teal", "#145A73", roughness=0.72, specular=0.25),
        "cyan": _make_mat("Nemo_Cyan_Accent", "#35DCFF", roughness=0.58, specular=0.32, emission_strength=0.14),
        "cream": _make_mat("Nemo_Warm_Cream", "#EDE6D8", roughness=0.74, specular=0.24),
        "espresso": _make_mat("Nemo_Espresso", "#4A2410", roughness=0.55, specular=0.34),
        "crema": _make_mat("Nemo_Crema", "#D9923B", roughness=0.68, specular=0.28),
        "amber": _make_mat("Nemo_Matte_Amber", "#F0A830", roughness=0.66, specular=0.28),
        "coral": _make_mat("Nemo_Muted_Coral", "#E85D75", roughness=0.68, specular=0.28),
        "mint": _make_mat("Nemo_Mint_Accent", "#38C994", roughness=0.66, specular=0.28),
        "wood": _make_mat("Nemo_Beechwood", "#C79563", roughness=0.78, specular=0.20),
        "wood_dark": _make_mat("Nemo_Beechwood_Dark", "#8F633B", roughness=0.80, specular=0.18),
        "slate": _make_mat("Nemo_Slate_Metal", "#5B6F7D", roughness=0.46, metallic=0.24, specular=0.36),
        "steam": _make_mat("Nemo_Steam_Soft", "#E6F7FC", roughness=0.88, specular=0.10, alpha=0.72, emission_strength=0.18),
        "robot_hand": _make_mat("Nemo_Robot_Hand", "#D8EFF7", roughness=0.64, specular=0.30),
    }


def _configure_render(scene: bpy.types.Scene, *, res_px: int, samples: int = 24, seed: int = 42) -> None:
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
    scene.cycles.transmission_bounces = 2
    scene.cycles.transparent_max_bounces = 6

    scene.render.film_transparent = True
    scene.render.resolution_x = res_px
    scene.render.resolution_y = res_px
    scene.render.resolution_percentage = 100
    scene.render.fps = 20
    scene.render.image_settings.file_format = "PNG"
    scene.render.image_settings.color_mode = "RGBA"
    scene.render.image_settings.color_depth = "8"

    scene.view_settings.view_transform = "Standard"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0


def _setup_stage_rig(scene: bpy.types.Scene, *, ortho_scale: float = 3.2) -> bpy.types.Object:
    # World: transparent dark ambient for subtle contact shading without washing matte tones
    world = bpy.data.worlds.new("NemoStageWorld")
    scene.world = world
    world.use_nodes = True
    bg = next(n for n in world.node_tree.nodes if n.type == "BACKGROUND")
    bg.inputs["Color"].default_value = (0.12, 0.16, 0.20, 1.0)
    bg.inputs["Strength"].default_value = 0.55

    # Canonical fixed orthographic camera (pitched 14 deg down, yawed 16 deg)
    cam_data = bpy.data.cameras.new("StageCam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = ortho_scale
    cam_obj = bpy.data.objects.new("StageCam", cam_data)
    scene.collection.objects.link(cam_obj)
    dist = 6.5
    pitch = math.radians(14.0)
    yaw = math.radians(16.0)
    cam_pos = Vector((
        dist * math.sin(yaw) * math.cos(pitch),
        -dist * math.cos(yaw) * math.cos(pitch),
        dist * math.sin(pitch) + 0.12,
    ))
    cam_obj.location = cam_pos
    direction = Vector((0.0, 0.0, 0.06)) - cam_pos
    cam_obj.rotation_euler = direction.to_track_quat("-Z", "Y").to_euler()
    scene.camera = cam_obj

    def add_area(name: str, loc: tuple[float, float, float], target: tuple[float, float, float], color_hex: str, energy: float, size: float) -> None:
        ld = bpy.data.lights.new(name=name, type="AREA")
        ld.color = _hex_to_rgba(color_hex)[:3]
        ld.energy = energy
        ld.size = size
        lo = bpy.data.objects.new(name, ld)
        lo.location = Vector(loc)
        d = Vector(target) - lo.location
        lo.rotation_euler = d.to_track_quat("-Z", "Y").to_euler()
        scene.collection.objects.link(lo)

    # 3-point soft matte miniature stage lighting (balanced to harmonize with bright AMOLED eyes)
    add_area("KeyLight", (-3.2, -3.4, 4.2), (0.0, 0.0, 0.05), "#FFF7EB", 245.0, 3.2)
    add_area("FillLight", (3.6, -2.6, 2.2), (0.0, 0.0, 0.0), "#C5ECFA", 108.0, 4.2)
    add_area("CyanRimLight", (2.4, 3.2, 2.8), (0.0, 0.0, 0.1), "#35DCFF", 122.0, 2.4)
    return cam_obj


def _make_empty(name: str, loc: tuple[float, float, float] = (0.0, 0.0, 0.0)) -> bpy.types.Object:
    empty = bpy.data.objects.new(name, None)
    empty.location = Vector(loc)
    bpy.context.scene.collection.objects.link(empty)
    return empty


def _parent_keep(child: bpy.types.Object, parent: bpy.types.Object) -> None:
    child.parent = parent
    child.matrix_parent_inverse = parent.matrix_world.inverted()


def _link_mat(obj: bpy.types.Object, mat: bpy.types.Material) -> None:
    if obj.data.materials:
        obj.data.materials[0] = mat
    else:
        obj.data.materials.append(mat)


def _key(obj: bpy.types.Object, frame: int, data_path: str, value) -> None:
    setattr(obj, data_path, value)
    obj.keyframe_insert(data_path=data_path, frame=frame)


def _ease_all_bezier(scene: bpy.types.Scene) -> None:
    for obj in scene.objects:
        if obj.animation_data and obj.animation_data.action:
            act = obj.animation_data.action
            fcurves = getattr(act, "fcurves", None)
            if fcurves:
                for fc in fcurves:
                    for kp in fc.keyframe_points:
                        kp.interpolation = "BEZIER"
                        kp.handle_left_type = "AUTO_CLAMPED"
                        kp.handle_right_type = "AUTO_CLAMPED"


def _add_rounded_box(name: str, loc: tuple[float, float, float], scale: tuple[float, float, float], mat: bpy.types.Material, bevel_w: float = 0.04) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = scale
    bpy.ops.object.transform_apply(scale=True)
    _add_bevel(obj, width=bevel_w, segments=3)
    _set_smooth(obj)
    _link_mat(obj, mat)
    return obj


def _add_cyl(name: str, loc: tuple[float, float, float], radius: float, depth: float, mat: bpy.types.Material, verts: int = 32, rot=(0.0, 0.0, 0.0), bevel_w: float = 0.03) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=depth, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    if bevel_w > 0:
        _add_bevel(obj, width=bevel_w, segments=3)
    _set_smooth(obj)
    _link_mat(obj, mat)
    return obj


def _build_coffee_scene(mats: dict[str, bpy.types.Material]) -> tuple[int, int, float]:
    """Scene 01: Original matte 3D ceramic coffee mug with real wall thickness & steam curls."""
    root = _make_empty("MugRoot", (0.0, 0.0, -0.52))

    # Outer hollow ceramic mug (thick rounded rim)
    bpy.ops.mesh.primitive_cylinder_add(vertices=40, radius=0.62, depth=1.06, location=(-0.10, 0.0, 0.20))
    cup = bpy.context.active_object
    cup.name = "MugBody"
    # Carve slight taper via bottom scale + open top face -> solidify for real ceramic thickness
    cup.data.update()
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="DESELECT")
    bpy.ops.object.mode_set(mode="OBJECT")
    for poly in cup.data.polygons:
        if poly.normal.z > 0.9:
            poly.select = True
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.delete(type="ONLY_FACE")
    bpy.ops.object.mode_set(mode="OBJECT")
    solid = cup.modifiers.new("Solidify", "SOLIDIFY")
    solid.thickness = 0.11
    solid.offset = -1.0
    _add_bevel(cup, width=0.045, segments=3)
    _set_smooth(cup)
    _link_mat(cup, mats["teal"])
    _parent_keep(cup, root)

    # Matte warm cream waist sleeve
    band = _add_cyl("MugBand", (-0.10, 0.0, 0.12), 0.635, 0.28, mats["cream"], verts=40, bevel_w=0.025)
    _parent_keep(band, root)

    # Espresso surface + warm crema ring
    coffee = _add_cyl("Espresso", (-0.10, 0.0, 0.62), 0.52, 0.06, mats["espresso"], verts=36, bevel_w=0.015)
    _parent_keep(coffee, root)
    bpy.ops.mesh.primitive_torus_add(major_radius=0.35, minor_radius=0.032, location=(-0.10, 0.0, 0.655), major_segments=32, minor_segments=12)
    crema = bpy.context.active_object
    crema.name = "CremaRing"
    _set_smooth(crema)
    _link_mat(crema, mats["crema"])
    _parent_keep(crema, root)

    # Bold beveled C-handle rotated slightly toward camera
    bpy.ops.mesh.primitive_torus_add(major_radius=0.30, minor_radius=0.092, location=(0.50, 0.0, 0.22), rotation=(math.pi / 2, 0.0, 0.0), major_segments=32, minor_segments=16)
    handle = bpy.context.active_object
    handle.name = "MugHandle"
    _set_smooth(handle)
    _link_mat(handle, mats["teal"])
    _parent_keep(handle, root)

    # Subtle cyan ceramic base accent ring
    base_ring = _add_cyl("MugBaseRim", (-0.10, 0.0, -0.32), 0.56, 0.07, mats["teal_dark"], verts=36, bevel_w=0.025)
    _parent_keep(base_ring, root)

    # 3 soft stylized matte steam wisps rising from inside mug
    steam_objs = []
    for i, sx in enumerate((-0.30, -0.09, 0.12)):
        curve_data = bpy.data.curves.new(f"SteamCurve_{i}", type="CURVE")
        curve_data.dimensions = "3D"
        curve_data.bevel_depth = 0.055 if i == 1 else 0.044
        curve_data.bevel_resolution = 4
        spline = curve_data.splines.new("BEZIER")
        pts = [(0.0, 0.0, 0.0), (0.09, 0.0, 0.22), (-0.08, 0.0, 0.44), (0.05, 0.0, 0.62)]
        spline.bezier_points.add(len(pts) - 1)
        for j, co in enumerate(pts):
            bp = spline.bezier_points[j]
            bp.co = Vector(co)
            bp.handle_left_type = "AUTO"
            bp.handle_right_type = "AUTO"
        so = bpy.data.objects.new(f"Steam_{i}", curve_data)
        so.location = Vector((sx, 0.0, 0.72 + (i == 1) * 0.08))
        bpy.context.scene.collection.objects.link(so)
        _link_mat(so, mats["steam"])
        _parent_keep(so, root)
        steam_objs.append(so)

    # Animation: 52 frames @ 20fps (2.6s) — anticipation dip -> weighted lift -> warm hold -> settle
    frames = 52
    _key(root, 1, "location", Vector((0.0, 0.0, -0.56)))
    _key(root, 8, "location", Vector((0.0, 0.0, -0.64)))
    _key(root, 22, "location", Vector((0.0, 0.0, -0.32)))
    _key(root, 36, "location", Vector((0.0, 0.0, -0.34)))
    _key(root, 52, "location", Vector((0.0, 0.0, -0.54)))

    _key(root, 1, "rotation_euler", Euler((0.0, 0.0, 0.0)))
    _key(root, 8, "rotation_euler", Euler((0.03, 0.0, 0.0)))
    _key(root, 22, "rotation_euler", Euler((-0.07, 0.05, -0.04)))
    _key(root, 36, "rotation_euler", Euler((-0.05, 0.04, -0.03)))
    _key(root, 52, "rotation_euler", Euler((0.0, 0.0, 0.0)))

    for i, so in enumerate(steam_objs):
        phase = i * 5
        base_z = 0.62 + (i == 1) * 0.05
        _key(so, 1, "location", Vector((so.location.x, 0.0, base_z - 0.14)))
        _key(so, 1, "scale", Vector((0.45, 0.45, 0.28)))
        _key(so, 14 + phase, "location", Vector((so.location.x + 0.05, 0.0, base_z + 0.08)))
        _key(so, 14 + phase, "scale", Vector((0.95, 0.95, 0.85)))
        _key(so, 34 + phase, "location", Vector((so.location.x - 0.04, 0.0, base_z + 0.22)))
        _key(so, 34 + phase, "scale", Vector((0.88, 0.88, 0.90)))
        _key(so, 52, "location", Vector((so.location.x, 0.0, base_z + 0.30)))
        _key(so, 52, "scale", Vector((0.35, 0.35, 0.25)))

    _ease_all_bezier(bpy.context.scene)
    hero_frame = 26
    return frames, hero_frame, 3.15


def _build_workout_scene(mats: dict[str, bpy.types.Material]) -> tuple[int, int, float]:
    """Scene 02: Original stylized matte miniature barbell + chunky Nemo robot hands."""
    root = _make_empty("BarbellRoot", (0.0, 0.0, -0.42))

    # Satin slate cylindrical barbell bar
    bar = _add_cyl("BarbellBar", (0.0, 0.0, 0.0), 0.10, 2.65, mats["slate"], verts=28, rot=(0.0, math.pi / 2, 0.0), bevel_w=0.02)
    _parent_keep(bar, root)

    # Chunky beveled matte weight plates on left & right + amber collar rings
    for side in (-1.0, 1.0):
        inner_plate = _add_cyl(f"PlateInner_{side}", (side * 0.92, 0.0, 0.0), 0.56, 0.24, mats["teal"], verts=16, rot=(0.0, math.pi / 2, 0.0), bevel_w=0.055)
        outer_plate = _add_cyl(f"PlateOuter_{side}", (side * 1.18, 0.0, 0.0), 0.40, 0.18, mats["teal_dark"], verts=16, rot=(0.0, math.pi / 2, 0.0), bevel_w=0.045)
        collar = _add_cyl(f"Collar_{side}", (side * 0.74, 0.0, 0.0), 0.17, 0.11, mats["amber"], verts=20, rot=(0.0, math.pi / 2, 0.0), bevel_w=0.025)
        cap = _add_cyl(f"Cap_{side}", (side * 1.32, 0.0, 0.0), 0.16, 0.12, mats["cyan"], verts=20, rot=(0.0, math.pi / 2, 0.0), bevel_w=0.03)
        for o in (inner_plate, outer_plate, collar, cap):
            _parent_keep(o, root)

        # Minimal chunky Nemo robot mitten hand gripping the bar (original rounded pill geometry)
        palm = _add_rounded_box(f"HandPalm_{side}", (side * 0.42, -0.06, -0.02), (0.34, 0.30, 0.30), mats["robot_hand"], bevel_w=0.09)
        cuff = _add_rounded_box(f"HandCuff_{side}", (side * 0.42, 0.02, -0.22), (0.28, 0.24, 0.16), mats["teal_dark"], bevel_w=0.05)
        thumb = _add_rounded_box(f"HandThumb_{side}", (side * 0.25, -0.14, 0.06), (0.14, 0.18, 0.16), mats["robot_hand"], bevel_w=0.05)
        for o in (palm, cuff, thumb):
            _parent_keep(o, root)

    # Animation: 56 frames @ 20fps (2.8s) — heavy preload dip -> weighted lift -> proud peak hold -> controlled lower
    frames = 56
    _key(root, 1, "location", Vector((0.0, 0.0, -0.44)))
    _key(root, 10, "location", Vector((0.0, 0.0, -0.58)))  # weighted anticipation dip
    _key(root, 24, "location", Vector((0.0, 0.0, 0.34)))   # strong lift with natural foreground occlusion
    _key(root, 28, "location", Vector((0.0, 0.0, 0.28)))   # heavy overshoot settle
    _key(root, 40, "location", Vector((0.0, 0.0, 0.31)))   # proud hold
    _key(root, 56, "location", Vector((0.0, 0.0, -0.44)))  # controlled lower

    _key(root, 1, "rotation_euler", Euler((0.0, 0.0, 0.0)))
    _key(root, 10, "rotation_euler", Euler((0.06, 0.0, 0.0)))
    _key(root, 24, "rotation_euler", Euler((-0.05, 0.03, 0.02)))
    _key(root, 28, "rotation_euler", Euler((-0.03, -0.02, -0.01)))
    _key(root, 40, "rotation_euler", Euler((-0.02, 0.0, 0.0)))
    _key(root, 56, "rotation_euler", Euler((0.0, 0.0, 0.0)))

    _ease_all_bezier(bpy.context.scene)
    hero_frame = 32
    return frames, hero_frame, 3.05


def _build_art_studio_scene(mats: dict[str, bpy.types.Material]) -> tuple[int, int, float]:
    """Scene 03: Miniature 3D tilted wooden tabletop easel + animated brush + progressive strokes."""
    root = _make_empty("EaselRoot", (0.0, 0.0, -0.10))

    # A-frame beechwood legs (angled slightly back showing real 3D side depth)
    for side in (-1.0, 1.0):
        leg = _add_rounded_box(f"EaselLeg_{side}", (side * 0.44, 0.05, -0.12), (0.12, 0.11, 1.56), mats["wood_dark"], bevel_w=0.025)
        leg.rotation_euler = Euler((math.radians(-10.0), side * math.radians(-10.0), 0.0))
        _parent_keep(leg, root)
    # Rear support strut visible in 3/4 profile
    back_leg = _add_rounded_box("EaselBackLeg", (0.0, 0.48, -0.18), (0.12, 0.11, 1.48), mats["wood_dark"], bevel_w=0.025)
    back_leg.rotation_euler = Euler((math.radians(26.0), 0.0, 0.0))
    _parent_keep(back_leg, root)

    # Shelf ledge + tilted framed canvas board
    board_grp = _make_empty("CanvasGroup", (0.0, -0.06, 0.16))
    board_grp.rotation_euler = Euler((math.radians(-10.0), 0.0, 0.0))
    _parent_keep(board_grp, root)

    ledge = _add_rounded_box("EaselLedge", (0.0, -0.12, -0.52), (1.42, 0.24, 0.10), mats["wood"], bevel_w=0.025)
    _parent_keep(ledge, board_grp)
    frame_box = _add_rounded_box("CanvasFrame", (0.0, 0.03, 0.0), (1.36, 0.12, 1.04), mats["wood"], bevel_w=0.035)
    _parent_keep(frame_box, board_grp)
    canvas = _add_rounded_box("CanvasSurface", (0.0, -0.035, 0.0), (1.16, 0.04, 0.86), mats["cream"], bevel_w=0.015)
    _parent_keep(canvas, board_grp)

    # 3 crisp painted shapes on the canvas that reveal sequentially as the brush paints!
    stroke_cyan = _add_rounded_box("ArtStrokeCyan", (-0.18, -0.062, -0.14), (0.58, 0.025, 0.14), mats["teal"], bevel_w=0.012)
    stroke_amber = _add_cyl("ArtStrokeSun", (0.28, -0.064, 0.18), 0.15, 0.03, mats["amber"], verts=24, rot=(math.pi / 2, 0.0, 0.0), bevel_w=0.01)
    stroke_coral = _add_rounded_box("ArtStrokeCoral", (-0.18, -0.062, 0.12), (0.38, 0.025, 0.11), mats["coral"], bevel_w=0.012)
    for o in (stroke_cyan, stroke_amber, stroke_coral):
        _parent_keep(o, board_grp)

    # Animated stylized 3D paintbrush (teal handle, slate ferrule, coral bristles)
    brush = _make_empty("BrushRoot", (-0.52, -0.34, -0.12))
    handle = _add_cyl("BrushHandle", (0.0, 0.0, 0.42), 0.055, 0.88, mats["teal"], verts=18, bevel_w=0.015)
    ferrule = _add_cyl("BrushFerrule", (0.0, 0.0, -0.06), 0.064, 0.18, mats["slate"], verts=18, bevel_w=0.015)
    bpy.ops.mesh.primitive_cone_add(vertices=20, radius1=0.078, radius2=0.015, depth=0.26, location=(0.0, 0.0, -0.26), rotation=(math.pi, 0.0, 0.0))
    tip = bpy.context.active_object
    tip.name = "BrushTip"
    _set_smooth(tip)
    _link_mat(tip, mats["coral"])
    for o in (handle, ferrule, tip):
        _parent_keep(o, brush)
    brush.rotation_euler = Euler((math.radians(38.0), math.radians(-28.0), math.radians(16.0)))
    _parent_keep(brush, root)

    # Animation: 60 frames @ 20fps (3.0s) — easel settles -> 3 brush strokes reveal art -> brush pulls aside -> admire hold
    frames = 60
    _key(root, 1, "location", Vector((0.0, 0.0, -0.26)))
    _key(root, 8, "location", Vector((0.0, 0.0, -0.08)))
    _key(root, 12, "location", Vector((0.0, 0.0, -0.10)))
    _key(root, 60, "location", Vector((0.0, 0.0, -0.10)))

    # Stroke reveals via scale keyframes
    def reveal(obj: bpy.types.Object, f_start: int, f_end: int) -> None:
        _key(obj, 1, "scale", Vector((0.001, 1.0, 0.001)))
        _key(obj, f_start, "scale", Vector((0.001, 1.0, 0.001)))
        _key(obj, f_end, "scale", Vector((1.0, 1.0, 1.0)))
        _key(obj, frames, "scale", Vector((1.0, 1.0, 1.0)))

    reveal(stroke_cyan, 14, 24)
    reveal(stroke_coral, 26, 35)
    reveal(stroke_amber, 37, 45)

    # Brush sweeping across the canvas then pulling neatly aside
    brush_keys = [
        (1,  Vector((-0.78, -0.44, 0.24)), Euler((math.radians(36), math.radians(-26), math.radians(14)))),
        (12, Vector((-0.44, -0.22, 0.06)), Euler((math.radians(48), math.radians(-22), math.radians(10)))),
        (24, Vector((0.12, -0.22, 0.06)),  Euler((math.radians(46), math.radians(-16), math.radians(8)))),
        (26, Vector((-0.36, -0.22, 0.30)), Euler((math.radians(48), math.radians(-26), math.radians(12)))),
        (35, Vector((0.02, -0.22, 0.30)),  Euler((math.radians(46), math.radians(-18), math.radians(8)))),
        (37, Vector((0.28, -0.22, 0.36)),  Euler((math.radians(48), math.radians(-20), math.radians(10)))),
        (45, Vector((0.32, -0.26, 0.42)),  Euler((math.radians(44), math.radians(-14), math.radians(12)))),
        (54, Vector((0.86, -0.36, 0.14)),  Euler((math.radians(30), math.radians(-38), math.radians(24)))),
        (60, Vector((0.88, -0.36, 0.12)),  Euler((math.radians(30), math.radians(-38), math.radians(24)))),
    ]
    for f_no, loc, rot in brush_keys:
        _key(brush, f_no, "location", loc)
        _key(brush, f_no, "rotation_euler", rot)

    _ease_all_bezier(bpy.context.scene)
    hero_frame = 42
    return frames, hero_frame, 2.75


def _parse_args() -> argparse.Namespace:
    argv = sys.argv
    if "--" in argv:
        argv = argv[argv.index("--") + 1 :]
    else:
        argv = []
    parser = argparse.ArgumentParser()
    parser.add_argument("--out-dir", type=Path, required=True)
    parser.add_argument("--blend-dir", type=Path, required=True)
    parser.add_argument("--samples", type=int, default=20)
    return parser.parse_args(argv)


def main() -> int:
    args = _parse_args()
    out_dir = args.out_dir.resolve()
    blend_dir = args.blend_dir.resolve()
    out_dir.mkdir(parents=True, exist_ok=True)
    blend_dir.mkdir(parents=True, exist_ok=True)

    # 1. Save canonical empty stage template
    _clear_scene()
    _configure_render(bpy.context.scene, res_px=160, samples=args.samples, seed=42)
    _setup_stage_rig(bpy.context.scene, ortho_scale=3.2)
    _build_palette()
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_dir / "nemo_stage_template.blend"))

    scenes_meta = {}
    builders = [
        ("p001", "scene_01_coffee", 128, _build_coffee_scene),
        ("p089", "scene_02_workout", 160, _build_workout_scene),
        ("stage_s03_art_studio", "scene_03_art_studio", 160, _build_art_studio_scene),
    ]

    for prop_id, blend_name, native_px, builder_fn in builders:
        _clear_scene()
        scene = bpy.context.scene
        mats = _build_palette()
        frames, hero_frame, ortho_scale = builder_fn(mats)
        _setup_stage_rig(scene, ortho_scale=ortho_scale)
        _configure_render(scene, res_px=native_px, samples=args.samples, seed=42)
        scene.frame_start = 1
        scene.frame_end = frames

        blend_path = blend_dir / f"{blend_name}.blend"
        bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

        # Render full animation sequence at native_px
        seq_dir = out_dir / prop_id / "frames"
        seq_dir.mkdir(parents=True, exist_ok=True)
        for f in range(1, frames + 1):
            scene.frame_set(f)
            scene.render.filepath = str(seq_dir / f"frame_{f - 1:04d}.png")
            bpy.ops.render.render(write_still=True)

        # Render hero still at 64, 96, 128, 160px
        hero_dir = out_dir / prop_id / "hero"
        hero_dir.mkdir(parents=True, exist_ok=True)
        scene.frame_set(hero_frame)
        for sz in (64, 96, 128, 160):
            scene.render.resolution_x = sz
            scene.render.resolution_y = sz
            scene.render.filepath = str(hero_dir / f"{prop_id}_{sz}.png")
            bpy.ops.render.render(write_still=True)

        scenes_meta[prop_id] = {
            "blend": blend_path.name,
            "native_px": native_px,
            "frames": frames,
            "fps": 20,
            "hero_frame": hero_frame,
            "ortho_scale": ortho_scale,
            "samples": args.samples,
            "seed": 42,
        }

    cfg = {
        "blender_version": bpy.app.version_string,
        "render_engine": "CYCLES",
        "device": "CPU",
        "view_transform": "Standard",
        "film_transparent": True,
        "seed": 42,
        "scenes": scenes_meta,
    }
    (blend_dir / "stage_config.json").write_text(json.dumps(cfg, indent=2) + "\n", encoding="utf-8")
    print("[PASS] Blender stage pilot complete:", json.dumps(cfg))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
