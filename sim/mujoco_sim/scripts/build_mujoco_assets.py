#!/usr/bin/env python3
"""Assemble extracted DeskBot-2.iges raw STL parts into clean SI-meter MuJoCo meshes
grouped by physical kinematic body (Base, Pan Gimbal, Head Shell, Head Display)
and generate assets/deskbot2.xml (MJCF)."""

import json
import os
import sys
import numpy as np
import trimesh

SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))
ASSETS_DIR = os.path.abspath(os.path.join(SCRIPT_DIR, "../assets"))
RAW_DIR = os.path.join(ASSETS_DIR, "raw_parts")
MESH_DIR = os.path.join(ASSETS_DIR, "meshes")
MANIFEST_PATH = os.path.join(ASSETS_DIR, "parts_manifest.json")
MJCF_PATH = os.path.join(ASSETS_DIR, "deskbot2.xml")

# Verified CAD part classification from DeskBot-2.iges geometry inspection:
# Global Z range: [-49.52 .. +39.08] mm -> shift Z by +49.52 mm so base sits on floor Z=0.
Z_FLOOR_SHIFT_MM = 49.52
PAN_PIVOT_MM = np.array([0.0, 0.0, -35.0 + Z_FLOOR_SHIFT_MM])   # (0, 0, 14.52) mm above desk
TILT_PIVOT_MM = np.array([0.0, 0.0, 1.9 + Z_FLOOR_SHIFT_MM])    # (0, 0, 51.42) mm above desk

BASE_IDS = {25, 26, 27, 28}
PAN_GIMBAL_IDS = {19, 20, 21}
HEAD_SHELL_IDS = {22, 23, 24}
# All remaining extracted parts (0..18) belong to the Waveshare 1.75" AMOLED Display + PCBA inside the head.


def load_and_merge(part_ids, origin_mm):
    meshes = []
    for pid in sorted(part_ids):
        path = os.path.join(RAW_DIR, f"part_{pid:03d}.stl")
        if not os.path.exists(path):
            continue
        m = trimesh.load(path, force="mesh")
        if isinstance(m, trimesh.Scene):
            m = trimesh.util.concatenate(tuple(m.geometry.values()))
        if len(m.faces) == 0:
            continue
        # Shift CAD Z so base bottom is at Z=0, express relative to body joint origin, convert mm -> m
        verts = m.vertices.copy()
        verts[:, 2] += Z_FLOOR_SHIFT_MM
        verts = (verts - origin_mm) * 0.001
        m.vertices = verts
        meshes.append(m)

    if not meshes:
        raise RuntimeError(f"No meshes loaded for part IDs: {part_ids}")
    merged = trimesh.util.concatenate(meshes)
    merged.merge_vertices()
    return merged


def main():
    if not os.path.exists(MANIFEST_PATH):
        print(f"ERROR: Missing manifest {MANIFEST_PATH}. Run extract_cad_meshes.py first.", file=sys.stderr)
        return 1

    with open(MANIFEST_PATH, "r") as f:
        manifest = json.load(f)

    all_ids = {p["id"] for p in manifest["parts"]}
    head_display_ids = all_ids - BASE_IDS - PAN_GIMBAL_IDS - HEAD_SHELL_IDS

    os.makedirs(MESH_DIR, exist_ok=True)

    groups = [
        ("base_mesh.stl",         BASE_IDS,         np.array([0.0, 0.0, 0.0])),
        ("pan_gimbal_mesh.stl",   PAN_GIMBAL_IDS,   PAN_PIVOT_MM),
        ("head_shell_mesh.stl",   HEAD_SHELL_IDS,   TILT_PIVOT_MM),
        ("head_display_mesh.stl", head_display_ids, TILT_PIVOT_MM),
    ]

    for filename, ids, origin_mm in groups:
        mesh = load_and_merge(ids, origin_mm)
        out_path = os.path.join(MESH_DIR, filename)
        mesh.export(out_path)
        bb = mesh.bounds
        print(f"Exported {filename:22s}: {len(mesh.vertices):6d} verts, {len(mesh.faces):6d} faces, "
              f"bounds(m)=[{bb[0][0]:+.3f}..{bb[1][0]:+.3f}, {bb[0][1]:+.3f}..{bb[1][1]:+.3f}, {bb[0][2]:+.3f}..{bb[1][2]:+.3f}]")

    # Relative body offsets in meters
    pan_pos = PAN_PIVOT_MM * 0.001
    tilt_rel = (TILT_PIVOT_MM - PAN_PIVOT_MM) * 0.001

    mjcf = f"""<mujoco model="deskbot2_waveshare_1_75">
  <compiler angle="degree" coordinate="local" meshdir="meshes" autolimits="true"/>

  <option timestep="0.002" gravity="0 0 -9.81" integrator="implicitfast"/>

  <visual>
    <headlight diffuse="0.72 0.75 0.80" ambient="0.35 0.37 0.42" specular="0.25 0.25 0.25"/>
    <rgba haze="0.12 0.14 0.18 1"/>
    <global offwidth="1280" offheight="720"/>
  </visual>

  <asset>
    <texture name="desk_grid" type="2d" builtin="checker" rgb1="0.14 0.16 0.20" rgb2="0.18 0.20 0.25"
             width="512" height="512" mark="edge" markrgb="0.24 0.28 0.36"/>
    <material name="desk_mat" texture="desk_grid" texrepeat="12 12" reflectance="0.12"/>
    <material name="base_mat" rgba="0.18 0.20 0.24 1" specular="0.35" shininess="0.4"/>
    <material name="gimbal_mat" rgba="0.16 0.42 0.68 1" specular="0.5" shininess="0.6"/>
    <material name="head_shell_mat" rgba="0.90 0.92 0.95 1" specular="0.35" shininess="0.45"/>
    <material name="display_bezel_mat" rgba="0.08 0.09 0.12 1" specular="0.6" shininess="0.8"/>
    <material name="amoled_glow_mat" rgba="0.20 0.86 1.00 0.95" emission="0.45" specular="0.8" shininess="0.9"/>

    <mesh name="base_mesh" file="base_mesh.stl"/>
    <mesh name="pan_gimbal_mesh" file="pan_gimbal_mesh.stl"/>
    <mesh name="head_shell_mesh" file="head_shell_mesh.stl"/>
    <mesh name="head_display_mesh" file="head_display_mesh.stl"/>
  </asset>

  <worldbody>
    <!-- Studio Lighting -->
    <light pos="0.25 -0.45 0.55" dir="-0.4 0.8 -1.0" diffuse="0.9 0.92 0.98" specular="0.3 0.3 0.3" castshadow="true"/>
    <light pos="-0.35 -0.25 0.35" dir="0.7 0.5 -0.6" diffuse="0.45 0.50 0.60" castshadow="false"/>

    <!-- Desk Surface -->
    <geom name="desk_floor" type="plane" size="0.6 0.6 0.01" material="desk_mat"/>

    <!-- Hero Camera looking straight at DeskBot-2 front (-Y face) from slight 3/4 elevation -->
    <camera name="hero_front" pos="0.065 -0.215 0.105" xyaxes="0.95 0.30 0 -0.09 0.28 0.95"/>
    <camera name="side_profile" pos="0.220 -0.030 0.065" xyaxes="0.15 0.99 0 -0.08 0.01 1.0"/>

    <!-- 1. Stationary Desk Base -->
    <body name="deskbot_base" pos="0 0 0">
      <geom name="base_geom" type="mesh" mesh="base_mesh" material="base_mat" contype="0" conaffinity="0"/>

      <!-- 2. Pan Turret / MG90S Servo Gimbal (Z-axis Yaw, soft limits -65..+65 deg) -->
      <body name="pan_turret" pos="{pan_pos[0]:.5f} {pan_pos[1]:.5f} {pan_pos[2]:.5f}">
        <inertial pos="0 0.003 0.018" mass="0.038" diaginertia="1.2e-5 1.2e-5 0.9e-5"/>
        <joint name="pan_joint" type="hinge" axis="0 0 1" range="-65 65" damping="0.008" frictionloss="0.002"/>
        <geom name="pan_gimbal_geom" type="mesh" mesh="pan_gimbal_mesh" material="gimbal_mat" contype="0" conaffinity="0"/>

        <!-- 3. Head Shell + Waveshare 1.75" Round AMOLED (-X axis Pitch: +deg tilts front -Y face UP) -->
        <body name="head_body" pos="{tilt_rel[0]:.5f} {tilt_rel[1]:.5f} {tilt_rel[2]:.5f}">
          <inertial pos="0 -0.002 0.006" mass="0.085" diaginertia="5.2e-5 5.2e-5 5.0e-5"/>
          <joint name="tilt_joint" type="hinge" axis="-1 0 0" range="-20 30" damping="0.010" frictionloss="0.002"/>
          <geom name="head_shell_geom" type="mesh" mesh="head_shell_mesh" material="head_shell_mat" contype="0" conaffinity="0"/>
          <geom name="head_display_geom" type="mesh" mesh="head_display_mesh" material="display_bezel_mat" contype="0" conaffinity="0"/>

          <!-- Live emotion indicator accents on the 1.75" Round AMOLED front face (-Y) -->
          <geom name="left_eye_glow" type="capsule" fromto="-0.0085 -0.0242 0.002 -0.0085 -0.0242 0.012"
                size="0.0038" material="amoled_glow_mat" contype="0" conaffinity="0"/>
          <geom name="right_eye_glow" type="capsule" fromto="0.0085 -0.0242 0.002 0.0085 -0.0242 0.012"
                size="0.0038" material="amoled_glow_mat" contype="0" conaffinity="0"/>
        </body>
      </body>
    </body>
  </worldbody>

  <!-- Realistic MG90S micro-servo position actuators (~1.8 kg-cm = 0.18 N-m stall torque) -->
  <actuator>
    <position name="mg90s_pan"  joint="pan_joint"  kp="1.4" kv="0.06" ctrlrange="-1.1345 1.1345" forcerange="-0.18 0.18"/>
    <position name="mg90s_tilt" joint="tilt_joint" kp="1.8" kv="0.07" ctrlrange="-0.3491 0.5236" forcerange="-0.18 0.18"/>
  </actuator>

  <sensor>
    <jointpos name="pan_angle_rad"  joint="pan_joint"/>
    <jointpos name="tilt_angle_rad" joint="tilt_joint"/>
    <jointvel name="pan_vel_rps"    joint="pan_joint"/>
    <jointvel name="tilt_vel_rps"   joint="tilt_joint"/>
  </sensor>
</mujoco>
"""
    with open(MJCF_PATH, "w") as f:
        f.write(mjcf)
    print(f"Generated MJCF model -> {MJCF_PATH}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
