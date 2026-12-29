"""Render 3 P4 pilot interaction cards from actual Deskbot-2 CAD STL meshes.

Uses exact transforms from `sim/mujoco_sim/assets/deskbot2.xml` and original
Nemo visual identity (matte off-white shell, glossy obsidian 1.75" AMOLED face,
vivid cyan eyes, dark gimbal neck, authentic matte coral-red base matching
`hero.webp`/`front.webp` — zero imaginary buttons).

Usage (from repo root):
  blender --background --python tools/asset_pipeline/render_nemo_p4_cards.py
"""

import math
import os
import bpy
from mathutils import Vector

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
MESH_DIR = os.path.join(REPO_ROOT, "sim", "mujoco_sim", "assets", "meshes")
MASTER_DIR = os.path.join(REPO_ROOT, "docs", "ui-polish", "screenshots", "p4", "masters")
os.makedirs(MASTER_DIR, exist_ok=True)


def clear_scene():
    bpy.ops.wm.read_factory_settings(use_empty=True)


def make_pbr_mat(name, base_color, roughness=0.45, metallic=0.0, emission=None, emission_strength=0.0, specular=0.5):
    mat = bpy.data.materials.new(name=name)
    mat.use_nodes = True
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    bsdf.inputs["Base Color"].default_value = (*base_color, 1.0)
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    if "Specular IOR Level" in bsdf.inputs:
        bsdf.inputs["Specular IOR Level"].default_value = specular
    if emission is not None and emission_strength > 0:
        bsdf.inputs["Emission Color"].default_value = (*emission, 1.0)
        bsdf.inputs["Emission Strength"].default_value = emission_strength
    return mat


def import_stl(filename, name, mat, parent=None, location=(0, 0, 0)):
    path = os.path.join(MESH_DIR, filename)
    if not os.path.exists(path):
        raise FileNotFoundError(f"Missing CAD mesh: {path}")
    bpy.ops.wm.stl_import(filepath=path)
    obj = bpy.context.selected_objects[0]
    obj.name = name
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    if parent is not None:
        obj.parent = parent
    obj.location = location
    return obj


def make_eye_shape(name, mat, parent, location, scale):
    bpy.ops.mesh.primitive_uv_sphere_add(segments=28, ring_count=16, radius=1.0, location=location)
    obj = bpy.context.active_object
    obj.name = name
    obj.scale = scale
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    obj.parent = parent
    return obj


def create_happy_arch_eye(name, mat, parent, center_x, front_y, center_z):
    curve_data = bpy.data.curves.new(name=name, type='CURVE')
    curve_data.dimensions = '3D'
    curve_data.bevel_depth = 0.0024
    curve_data.bevel_resolution = 8
    spline = curve_data.splines.new('BEZIER')
    spline.bezier_points.add(2)
    pts = [
        (center_x - 0.0052, front_y, center_z - 0.0018),
        (center_x, front_y, center_z + 0.0028),
        (center_x + 0.0052, front_y, center_z - 0.0018),
    ]
    for i, co in enumerate(pts):
        bp = spline.bezier_points[i]
        bp.co = co
        bp.handle_left_type = 'AUTO'
        bp.handle_right_type = 'AUTO'
    obj = bpy.data.objects.new(name, curve_data)
    bpy.context.collection.objects.link(obj)
    obj.data.materials.append(mat)
    obj.parent = parent
    return obj


def add_touch_arc_cue(mat, parent, front_y, center_z):
    # Subtle floating orange touch/swipe arc hovering above Nemo's round shell
    curve_data = bpy.data.curves.new(name="cue_touch_arc", type='CURVE')
    curve_data.dimensions = '3D'
    curve_data.bevel_depth = 0.0015
    curve_data.bevel_resolution = 8
    spline = curve_data.splines.new('BEZIER')
    spline.bezier_points.add(2)
    pts = [
        (-0.024, front_y + 0.018, center_z + 0.036),
        (0.0, front_y + 0.018, center_z + 0.044),
        (0.024, front_y + 0.018, center_z + 0.036),
    ]
    for i, co in enumerate(pts):
        bp = spline.bezier_points[i]
        bp.co = co
        bp.handle_left_type = 'AUTO'
        bp.handle_right_type = 'AUTO'
    arc = bpy.data.objects.new("cue_touch_arc", curve_data)
    bpy.context.collection.objects.link(arc)
    arc.data.materials.append(mat)
    arc.parent = parent
    dot = make_eye_shape(
        "cue_touch_dot",
        mat,
        parent,
        location=(0.0, front_y + 0.018, center_z + 0.044),
        scale=(0.0038, 0.0038, 0.0038),
    )
    return [arc, dot]


def add_voice_wave_cue(mat, parent, front_y, center_z):
    # Balanced 3-bar orange acoustic wave beside Nemo's head
    objs = []
    specs = [
        (0.044, 0.0065),
        (0.052, 0.0125),
        (0.060, 0.0075),
    ]
    for idx, (x, h) in enumerate(specs):
        bpy.ops.mesh.primitive_cylinder_add(
            vertices=20,
            radius=0.0020,
            depth=h * 2.0,
            location=(x, front_y + 0.014, center_z + 0.003),
        )
        bar = bpy.context.active_object
        bar.name = f"cue_wave_{idx}"
        bar.data.materials.clear()
        bar.data.materials.append(mat)
        bpy.ops.object.shade_smooth()
        bar.parent = parent
        objs.append(bar)
    return objs


def setup_studio(floor_z, bg_strength=0.40):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 64
    scene.cycles.use_denoising = False
    scene.cycles.max_bounces = 6
    scene.cycles.diffuse_bounces = 3
    scene.cycles.glossy_bounces = 3
    scene.render.resolution_x = 800
    scene.render.resolution_y = 520
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGBA'

    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.exposure = -0.15

    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.91, 0.92, 0.94, 1.0)
    bg.inputs["Strength"].default_value = bg_strength

    # Seamless neutral studio sweep positioned exactly at base bottom Z
    floor_mat = make_pbr_mat("studio_floor", (0.86, 0.87, 0.90), roughness=0.92, specular=0.1)
    bpy.ops.mesh.primitive_plane_add(size=3.0, location=(0, 0, floor_z))
    floor = bpy.context.active_object
    floor.name = "StudioFloor"
    floor.data.materials.append(floor_mat)

    def area_light(name, loc, target, power, size, color=(1.0, 1.0, 1.0)):
        bpy.ops.object.light_add(type='AREA', location=loc)
        l = bpy.context.active_object
        l.name = name
        l.data.energy = power
        l.data.size = size
        l.data.color = color
        direction = Vector(target) - Vector(loc)
        l.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
        return l

    area_light("KeyLight", (0.30, -0.36, 0.34), (0.0, 0.0, 0.044), 1.35, 0.42, (1.0, 0.98, 0.96))
    area_light("FillLight", (-0.34, -0.24, 0.24), (0.0, 0.0, 0.044), 0.55, 0.55, (0.91, 0.95, 1.0))
    area_light("RimLight", (-0.10, 0.38, 0.26), (0.0, 0.0, 0.050), 1.15, 0.40, (1.0, 0.98, 0.95))

    # Consistent 3/4 product camera framing full head + base + gesture headroom
    bpy.ops.object.camera_add(location=(0.088, -0.295, 0.098))
    cam = bpy.context.active_object
    cam.name = "ProductCam"
    cam.data.lens = 50
    cam_target = Vector((0.002, 0.0, 0.048))
    cam.rotation_euler = (cam_target - cam.location).to_track_quat('-Z', 'Y').to_euler()
    scene.camera = cam
    return scene


def compute_display_front_y(head_display_obj):
    return min(v.co.y for v in head_display_obj.data.vertices) - 0.0014


def render_pose(filename, pan_deg, tilt_deg, eye_mode, cue_mode):
    clear_scene()

    # Authentic Nemo materials matching chotdiy_web photos
    mat_base = make_pbr_mat("nemo_base", (0.72, 0.09, 0.09), roughness=0.40, metallic=0.02, specular=0.35)
    mat_gimbal = make_pbr_mat("nemo_gimbal", (0.06, 0.07, 0.09), roughness=0.45, metallic=0.25)
    mat_shell = make_pbr_mat("nemo_shell", (0.86, 0.87, 0.89), roughness=0.36, metallic=0.01, specular=0.35)
    mat_bezel = make_pbr_mat("nemo_bezel", (0.008, 0.009, 0.012), roughness=0.20, metallic=0.02, specular=0.28)
    mat_eye_cyan = make_pbr_mat(
        "nemo_eye_cyan",
        (0.05, 0.78, 1.0),
        roughness=0.2,
        emission=(0.08, 0.82, 1.0),
        emission_strength=1.15,
    )
    mat_accent_orange = make_pbr_mat(
        "nemo_accent_orange",
        (1.0, 0.24, 0.0),
        roughness=0.32,
        emission=(1.0, 0.24, 0.0),
        emission_strength=0.65,
    )

    # Exact deskbot2.xml hierarchy
    base = import_stl("base_mesh.stl", "base_mesh", mat_base)
    bpy.context.view_layer.update()
    base_min_z = min((base.matrix_world @ Vector(corner)).z for corner in base.bound_box)
    print(f"[{filename}] base_min_z = {base_min_z:.5f}")

    bg_strength = 0.28 if eye_mode == "rest" else 0.40
    scene = setup_studio(floor_z=base_min_z, bg_strength=bg_strength)

    pan_empty = bpy.data.objects.new("pan_turret", None)
    bpy.context.collection.objects.link(pan_empty)
    pan_empty.parent = base
    pan_empty.location = (0.0, 0.0, 0.01452)
    pan_empty.rotation_euler = (0.0, 0.0, math.radians(pan_deg))

    import_stl("pan_gimbal_mesh.stl", "pan_gimbal_mesh", mat_gimbal, parent=pan_empty)

    head_empty = bpy.data.objects.new("head_body", None)
    bpy.context.collection.objects.link(head_empty)
    head_empty.parent = pan_empty
    head_empty.location = (0.0, 0.0, 0.03690)
    head_empty.rotation_euler = (-math.radians(tilt_deg), 0.0, 0.0)

    import_stl("head_shell_mesh.stl", "head_shell_mesh", mat_shell, parent=head_empty)
    display = import_stl("head_display_mesh.stl", "head_display_mesh", mat_bezel, parent=head_empty)

    front_y = compute_display_front_y(display)

    eye_z = 0.0045
    if eye_mode == "happy":
        create_happy_arch_eye("eye_left", mat_eye_cyan, head_empty, -0.0092, front_y, eye_z)
        create_happy_arch_eye("eye_right", mat_eye_cyan, head_empty, 0.0092, front_y, eye_z)
    elif eye_mode == "rest":
        make_eye_shape("eye_left", mat_eye_cyan, head_empty, (-0.0090, front_y, eye_z - 0.001), (0.0056, 0.0010, 0.0020))
        make_eye_shape("eye_right", mat_eye_cyan, head_empty, (0.0090, front_y, eye_z - 0.001), (0.0056, 0.0010, 0.0020))
    else:
        make_eye_shape("eye_left", mat_eye_cyan, head_empty, (-0.0088, front_y, eye_z), (0.0046, 0.0010, 0.0068))
        make_eye_shape("eye_right", mat_eye_cyan, head_empty, (0.0088, front_y, eye_z), (0.0046, 0.0010, 0.0068))

    if cue_mode == "touch":
        add_touch_arc_cue(mat_accent_orange, head_empty, front_y, eye_z)
    elif cue_mode == "voice":
        add_voice_wave_cue(mat_accent_orange, head_empty, front_y, eye_z)

    out_path = os.path.join(MASTER_DIR, filename)
    scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)
    print(f"Rendered: {out_path}")


def main():
    render_pose("card_touch.png", pan_deg=-10.0, tilt_deg=11.0, eye_mode="happy", cue_mode="touch")
    render_pose("card_wake_conversation.png", pan_deg=12.0, tilt_deg=6.0, eye_mode="awake", cue_mode="voice")
    render_pose("card_rest.png", pan_deg=0.0, tilt_deg=-8.0, eye_mode="rest", cue_mode="none")


if __name__ == "__main__":
    main()
