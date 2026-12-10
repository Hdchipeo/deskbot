#!/usr/bin/env python3
"""Extract all valid structural 3D solids from 3D model/DeskBot-2.iges into binary STL files
and save a geometric manifest for exact MuJoCo kinematic rigging."""

import json
import os
import sys

from OCP.Bnd import Bnd_Box
from OCP.BRepBndLib import BRepBndLib
from OCP.BRepGProp import BRepGProp
from OCP.BRepMesh import BRepMesh_IncrementalMesh
from OCP.GProp import GProp_GProps
from OCP.IFSelect import IFSelect_RetDone
from OCP.IGESControl import IGESControl_Reader
from OCP.StlAPI import StlAPI_Writer
from OCP.TopAbs import TopAbs_SOLID
from OCP.TopExp import TopExp_Explorer

ROOT_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../.."))
IGES_PATH = os.path.join(ROOT_DIR, "3D model", "DeskBot-2.iges")
RAW_DIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "../assets/raw_parts"))
MANIFEST_PATH = os.path.abspath(os.path.join(os.path.dirname(__file__), "../assets/parts_manifest.json"))


def get_bbox(shape):
    box = Bnd_Box()
    BRepBndLib.Add_s(shape, box)
    if box.IsVoid():
        return None
    mn = box.CornerMin()
    mx = box.CornerMax()
    return (mn.X(), mn.Y(), mn.Z(), mx.X(), mx.Y(), mx.Z())


def main():
    os.makedirs(RAW_DIR, exist_ok=True)
    print(f"Loading IGES: {IGES_PATH}")
    reader = IGESControl_Reader()
    status = reader.ReadFile(IGES_PATH)
    if status != IFSelect_RetDone:
        print(f"ERROR: ReadFile failed with status {status}", file=sys.stderr)
        return 1

    nb_roots = reader.NbRootsForTransfer()
    failed = 0
    for idx in range(1, nb_roots + 1):
        try:
            if not reader.TransferOneRoot(idx):
                failed += 1
        except Exception:
            failed += 1

    nb_shapes = reader.NbShapes()
    print(f"Roots: {nb_roots}, Transferred shapes: {nb_shapes}, Skipped: {failed}")

    writer = StlAPI_Writer()
    writer.ASCIIMode = False

    parts = []
    part_id = 0

    for s_idx in range(1, nb_shapes + 1):
        shape = reader.Shape(s_idx)
        if shape.IsNull():
            continue

        # Collect solids inside compound/shape; fallback to shape itself if open shell
        candidates = []
        exp = TopExp_Explorer(shape, TopAbs_SOLID)
        while exp.More():
            candidates.append((exp.Current(), True))
            exp.Next()
        if not candidates:
            candidates.append((shape, False))

        for geom, is_solid in candidates:
            bb = get_bbox(geom)
            if bb is None:
                continue
            x0, y0, z0, x1, y1, z1 = bb
            sx, sy, sz = x1 - x0, y1 - y0, z1 - z0
            if max(sx, sy, sz) < 7.0:
                continue  # Skip tiny SMD resistors/capacitors/pins (< 7 mm)

            vol_mm3 = 0.0
            if is_solid:
                props = GProp_GProps()
                BRepGProp.VolumeProperties_s(geom, props)
                vol_mm3 = abs(props.Mass())

            # Tessellate with balanced precision (0.4 mm linear, 0.45 rad angular) for fast MuJoCo rendering
            BRepMesh_IncrementalMesh(geom, 0.4, False, 0.45, True)
            stl_name = f"part_{part_id:03d}.stl"
            stl_path = os.path.join(RAW_DIR, stl_name)
            ok = writer.Write(geom, stl_path)
            if not ok or not os.path.exists(stl_path) or os.path.getsize(stl_path) < 100:
                continue

            parts.append({
                "id": part_id,
                "shape_idx": s_idx,
                "is_solid": is_solid,
                "stl": stl_name,
                "bbox_mm": [round(x0, 2), round(y0, 2), round(z0, 2),
                            round(x1, 2), round(y1, 2), round(z1, 2)],
                "center_mm": [round((x0 + x1) / 2, 2), round((y0 + y1) / 2, 2), round((z0 + z1) / 2, 2)],
                "size_mm": [round(sx, 2), round(sy, 2), round(sz, 2)],
                "vol_cm3": round(vol_mm3 / 1000.0, 3),
            })
            part_id += 1

    # Global bounding box across all extracted structural parts
    if parts:
        gx0 = min(p["bbox_mm"][0] for p in parts)
        gy0 = min(p["bbox_mm"][1] for p in parts)
        gz0 = min(p["bbox_mm"][2] for p in parts)
        gx1 = max(p["bbox_mm"][3] for p in parts)
        gy1 = max(p["bbox_mm"][4] for p in parts)
        gz1 = max(p["bbox_mm"][5] for p in parts)
        global_bb = [round(gx0, 2), round(gy0, 2), round(gz0, 2),
                     round(gx1, 2), round(gy1, 2), round(gz1, 2)]
    else:
        global_bb = [0, 0, 0, 0, 0, 0]

    manifest = {"global_bbox_mm": global_bb, "parts": parts}
    with open(MANIFEST_PATH, "w") as f:
        json.dump(manifest, f, indent=2)

    print(f"Extracted {len(parts)} structural STL parts -> {RAW_DIR}")
    print(f"Global BB (mm): X=[{global_bb[0]}..{global_bb[3]}] ({global_bb[3]-global_bb[0]:.1f}) "
          f"Y=[{global_bb[1]}..{global_bb[4]}] ({global_bb[4]-global_bb[1]:.1f}) "
          f"Z=[{global_bb[2]}..{global_bb[5]}] ({global_bb[5]-global_bb[2]:.1f})")

    parts_sorted = sorted(parts, key=lambda p: p["vol_cm3"], reverse=True)
    print(f"{'ID':>3} | {'CX':>6} {'CY':>6} {'CZ':>6} | {'SX':>5} {'SY':>5} {'SZ':>5} | {'Vol':>6} | Y=[min..max] | Z=[min..max]")
    for p in parts_sorted[:35]:
        cx, cy, cz = p["center_mm"]
        sx, sy, sz = p["size_mm"]
        bb = p["bbox_mm"]
        print(f"{p['id']:3d} | {cx:6.1f} {cy:6.1f} {cz:6.1f} | {sx:5.1f} {sy:5.1f} {sz:5.1f} | {p['vol_cm3']:6.2f} | "
              f"[{bb[1]:5.1f}..{bb[4]:5.1f}] | [{bb[2]:5.1f}..{bb[5]:5.1f}]")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
