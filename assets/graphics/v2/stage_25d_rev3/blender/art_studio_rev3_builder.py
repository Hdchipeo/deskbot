"""Blender 5.3.1 Stage Composition Rework (rev. 3) — Scene 03 Mini Art Studio ONLY.

Renders two independent straight-RGBA layers under one fixed near-orthographic camera:
  - L2: 3/4 back-facing wooden drawing board & easel (clearly angled toward Nemo's eyes)
  - L3: Stylized Nemo matte robot hand firmly gripping a paintbrush (2 weighted strokes)

Saves art_studio_rev3.blend and stage_config.json for exact reproducibility.
Zero eyes are baked into either layer.
"""

from __future__ import annotations

import argparse
import json
import math
import sys
from pathlib import Path

import bpy
from mathutils import Euler, Vector


def _hex_to_rgba(hex_str: str) -> tuple[float, float, float, float]:
    h = hex_str.lstrip("#")
    r, g, b = (int(h[i : i + 2], 16) / 255.0 for i in (0, 2, 4))

    def srgb_to_lin(c: float) -> float:
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4

    return (srgb_to_lin(r), srgb_to_lin(g), srgb_to_lin(b), 1.0)


def _set_smooth(obj: bpy.types.Object) -> None:
    if obj.type != "MESH" or not obj.data.polygons:
        return
    obj.data.polygons.foreach_set("use_smooth", [True] * len(obj.data.polygons))
    obj.data.update()


def _add_bevel(obj: bpy.types.Object, width: float = 0.035, segments: int = 3) -> None:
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
) -> bpy.types.Material:
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    bsdf = next(n for n in mat.node_tree.nodes if n.type == "BSDF_PRINCIPLED")
    rgba = _hex_to_rgba(hex_str)
    bsdf.inputs["Base Color"].default_value = rgba
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = specular
    if emission_strength > 0.0 and "Emission Color" in bsdf.inputs:
        bsdf.inputs["Emission Color"].default_value = rgba
        bsdf.inputs["Emission Strength"].default_value = emission_strength
    return mat


def _build_palette() -> dict[str, bpy.types.Material]:
    return {
        "board_back": _make_mat("BoardBack_SlateTeal", "#1D6885", roughness=0.72, specular=0.28),
        "board_recess": _make_mat("BoardRecess_DeepTeal", "#14495F", roughness=0.76, specular=0.22),
        "wood": _make_mat("Beechwood", "#CCA070", roughness=0.76, specular=0.22),
        "wood_dark": _make_mat("BeechwoodDark", "#93653C", roughness=0.80, specular=0.18),
        "amber": _make_mat("AmberClamp", "#F2AD35", roughness=0.62, specular=0.30),
        "cyan": _make_mat("CyanPaint", "#35DCFF", roughness=0.58, specular=0.32, emission_strength=0.16),
        "coral": _make_mat("CoralPaint", "#EE6179", roughness=0.62, specular=0.30),
        "cream": _make_mat("CanvasPeekCream", "#F0EAE0", roughness=0.74, specular=0.22),
        "hand": _make_mat("NemoRobotHand", "#DFF3FA", roughness=0.62, specular=0.30),
        "cuff": _make_mat("NemoRobotCuff", "#166885", roughness=0.66, specular=0.28),
        "brush_wood": _make_mat("BrushHandleTeal", "#248FAD", roughness=0.60, specular=0.32),
        "slate": _make_mat("MetalFerrule", "#6B8291", roughness=0.40, metallic=0.35, specular=0.42),
    }


def _link_to_col(obj: bpy.types.Object, col: bpy.types.Collection) -> None:
    for c in list(obj.users_collection):
        c.objects.unlink(obj)
    col.objects.link(obj)


def _add_box(name: str, loc: tuple[float, float, float], scale: tuple[float, float, float], mat: bpy.types.Material, col: bpy.types.Collection, *, bevel: float = 0.025, rot=(0.0, 0.0, 0.0)) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cube_add(size=1.0, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = scale
    bpy.ops.object.transform_apply(scale=True)
    _add_bevel(obj, width=bevel, segments=3)
    _set_smooth(obj)
    obj.data.materials.append(mat)
    _link_to_col(obj, col)
    return obj


def _add_cyl(name: str, loc: tuple[float, float, float], radius: float, depth: float, mat: bpy.types.Material, col: bpy.types.Collection, *, verts: int = 28, rot=(0.0, 0.0, 0.0), bevel: float = 0.018) -> bpy.types.Object:
    bpy.ops.mesh.primitive_cylinder_add(vertices=verts, radius=radius, depth=depth, location=loc, rotation=rot)
    obj = bpy.context.active_object
    obj.name = name
    if bevel > 0.0:
        _add_bevel(obj, width=bevel, segments=3)
    _set_smooth(obj)
    obj.data.materials.append(mat)
    _link_to_col(obj, col)
    return obj


def _parent_keep(child: bpy.types.Object, parent: bpy.types.Object) -> None:
    child.parent = parent
    child.matrix_parent_inverse = parent.matrix_world.inverted()


def _configure_render(scene: bpy.types.Scene, *, res_px: int, samples: int = 24, seed: int = 42) -> None:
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


def _setup_lighting_and_cam(scene: bpy.types.Scene, ortho_scale: float = 2.65) -> bpy.types.Object:
    world = bpy.data.worlds.new("Rev3StageWorld")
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

    area("KeyLight", (-3.2, -3.5, 4.1), (0.0, 0.0, 0.0), "#FFF7EB", 255.0, 3.0)
    area("FillLight", (3.6, -2.5, 2.0), (0.0, 0.0, 0.0), "#C8EEFC", 118.0, 4.0)
    area("CyanRimLight", (2.2, 3.0, 2.8), (0.0, 0.0, 0.05), "#35DCFF", 132.0, 2.2)
    return cam


def _build_l2_easel_back(mats: dict[str, bpy.types.Material], col: bpy.types.Collection) -> bpy.types.Object:
    """Builds 3/4 back-facing wooden drawing board & easel oriented toward Nemo's eyes."""
    root = bpy.data.objects.new("EaselBackRoot", None)
    root.location = Vector((0.0, 0.0, 0.0))
    # Rotate board slightly RIGHT/AWAY (+26 deg yaw, -10 deg tilt) so viewer sees back panel, thickness & side!
    root.rotation_euler = Euler((math.radians(-10.0), math.radians(-4.0), math.radians(24.0)))
    col.objects.link(root)

    # Outer thick beveled wooden frame around the drawing board (sleek landscape proportions fit cleanly inside r=200!)
    bw, bh, bd = 1.84, 1.06, 0.14
    frame_top = _add_box("FrameTop", (0.0, 0.0, bh * 0.5 - 0.06), (bw, bd, 0.12), mats["wood"], col, bevel=0.025)
    frame_bot = _add_box("FrameBot", (0.0, 0.0, -bh * 0.5 + 0.06), (bw, bd, 0.12), mats["wood"], col, bevel=0.025)
    frame_l = _add_box("FrameL", (-bw * 0.5 + 0.06, 0.0, 0.0), (0.12, bd, bh), mats["wood"], col, bevel=0.025)
    frame_r = _add_box("FrameR", (bw * 0.5 - 0.06, 0.0, 0.0), (0.12, bd, bh), mats["wood"], col, bevel=0.025)

    # Recessed matte slate-teal BACK panel facing camera (clear structural difference from front canvas)
    back_panel = _add_box("BackPanel", (0.0, -0.005, 0.0), (bw - 0.18, 0.065, bh - 0.18), mats["board_back"], col, bevel=0.015)
    recess_in = _add_box("BackRecess", (0.0, -0.022, 0.0), (bw - 0.36, 0.04, bh - 0.34), mats["board_recess"], col, bevel=0.012)

    # Subtle cream canvas edge peeking along the FAR (+Y) side so viewer knows the painted side faces Nemo!
    canvas_peek = _add_box("CanvasPeek", (0.0, 0.088, 0.02), (bw - 0.12, 0.035, bh - 0.10), mats["cream"], col, bevel=0.01)

    # Structural wooden back cross-brace + twin vertical support battens + amber top clamp clip
    brace_h = _add_box("BackBraceH", (0.0, -0.058, 0.04), (bw - 0.14, 0.065, 0.10), mats["wood_dark"], col, bevel=0.018)
    rail_l = _add_box("BackRailL", (-0.48, -0.058, -0.06), (0.11, 0.075, bh + 0.14), mats["wood_dark"], col, bevel=0.02)
    rail_r = _add_box("BackRailR", (0.48, -0.058, -0.06), (0.11, 0.075, bh + 0.14), mats["wood_dark"], col, bevel=0.02)
    clamp = _add_box("TopClamp", (0.0, -0.02, bh * 0.5 + 0.03), (0.34, 0.22, 0.12), mats["amber"], col, bevel=0.026)
    clamp_pin = _add_cyl("ClampPin", (0.0, -0.08, bh * 0.5 + 0.04), 0.035, 0.22, mats["slate"], col, rot=(0.0, math.pi / 2, 0.0), bevel=0.01)

    # Angled rear wooden kickstand leg extending toward viewer-lower-center (compact inside r=200!)
    kick_leg = _add_box("RearKickLeg", (0.0, -0.28, -0.22), (0.12, 0.11, 0.78), mats["wood"], col, bevel=0.022, rot=(math.radians(30.0), 0.0, 0.0))

    # Bottom wooden shelf lip + two tiny matte paint pots on the outer ledge
    ledge = _add_box("BottomLedge", (0.0, -0.12, -bh * 0.5 - 0.02), (bw + 0.08, 0.24, 0.10), mats["wood"], col, bevel=0.024)
    pot_cyan = _add_cyl("PaintPotCyan", (0.48, -0.14, -bh * 0.5 + 0.12), 0.11, 0.18, mats["cyan"], col, bevel=0.02)
    pot_coral = _add_cyl("PaintPotCoral", (0.24, -0.14, -bh * 0.5 + 0.11), 0.10, 0.16, mats["coral"], col, bevel=0.02)

    # Brass/amber corner bolts on the back cross-brace for miniature craftsmanship
    bolts = [
        _add_cyl("BoltL", (-0.48, -0.095, 0.04), 0.032, 0.03, mats["amber"], col, rot=(math.pi / 2, 0.0, 0.0), bevel=0.008),
        _add_cyl("BoltR", (0.48, -0.095, 0.04), 0.032, 0.03, mats["amber"], col, rot=(math.pi / 2, 0.0, 0.0), bevel=0.008),
    ]

    for o in (frame_top, frame_bot, frame_l, frame_r, back_panel, recess_in, canvas_peek,
              brace_h, rail_l, rail_r, clamp, clamp_pin, kick_leg, ledge, pot_cyan, pot_coral, *bolts):
        _parent_keep(o, root)
    return root


def _build_l3_hand_brush(mats: dict[str, bpy.types.Material], col: bpy.types.Collection) -> bpy.types.Object:
    """Builds Nemo's stylized matte robot hand FIRMLY gripping a paintbrush (zero floating gap)."""
    grip = bpy.data.objects.new("BrushGripPivot", None)
    grip.location = Vector((-0.05, 0.0, 0.05))
    # Brush tilts up-left toward the drawing board behind/left of it
    grip.rotation_euler = Euler((math.radians(8.0), math.radians(-38.0), math.radians(-14.0)))
    col.objects.link(grip)

    # Paintbrush centered along local Z axis
    handle = _add_cyl("BrushHandle", (0.0, 0.0, 0.08), 0.058, 1.48, mats["brush_wood"], col, verts=24, bevel=0.015)
    ferrule = _add_cyl("BrushFerrule", (0.0, 0.0, 0.88), 0.068, 0.22, mats["slate"], col, verts=24, bevel=0.016)
    bpy.ops.mesh.primitive_cone_add(vertices=24, radius1=0.092, radius2=0.018, depth=0.34, location=(0.0, 0.0, 1.15))
    bristles = bpy.context.active_object
    bristles.name = "BrushBristles"
    _set_smooth(bristles)
    bristles.data.materials.append(mats["coral"])
    _link_to_col(bristles, col)
    end_cap = _add_cyl("BrushEndCap", (0.0, 0.0, -0.68), 0.058, 0.08, mats["amber"], col, verts=20, bevel=0.02)

    # Nemo stylized matte robot hand wrapped SOLIDLY around shaft at Z = -0.10 .. +0.18
    palm = _add_box("HandPalm", (0.19, 0.06, -0.02), (0.36, 0.28, 0.44), mats["hand"], col, bevel=0.10)
    cuff = _add_cyl("HandCuff", (0.34, 0.08, -0.26), 0.16, 0.22, mats["cuff"], col, verts=24, rot=(0.0, math.radians(66.0), 0.0), bevel=0.04)
    # 3 chunky rounded fingers wrapping around the front (-Y) of the brush handle (direct contact!)
    f1 = _add_box("Finger1", (0.02, -0.06, 0.12), (0.28, 0.16, 0.115), mats["hand"], col, bevel=0.045)
    f2 = _add_box("Finger2", (0.02, -0.06, -0.02), (0.29, 0.16, 0.115), mats["hand"], col, bevel=0.045)
    f3 = _add_box("Finger3", (0.02, -0.06, -0.16), (0.27, 0.155, 0.11), mats["hand"], col, bevel=0.045)
    # Curved thumb locking over the upper-right back side of the handle
    thumb = _add_box("Thumb", (0.04, 0.09, 0.16), (0.22, 0.16, 0.12), mats["hand"], col, bevel=0.045, rot=(0.0, math.radians(18.0), 0.0))

    for o in (handle, ferrule, bristles, end_cap, palm, cuff, f1, f2, f3, thumb):
        _parent_keep(o, grip)

    # Animate 56 frames @ 20fps (2.8s): anticipation -> weighted stroke 1 -> reposition -> accent stroke 2 -> pull aside
    keys = [
        (1,  Vector((0.18, 0.0, -0.10)),  Euler((math.radians(8),  math.radians(-26), math.radians(-10)))),
        (8,  Vector((0.26, 0.0, -0.16)),  Euler((math.radians(6),  math.radians(-18), math.radians(-8)))),   # anticipation pullback
        (22, Vector((-0.18, 0.0, 0.18)),  Euler((math.radians(10), math.radians(-48), math.radians(-16)))),  # stroke 1 arc across board
        (28, Vector((-0.02, 0.0, 0.28)),  Euler((math.radians(8),  math.radians(-38), math.radians(-14)))),  # lift & reposition
        (40, Vector((-0.24, 0.0, 0.06)),  Euler((math.radians(12), math.radians(-50), math.radians(-18)))),  # accent stroke 2
        (48, Vector((0.24, 0.0, -0.08)),  Euler((math.radians(6),  math.radians(-22), math.radians(-10)))),  # follow-through pull-back
        (56, Vector((0.26, 0.0, -0.12)),  Euler((math.radians(6),  math.radians(-20), math.radians(-10)))),  # hold admire
    ]
    for f_no, loc, rot in keys:
        grip.location = loc
        grip.rotation_euler = rot
        grip.keyframe_insert(data_path="location", frame=f_no)
        grip.keyframe_insert(data_path="rotation_euler", frame=f_no)

    act = grip.animation_data.action if grip.animation_data else None
    if act and getattr(act, "fcurves", None):
        for fc in act.fcurves:
            for kp in fc.keyframe_points:
                kp.interpolation = "BEZIER"
                kp.handle_left_type = "AUTO_CLAMPED"
                kp.handle_right_type = "AUTO_CLAMPED"
    return grip


def _parse_args() -> argparse.Namespace:
    argv = sys.argv[sys.argv.index("--") + 1 :] if "--" in sys.argv else []
    p = argparse.ArgumentParser()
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

    bpy.ops.wm.read_factory_settings(use_empty=True)
    scene = bpy.context.scene
    mats = _build_palette()
    cam = _setup_lighting_and_cam(scene, ortho_scale=2.55)
    _configure_render(scene, res_px=240, samples=args.samples, seed=42)

    l2_col = bpy.data.collections.new("L2_EaselBack")
    l3_col = bpy.data.collections.new("L3_HandBrush")
    scene.collection.children.link(l2_col)
    scene.collection.children.link(l3_col)

    _build_l2_easel_back(mats, l2_col)
    _build_l3_hand_brush(mats, l3_col)

    scene.frame_start = 1
    scene.frame_end = 56
    scene.frame_set(22)

    blend_path = blend_dir / "art_studio_rev3.blend"
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    # 1. Render L2 easel back panel at 3 candidate scales inside 260x260 straight RGBA (widths ~182/196/210px)
    # Smaller ortho_scale => larger easel pixels!
    l2_col.hide_render = False
    l3_col.hide_render = True
    l2_dir = out_dir / "l2_easel"
    l2_dir.mkdir(parents=True, exist_ok=True)
    candidate_scales = [("A", 2.74), ("B", 2.52), ("C", 2.34)]
    for tag, oscale in candidate_scales:
        cam.data.ortho_scale = oscale
        scene.render.resolution_x = 260
        scene.render.resolution_y = 260
        scene.render.filepath = str(l2_dir / f"easel_{tag}.png")
        bpy.ops.render.render(write_still=True)

    # 2. Render L3 robot hand + paintbrush sequence (56 frames @ 20fps, 200x200 straight RGBA)
    l2_col.hide_render = True
    l3_col.hide_render = False
    cam.data.ortho_scale = 2.68
    scene.render.resolution_x = 200
    scene.render.resolution_y = 200
    l3_seq = out_dir / "l3_hand_brush" / "frames"
    l3_seq.mkdir(parents=True, exist_ok=True)
    for f in range(1, 57):
        scene.frame_set(f)
        scene.render.filepath = str(l3_seq / f"frame_{f - 1:04d}.png")
        bpy.ops.render.render(write_still=True)

    # Restore visible defaults in saved blend file for human inspection
    l2_col.hide_render = False
    l3_col.hide_render = False
    cam.data.ortho_scale = 2.52
    scene.frame_set(22)
    bpy.ops.wm.save_as_mainfile(filepath=str(blend_path))

    cfg = {
        "blender_version": bpy.app.version_string,
        "render_engine": "CYCLES",
        "device": "CPU",
        "view_transform": "Standard",
        "film_transparent": True,
        "samples": args.samples,
        "seed": 42,
        "blend": blend_path.name,
        "l2_canvas_px": 260,
        "l2_candidate_ortho_scales": dict(candidate_scales),
        "l3_canvas_px": 200,
        "l3_frames": 56,
        "l3_fps": 20,
    }
    (blend_dir / "stage_config.json").write_text(json.dumps(cfg, indent=2) + "\n", encoding="utf-8")
    print("[PASS] Art Studio rev3 Blender build complete:", json.dumps(cfg))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
