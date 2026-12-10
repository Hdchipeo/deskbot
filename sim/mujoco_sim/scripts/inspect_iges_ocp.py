#!/usr/bin/env python3
"""Inspect all valid 3D solids inside 3D model/DeskBot-2.iges using OpenCASCADE (OCP),
skipping any single degenerate IGES entity without aborting."""

import os
import sys
from OCP.IGESControl import IGESControl_Reader
from OCP.IFSelect import IFSelect_RetDone
from OCP.Bnd import Bnd_Box
from OCP.BRepBndLib import BRepBndLib
from OCP.TopExp import TopExp_Explorer
from OCP.TopAbs import TopAbs_SOLID
from OCP.GProp import GProp_GProps
from OCP.BRepGProp import BRepGProp

IGES_PATH = os.path.abspath(
    os.path.join(os.path.dirname(__file__), "../../../3D model/DeskBot-2.iges")
)

def main():
    print(f"Loading IGES: {IGES_PATH}")
    reader = IGESControl_Reader()
    status = reader.ReadFile(IGES_PATH)
    if status != IFSelect_RetDone:
        print(f"ERROR: ReadFile failed with status {status}", file=sys.stderr)
        return 1

    nb_roots = reader.NbRootsForTransfer()
    print(f"Total IGES roots: {nb_roots}")

    solids = []
    failed_roots = 0
    for idx in range(1, nb_roots + 1):
        try:
            ok = reader.TransferOneRoot(idx)
            if not ok:
                failed_roots += 1
                continue
        except Exception:
            failed_roots += 1
            continue

    nb_shapes = reader.NbShapes()
    print(f"Transferred shapes: {nb_shapes} (skipped/failed roots: {failed_roots})")

    global_box = Bnd_Box()
    solid_idx = 0
    for s_idx in range(1, nb_shapes + 1):
        shape = reader.Shape(s_idx)
        if shape.IsNull():
            continue
        exp = TopExp_Explorer(shape, TopAbs_SOLID)
        found_solid = False
        while exp.More():
            found_solid = True
            sol = exp.Current()
            box = Bnd_Box()
            BRepBndLib.Add_s(sol, box)
            if not box.IsVoid():
                xmin, ymin, zmin, xmax, ymax, zmax = box.Get()
                sx, sy, sz = xmax - xmin, ymax - ymin, zmax - zmin
                if max(sx, sy, sz) >= 6.0:
                    props = GProp_GProps()
                    BRepGProp.VolumeProperties_s(sol, props)
                    vol = abs(props.Mass())
                    solids.append((solid_idx, s_idx, xmin, ymin, zmin, xmax, ymax, zmax, vol))
                    global_box.Add(box)
            solid_idx += 1
            exp.Next()
        if not found_solid:
            box = Bnd_Box()
            BRepBndLib.Add_s(shape, box)
            if not box.IsVoid():
                xmin, ymin, zmin, xmax, ymax, zmax = box.Get()
                sx, sy, sz = xmax - xmin, ymax - ymin, zmax - zmin
                if max(sx, sy, sz) >= 8.0:
                    solids.append((solid_idx, s_idx, xmin, ymin, zmin, xmax, ymax, zmax, 0.0))
                    global_box.Add(box)
                    solid_idx += 1

    if not global_box.IsVoid():
        g = global_box.Get()
        print(f"Global BB (mm): X=[{g[0]:.1f}, {g[3]:.1f}] ({g[3]-g[0]:.1f}) "
              f"Y=[{g[1]:.1f}, {g[4]:.1f}] ({g[4]-g[1]:.1f}) "
              f"Z=[{g[2]:.1f}, {g[5]:.1f}] ({g[5]-g[2]:.1f})")

    # Sort by volume descending, show top 45 structural parts
    solids.sort(key=lambda x: x[8], reverse=True)
    print(f"Major structural parts (size >= 6mm): {len(solids)}")
    print(f"{'ID':>4} {'Shp':>4} | {'CX':>6} {'CY':>6} {'CZ':>6} | {'SX':>5} {'SY':>5} {'SZ':>5} | {'Vol(cm3)':>8} | Z=[min..max]")
    for s in solids[:45]:
        sid, shp, x0, y0, z0, x1, y1, z1, vol = s
        cx, cy, cz = (x0+x1)/2, (y0+y1)/2, (z0+z1)/2
        sx, sy, sz = x1-x0, y1-y0, z1-z0
        print(f"{sid:4d} {shp:4d} | {cx:6.1f} {cy:6.1f} {cz:6.1f} | {sx:5.1f} {sy:5.1f} {sz:5.1f} | {vol/1000.0:8.2f} | [{z0:5.1f}..{z1:5.1f}]")

    return 0

if __name__ == "__main__":
    raise SystemExit(main())
