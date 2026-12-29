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
import bmesh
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


def make_rounded_rect_eye(name, mat, parent, location, width, height, corner_radius, depth=0.0018, segs=8):
    hw = width * 0.5
    hh = height * 0.5
    r = min(corner_radius, hw * 0.98, hh * 0.98)
    corners = [
        (hw - r, hh - r, 0.0),
        (-hw + r, hh - r, math.pi * 0.5),
        (-hw + r, -hh + r, math.pi),
        (hw - r, -hh + r, math.pi * 1.5),
    ]
    bm = bmesh.new()
    verts = []
    for cx, cz, start_angle in corners:
        for i in range(segs + 1):
            ang = start_angle + (math.pi * 0.5) * (i / segs)
            vx = cx + r * math.cos(ang)
            vz = cz + r * math.sin(ang)
            verts.append(bm.verts.new((vx, 0.0, vz)))
    face = bm.faces.new(verts)
    res = bmesh.ops.extrude_face_region(bm, geom=[face])
    extruded_verts = [g for g in res["geom"] if isinstance(g, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, verts=extruded_verts, vec=(0.0, depth, 0.0))
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.collection.objects.link(obj)
    obj.location = location
    obj.data.materials.append(mat)
    for p in obj.data.polygons:
        p.use_smooth = True
    obj.parent = parent
    return obj


def create_happy_arch_eye(name, mat, parent, center_x, front_y, center_z):
    curve_data = bpy.data.curves.new(name=name, type='CURVE')
    curve_data.dimensions = '3D'
    radius = 0.0025
    curve_data.bevel_depth = radius
    curve_data.bevel_resolution = 8
    curve_data.use_fill_caps = False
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
    for end_idx, pt in enumerate((pts[0], pts[2])):
        make_eye_shape(f"{name}_cap_{end_idx}", mat, parent, pt, (radius, radius, radius))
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


def add_ring_cue(name, mat, parent, location, major_radius, minor_radius=0.0012):
    bpy.ops.mesh.primitive_torus_add(
        major_segments=40,
        minor_segments=12,
        major_radius=major_radius,
        minor_radius=minor_radius,
        location=location,
        rotation=(math.pi * 0.5, 0.0, 0.0),
    )
    ring = bpy.context.active_object
    ring.name = name
    ring.data.materials.clear()
    ring.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    ring.parent = parent
    return ring


def add_tap_cue(mat, parent, front_y, center_z):
    y = front_y - 0.0035
    x = -0.0086
    ring = add_ring_cue("cue_tap_ring", mat, parent, (x, y, center_z), 0.0088, 0.0013)
    dot = make_eye_shape("cue_tap_dot", mat, parent, (x, y, center_z), (0.0026, 0.0012, 0.0026))
    return [ring, dot]


def add_double_tap_cue(mat, parent, front_y, center_z):
    y = front_y - 0.0035
    z = center_z - 0.0065
    inner = add_ring_cue("cue_dtap_inner", mat, parent, (0.0, y, z), 0.0068, 0.0012)
    outer = add_ring_cue("cue_dtap_outer", mat, parent, (0.0, y, z), 0.0118, 0.0011)
    dot = make_eye_shape("cue_dtap_dot", mat, parent, (0.0, y, z), (0.0024, 0.0012, 0.0024))
    return [inner, outer, dot]


def add_swipe_cue(mat, parent, front_y, center_z):
    # Right-to-left horizontal swipe bar + arrowhead across lower display face
    y = front_y - 0.0040
    z = center_z - 0.0105
    bpy.ops.mesh.primitive_cylinder_add(
        vertices=20,
        radius=0.0015,
        depth=0.026,
        location=(0.001, y, z),
        rotation=(0.0, math.pi * 0.5, 0.0),
    )
    shaft = bpy.context.active_object
    shaft.name = "cue_swipe_shaft"
    shaft.data.materials.clear()
    shaft.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    shaft.parent = parent

    bpy.ops.mesh.primitive_cone_add(
        vertices=20,
        radius1=0.0042,
        radius2=0.0,
        depth=0.0075,
        location=(-0.0145, y, z),
        rotation=(0.0, -math.pi * 0.5, 0.0),
    )
    head = bpy.context.active_object
    head.name = "cue_swipe_head"
    head.data.materials.clear()
    head.data.materials.append(mat)
    bpy.ops.object.shade_smooth()
    head.parent = parent

    dot = make_eye_shape("cue_swipe_start", mat, parent, (0.014, y, z), (0.0025, 0.0014, 0.0025))
    return [shaft, head, dot]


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


def setup_studio(floor_z, bg_color=(0.935, 0.942, 0.955), bg_strength=0.85):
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
    scene.render.film_transparent = False
    scene.render.image_settings.file_format = 'PNG'
    scene.render.image_settings.color_mode = 'RGBA'

    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.exposure = -0.15

    world = bpy.data.worlds.new("StudioWorld")
    scene.world = world
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (*bg_color, 1.0)
    bg.inputs["Strength"].default_value = bg_strength

    # Seamless shadow-catcher floor positioned exactly at base bottom Z (zero horizon edge)
    floor_mat = make_pbr_mat("studio_floor", (0.90, 0.91, 0.93), roughness=0.92, specular=0.1)
    bpy.ops.mesh.primitive_plane_add(size=4.0, location=(0, 0, floor_z))
    floor = bpy.context.active_object
    floor.name = "StudioFloor"
    floor.data.materials.append(floor_mat)
    floor.is_shadow_catcher = True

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

    # Consistent 3/4 product camera (~17% closer framing, full head + base + gesture headroom)
    bpy.ops.object.camera_add(location=(0.072, -0.244, 0.086))
    cam = bpy.context.active_object
    cam.name = "ProductCam"
    cam.data.lens = 50
    cam_target = Vector((0.002, 0.0, 0.047))
    cam.rotation_euler = (cam_target - cam.location).to_track_quat('-Z', 'Y').to_euler()
    scene.camera = cam
    return scene


def compute_display_front_y(head_display_obj):
    return min(v.co.y for v in head_display_obj.data.vertices) - 0.0014


def render_pose(filename, pan_deg, tilt_deg, eye_mode, cue_mode):
    clear_scene()

    # Authentic Nemo materials matching chotdiy_web photos
    mat_base = make_pbr_mat("nemo_base", (0.76, 0.075, 0.075), roughness=0.36, metallic=0.02, specular=0.38)
    mat_gimbal = make_pbr_mat("nemo_gimbal", (0.06, 0.07, 0.09), roughness=0.45, metallic=0.25)
    mat_shell = make_pbr_mat("nemo_shell", (0.86, 0.87, 0.89), roughness=0.36, metallic=0.01, specular=0.35)
    mat_bezel = make_pbr_mat("nemo_bezel", (0.008, 0.009, 0.012), roughness=0.20, metallic=0.02, specular=0.28)
    mat_eye_cyan = make_pbr_mat(
        "nemo_eye_cyan",
        (0.05, 0.82, 1.0),
        roughness=0.2,
        emission=(0.08, 0.85, 1.0),
        emission_strength=1.20,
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

    if eye_mode == "rest":
        scene = setup_studio(floor_z=base_min_z, bg_color=(0.89, 0.905, 0.93), bg_strength=0.68)
    else:
        scene = setup_studio(floor_z=base_min_z, bg_color=(0.935, 0.942, 0.955), bg_strength=0.85)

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

    head_shell = import_stl("head_shell_mesh.stl", "head_shell_mesh", mat_shell, parent=head_empty)
    head_shell.data.materials.append(mat_base)
    ear_polys = 0
    for poly in head_shell.data.polygons:
        if abs(poly.center.x) > 0.0336 and abs(poly.center.y) < 0.012:
            poly.material_index = 1
            ear_polys += 1
    print(f"[{filename}] assigned red accent material to {ear_polys} ear polygons")

    display = import_stl("head_display_mesh.stl", "head_display_mesh", mat_bezel, parent=head_empty)

    front_y = compute_display_front_y(display)

    eye_z = 0.0042
    if eye_mode == "happy":
        create_happy_arch_eye("eye_left", mat_eye_cyan, head_empty, -0.0090, front_y, eye_z)
        create_happy_arch_eye("eye_right", mat_eye_cyan, head_empty, 0.0090, front_y, eye_z)
    elif eye_mode == "rest":
        make_rounded_rect_eye(
            "eye_left", mat_eye_cyan, head_empty, (-0.0088, front_y, 0.0028), 0.0102, 0.0036, 0.0016
        )
        make_rounded_rect_eye(
            "eye_right", mat_eye_cyan, head_empty, (0.0088, front_y, 0.0028), 0.0102, 0.0036, 0.0016
        )
    elif eye_mode == "wink_left":
        make_rounded_rect_eye(
            "eye_left", mat_eye_cyan, head_empty, (-0.0088, front_y, eye_z), 0.0102, 0.0032, 0.0015
        )
        make_rounded_rect_eye(
            "eye_right", mat_eye_cyan, head_empty, (0.0086, front_y, eye_z), 0.0098, 0.0114, 0.0030
        )
    elif eye_mode == "glance_left":
        make_rounded_rect_eye(
            "eye_left", mat_eye_cyan, head_empty, (-0.0108, front_y, eye_z), 0.0096, 0.0112, 0.0030
        )
        make_rounded_rect_eye(
            "eye_right", mat_eye_cyan, head_empty, (0.0064, front_y, eye_z), 0.0096, 0.0112, 0.0030
        )
    else:
        make_rounded_rect_eye(
            "eye_left", mat_eye_cyan, head_empty, (-0.0086, front_y, eye_z), 0.0098, 0.0114, 0.0030
        )
        make_rounded_rect_eye(
            "eye_right", mat_eye_cyan, head_empty, (0.0086, front_y, eye_z), 0.0098, 0.0114, 0.0030
        )

    if cue_mode == "touch":
        add_touch_arc_cue(mat_accent_orange, head_empty, front_y, eye_z)
    elif cue_mode == "voice":
        add_voice_wave_cue(mat_accent_orange, head_empty, front_y, eye_z)
    elif cue_mode == "tap":
        add_tap_cue(mat_accent_orange, head_empty, front_y, eye_z)
    elif cue_mode == "double_tap":
        add_double_tap_cue(mat_accent_orange, head_empty, front_y, eye_z)
    elif cue_mode == "swipe":
        add_swipe_cue(mat_accent_orange, head_empty, front_y, eye_z)

    out_path = os.path.join(MASTER_DIR, filename)
    scene.render.filepath = out_path
    bpy.ops.render.render(write_still=True)
    print(f"Rendered: {out_path}")


def main():
    import sys
    only_qs = "--only-quick-start" in sys.argv
    if not only_qs:
        render_pose("card_touch.png", pan_deg=-10.0, tilt_deg=11.0, eye_mode="happy", cue_mode="touch")
        render_pose("card_wake_conversation.png", pan_deg=12.0, tilt_deg=6.0, eye_mode="awake", cue_mode="voice")
        render_pose("card_rest.png", pan_deg=0.0, tilt_deg=-8.0, eye_mode="rest", cue_mode="none")
    render_pose("card_tap.png", pan_deg=0.0, tilt_deg=3.0, eye_mode="wink_left", cue_mode="tap")
    render_pose("card_double_tap.png", pan_deg=0.0, tilt_deg=2.0, eye_mode="awake", cue_mode="double_tap")
    render_pose("card_swipe.png", pan_deg=-14.0, tilt_deg=2.0, eye_mode="glance_left", cue_mode="swipe")


if __name__ == "__main__":
    main()
